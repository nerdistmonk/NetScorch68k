/* POSIX file calls over the File Manager. Retro68's C library implements
 * open, read, write, lseek and close, but its stat, unlink, rename and
 * mkdir always fail without setting errno, and rmdir is missing. Defining
 * them here (the engine library is linked whole) replaces newlib's.
 * Retro68's _open_r opens every file read-write, ignores O_EXCL and never
 * sets errno; it shares an object with read, write and the rest, so it is
 * replaced through the linker's --wrap instead (see CMakeLists.txt).
 *
 * Paths are Mac paths, as Retro68's open() takes them: ":name" is relative
 * to the default directory (the application's folder), "Disk:dir:name" is
 * absolute. Times use Retro68's time() convention: the Mac clock minus the
 * 1904-to-1970 offset, with no time zone shift. */

#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <Files.h>
#include <Errors.h>
#include <Script.h>
#include <Events.h>
#include <OSUtils.h>

#define MAC_TO_UNIX_EPOCH 2082844800UL

int moz_mkstemp(const char *path);

static int set_errno(OSErr err)
{
	switch (err) {
	case fnfErr: case dirNFErr: case nsvErr: case bdNamErr: case paramErr:
		errno = ENOENT; break;
	case dupFNErr:
		errno = EEXIST; break;
	case fBsyErr: case opWrErr:
		errno = EBUSY; break;
	case wPrErr: case vLckdErr:
		errno = EROFS; break;
	case fLckdErr: case permErr: case afpAccessDenied:
		errno = EACCES; break;
	case dskFulErr: case dirFulErr:
		errno = ENOSPC; break;
	case badMovErr:
		errno = EINVAL; break;
	default:
		errno = EIO; break;
	}
	return -1;
}

/* Fills spec for path. Returns noErr if the item exists, fnfErr if only its
 * folder does (spec then names the item to create), or another error. */
static OSErr path_spec(const char *path, FSSpec *spec)
{
	Str255 name;
	size_t len = strlen(path);

	if (len > 255)
		return bdNamErr;
	name[0] = (unsigned char)len;
	memcpy(name + 1, path, len);
	return FSMakeFSSpec(0, 0, name, spec);
}

static OSErr spec_info(const FSSpec *spec, CInfoPBRec *pb)
{
	Str63 name;

	memcpy(name, spec->name, spec->name[0] + 1);
	memset(pb, 0, sizeof(*pb));
	pb->hFileInfo.ioNamePtr = name;
	pb->hFileInfo.ioVRefNum = spec->vRefNum;
	pb->hFileInfo.ioDirID = spec->parID;
	pb->hFileInfo.ioFDirIndex = 0;
	return PBGetCatInfoSync(pb);
}

static int is_dir(const CInfoPBRec *pb)
{
	return (pb->hFileInfo.ioFlAttrib & ioDirMask) != 0;
}

static long item_id(const CInfoPBRec *pb)
{
	return is_dir(pb) ? pb->dirInfo.ioDrDirID : pb->hFileInfo.ioDirID;
}

int stat(const char *path, struct stat *st)
{
	FSSpec spec;
	CInfoPBRec pb;
	OSErr err = path_spec(path, &spec);
	unsigned long mod;

	if (err == noErr)
		err = spec_info(&spec, &pb);
	if (err != noErr)
		return set_errno(err);
	memset(st, 0, sizeof(*st));
	st->st_dev = spec.vRefNum;
	st->st_nlink = 1;
	if (is_dir(&pb)) {
		st->st_mode = S_IFDIR | 0755;
		st->st_ino = item_id(&pb);
		mod = pb.dirInfo.ioDrMdDat;
	} else {
		st->st_mode = S_IFREG | ((pb.hFileInfo.ioFlAttrib & 0x01) ? 0444 : 0644);
		st->st_ino = item_id(&pb);
		st->st_size = pb.hFileInfo.ioFlLgLen;
		st->st_blocks = (pb.hFileInfo.ioFlPyLen + 511) / 512;
		mod = pb.hFileInfo.ioFlMdDat;
	}
	st->st_blksize = 512;
	st->st_mtime = mod >= MAC_TO_UNIX_EPOCH ? (time_t)(mod - MAC_TO_UNIX_EPOCH) : 0;
	st->st_atime = st->st_mtime;
	st->st_ctime = st->st_mtime;
	return 0;
}

/* Deletes path if it is a directory (want_dir) or a file (!want_dir). */
static int delete_path(const char *path, int want_dir)
{
	FSSpec spec;
	CInfoPBRec pb;
	OSErr err = path_spec(path, &spec);

	if (err == noErr)
		err = spec_info(&spec, &pb);
	if (err != noErr)
		return set_errno(err);
	if (is_dir(&pb) != want_dir) {
		errno = want_dir ? ENOTDIR : EPERM;
		return -1;
	}
	err = FSpDelete(&spec);
	if (err == fBsyErr && want_dir) {
		errno = ENOTEMPTY;
		return -1;
	}
	return err == noErr ? 0 : set_errno(err);
}

int unlink(const char *path)
{
	return delete_path(path, 0);
}

int rmdir(const char *path)
{
	return delete_path(path, 1);
}

int remove(const char *path)
{
	struct stat st;

	if (stat(path, &st) != 0)
		return -1;
	return delete_path(path, S_ISDIR(st.st_mode));
}

int mkdir(const char *path, mode_t mode)
{
	FSSpec spec;
	long dir_id;
	OSErr err = path_spec(path, &spec);

	(void)mode;
	if (err == noErr) {
		errno = EEXIST;
		return -1;
	}
	if (err == fnfErr)
		err = FSpDirCreate(&spec, smSystemScript, &dir_id);
	return err == noErr ? 0 : set_errno(err);
}

/* Replaces an existing target, as POSIX does. Mac OS can't do that in one
 * step, so a failure after the target is deleted loses it. Moving to a
 * folder that already holds an item with the source's name fails (EEXIST). */
int rename(const char *from, const char *to)
{
	FSSpec fs, ts;
	CInfoPBRec fpb, tpb;
	CMovePBRec mpb;
	OSErr err = path_spec(from, &fs);
	OSErr terr;
	int same;

	if (err == noErr)
		err = spec_info(&fs, &fpb);
	if (err != noErr)
		return set_errno(err);
	terr = path_spec(to, &ts);
	if (terr != noErr && terr != fnfErr)
		return set_errno(terr);
	if (fs.vRefNum != ts.vRefNum) {
		errno = EXDEV;
		return -1;
	}
	same = 0;
	if (terr == noErr) {
		err = spec_info(&ts, &tpb);
		if (err != noErr)
			return set_errno(err);
		same = item_id(&fpb) == item_id(&tpb);
	}
	if (terr == noErr && !same) {
		if (is_dir(&fpb) != is_dir(&tpb)) {
			errno = is_dir(&tpb) ? EISDIR : ENOTDIR;
			return -1;
		}
		err = FSpDelete(&ts);
		if (err != noErr) {
			if (err == fBsyErr && is_dir(&tpb)) {
				errno = ENOTEMPTY;
				return -1;
			}
			return set_errno(err);
		}
	}
	if (fs.parID != ts.parID) {
		memset(&mpb, 0, sizeof(mpb));
		mpb.ioNamePtr = fs.name;
		mpb.ioVRefNum = fs.vRefNum;
		mpb.ioDirID = fs.parID;
		mpb.ioNewName = NULL;
		mpb.ioNewDirID = ts.parID;
		err = PBCatMoveSync(&mpb);
		if (err != noErr)
			return set_errno(err);
	}
	if (memcmp(fs.name, ts.name, fs.name[0] + 1) != 0) {
		err = HRename(ts.vRefNum, ts.parID, fs.name, ts.name);
		if (err != noErr)
			return set_errno(err);
	}
	return 0;
}

/* Retro68's file descriptors are File Manager reference numbers plus this
 * (its kMacRefNumOffset); lower numbers are the console. */
#define REFNUM_OFFSET 10

int __wrap__open_r(struct _reent *reent, const char *path, int flags, int mode);

int __wrap__open_r(struct _reent *reent, const char *path, int flags, int mode)
{
	FSSpec spec;
	CInfoPBRec pb;
	SInt8 perm;
	short ref;
	OSErr err = path_spec(path, &spec);

	(void)reent;
	(void)mode;
	if (err == fnfErr && (flags & O_CREAT))
		err = FSpCreate(&spec, '????', 'TEXT', smSystemScript);
	else if (err == noErr && (flags & (O_CREAT | O_EXCL)) == (O_CREAT | O_EXCL)) {
		errno = EEXIST;
		return -1;
	} else if (err == noErr) {
		err = spec_info(&spec, &pb);
		if (err == noErr && is_dir(&pb)) {
			errno = EISDIR;
			return -1;
		}
	}
	if (err != noErr)
		return set_errno(err);
	switch (flags & O_ACCMODE) {
	case O_RDONLY: perm = fsRdPerm; break;
	case O_WRONLY: perm = fsWrPerm; break;
	default:       perm = fsRdWrPerm; break;
	}
	err = FSpOpenDF(&spec, perm, &ref);
	if (err != noErr)
		return set_errno(err);
	if ((flags & O_TRUNC) && perm != fsRdPerm) {
		err = SetEOF(ref, 0);
		if (err != noErr) {
			FSClose(ref);
			return set_errno(err);
		}
	}
	return ref + REFNUM_OFFSET;
}

/* mkstemp() is renamed to this by compat/prefix68k.h; mcom_db.h declares it
 * with a const argument. The file is created here, which fails if the name
 * is taken, and then opened. */
int moz_mkstemp(const char *path)
{
	char *tmpl = (char *)path;
	static unsigned int seq;
	size_t len = strlen(path);
	unsigned int tries;

	if (len < 6 || strcmp(tmpl + len - 6, "XXXXXX") != 0) {
		errno = EINVAL;
		return -1;
	}
	for (tries = 0; tries < 1000; tries++) {
		unsigned long v = (unsigned long)TickCount() + seq++;
		FSSpec spec;
		OSErr err;
		int i;

		for (i = 0; i < 6; i++) {
			tmpl[len - 1 - i] = "0123456789abcdefghijklmnopqrstuvwxyz"[v % 36];
			v /= 36;
		}
		err = path_spec(tmpl, &spec);
		if (err == noErr)
			continue;
		if (err == fnfErr)
			err = FSpCreate(&spec, '????', 'TEXT', smSystemScript);
		if (err == dupFNErr)
			continue;
		if (err != noErr)
			return set_errno(err);
		return open(tmpl, O_RDWR);
	}
	errno = EEXIST;
	return -1;
}

time_t FE_UTCTime(void);

/* The time in UTC, for TLS's certificate checks (network/ssl/tlsio.h):
 * time() less the offset the Map control panel gives, a signed 24-bit
 * number of seconds. Read each time, so a corrected time zone counts at
 * once. */
time_t FE_UTCTime(void)
{
	MachineLocation loc;
	long delta;

	ReadLocation(&loc);
	delta = loc.u.gmtDelta & 0x00FFFFFFL;
	if (delta & 0x00800000L)
		delta -= 0x01000000L;
	return time(NULL) - delta;
}
