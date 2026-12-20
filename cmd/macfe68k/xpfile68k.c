/* The XP_File layer for 68k, in plain C over Retro68's libc and the File
 * Manager. It replaces cmd/macfe/utility/xp_file_mac.cp, which needs
 * PowerPlant and the Mac front end's preference code.
 *
 * Files for every type other than xpURL live in the application's folder:
 * the name is used as a relative path (a leading colon), with '/' turned
 * into ':'. xpGlobalHistory, xpHTTPCookie and xpRandomSeed have fixed
 * names there instead. The disk cache's files and its index ("CCache
 * log") are in the folder CACHE_DIR there, as in the Mac front end. xpURL
 * names are URL paths ("Volume/folder/file") and become absolute Mac
 * paths. */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <Files.h>
#include <Errors.h>
#include "xp.h"
#include "xp_file.h"
#include "net.h"
#include "xpfile68k.h"
#include "MacBinSupport.h"

#define PATH_MAX_XP 1000
/* "Cache ƒ" in MacRoman, the Mac front end's name (STR# 300). */
#define CACHE_DIR ":Cache \xC4"

void fe68k_MakeCacheFolder(void)
{
	Str63 name;
	long id;

	name[0] = (unsigned char)(sizeof CACHE_DIR - 1);
	memcpy(name + 1, CACHE_DIR, sizeof CACHE_DIR - 1);
	DirCreate(0, 0, name, &id);
}

char *fe68k_SpecPath(const FSSpec *fs, int escape)
{
	CInfoPBRec pb;
	Str63 name;
	char cname[64], *path, *esc, *t;
	long dir = fs->parID;

	path = XP_STRDUP("");
	memcpy(name, fs->name, (size_t)fs->name[0] + 1);
	for (;;) {
		memcpy(cname, name + 1, name[0]);
		cname[name[0]] = '\0';
		for (t = cname; *t; t++)
			if (*t == '/')
				*t = ':';
		esc = escape ? NET_Escape(cname, URL_PATH) : XP_STRDUP(cname);
		t = esc && path ? (char *)XP_ALLOC(strlen(esc) + strlen(path) + 2)
				: NULL;
		if (t)
			sprintf(t, "/%s%s", esc, path);
		XP_FREEIF(esc);
		XP_FREEIF(path);
		path = t;
		if (!path || dir == fsRtParID)
			break;
		memset(&pb, 0, sizeof pb);
		pb.dirInfo.ioNamePtr = name;
		pb.dirInfo.ioVRefNum = fs->vRefNum;
		pb.dirInfo.ioFDirIndex = -1;
		pb.dirInfo.ioDrDirID = dir;
		if (PBGetCatInfoSync(&pb) != noErr) {
			XP_FREE(path);
			return NULL;
		}
		dir = pb.dirInfo.ioDrParID;
	}
	return path;
}

static void url_to_native(const char *src, char *dst, int absolute)
{
	char *d = dst;
	if (!absolute)
		*d++ = ':';
	else if (*src == '/')
		src++;
	while (*src && d < dst + PATH_MAX_XP - 1) {
		if (src[0] == '%' && src[1] == '2' && src[2] == '0') {
			*d++ = ' ';
			src += 3;
		} else if (*src == '/') {
			*d++ = ':';
			src++;
		} else if (*src == ':' && absolute) {
			/* A '/' in a Mac name is ':' in the URL (fsspec_url). */
			*d++ = '/';
			src++;
		} else
			*d++ = *src++;
	}
	*d = '\0';
}

char *xp_FileName(const char *name, XP_FileType type, char *buf, char * /*unused*/)
{
	/* These types ignore the name; the file names are the Mac front end's
	 * (STR# 300 in cmd/macfe/restext/custom.r). */
	switch (type) {
	case xpGlobalHistory:
		strcpy(buf, ":Global History");
		return buf;
	case xpHTTPCookie:
		strcpy(buf, ":MagicCookie");
		return buf;
	case xpRandomSeed:
		strcpy(buf, ":Random Seed");
		return buf;
	case xpCacheFAT:
		strcpy(buf, CACHE_DIR ":CCache log");
		return buf;
	case xpCache:
		/* "" is the folder itself, for XP_OpenDir. */
		if (!name || strlen(name) > 63)
			return NULL;
		strcpy(buf, CACHE_DIR);
		if (*name) {
			strcat(buf, ":");
			strcat(buf, name);
		}
		return buf;
	default:
		break;
	}
	if (!name)
		return NULL;
	if (strlen(name) > PATH_MAX_XP - 2)
		return NULL;
	/* A file chosen for upload is an absolute path ("/Volume/dir/file",
	 * see fe68k_SpecPath); post temp files are relative names. */
	url_to_native(name, buf, type == xpURL ||
		      (type == xpFileToPost && *name == '/'));
	return buf;
}

char *xp_FilePlatformName(const char *name, char *path)
{
	if (!name || strlen(name) >= 300)
		return NULL;
	url_to_native(name, path, 1);
	return path;
}

char *XP_PlatformFileToURL(const char *native)
{
	static const char prefix[] = "file://";
	char *r, *d;
	const char *s;

	if (!native)
		return NULL;
	r = (char *)malloc(sizeof prefix + strlen(native) * 3);
	if (!r)
		return NULL;
	strcpy(r, prefix);
	d = r + sizeof prefix - 1;
	for (s = native; *s; s++) {
		if (*s == ':')
			*d++ = '/';
		else if (*s == '/')
			*d++ = ':';
		else if (*s == ' ') {
			*d++ = '%';
			*d++ = '2';
			*d++ = '0';
		} else
			*d++ = *s;
	}
	*d = '\0';
	return r;
}

char *xp_TempName(XP_FileType type, const char *prefix, char *buf, char * /*buf2*/,
		  unsigned int * /*count*/)
{
	static unsigned int counter = 1;

	if (type == xpCache)
		sprintf(buf, "cache%lu", (unsigned long)TickCount() + counter++);
	else
		sprintf(buf, "%s%u", prefix ? prefix : "tmp", counter++);
	return buf;
}

int XP_FileRemove(const char *name, XP_FileType type)
{
	char *p = WH_FileName(name, type);
	int r;

	if (!p)
		return -1;
	r = remove(p);
	free(p);
	return r;
}

int XP_FileRename(const char *from, XP_FileType fromtype, const char *to,
		  XP_FileType totype)
{
	char *f = WH_FileName(from, fromtype);
	char *t = WH_FileName(to, totype);
	int r = -1;

	if (f && t)
		r = rename(f, t);
	free(f);
	free(t);
	return r;
}

/* Reads one line terminated by LF, CR or CRLF; the terminator is returned
 * as a single LF. */
char *XP_FileReadLine(char *dest, int32 size, XP_File file)
{
	int32 n = 0;
	int c;

	if (size < 2)
		return NULL;
	while (n < size - 2 && (c = getc(file)) != EOF) {
		if (c == '\r') {
			c = getc(file);
			if (c != '\n' && c != EOF)
				ungetc(c, file);
			dest[n++] = '\n';
			break;
		}
		dest[n++] = (char)c;
		if (c == '\n')
			break;
	}
	if (n == 0)
		return NULL;
	dest[n] = '\0';
	return dest;
}

XP_Dir XP_OpenDir(const char *name, XP_FileType type)
{
	char *path = WH_FileName(name, type);
	Str255 pname;
	FSSpec spec;
	CInfoPBRec pb;
	XP_Dir dir;
	size_t len;

	if (!path)
		return NULL;
	len = strlen(path);
	if (len > 255)
		len = 255;
	pname[0] = (unsigned char)len;
	memcpy(pname + 1, path, len);
	free(path);
	if (FSMakeFSSpec(0, 0, pname, &spec) != noErr)
		return NULL;
	memset(&pb, 0, sizeof pb);
	pb.dirInfo.ioNamePtr = spec.name;
	pb.dirInfo.ioVRefNum = spec.vRefNum;
	pb.dirInfo.ioDrDirID = spec.parID;
	pb.dirInfo.ioFDirIndex = 0;
	if (PBGetCatInfoSync(&pb) != noErr || !(pb.dirInfo.ioFlAttrib & ioDirMask))
		return NULL;
	dir = (XP_Dir)calloc(1, sizeof *dir);
	if (!dir)
		return NULL;
	dir->dirSpecs.vRefNum = spec.vRefNum;
	dir->dirSpecs.parID = pb.dirInfo.ioDrDirID;
	dir->index = 0;
	dir->type = type;
	return dir;
}

void XP_CloseDir(XP_Dir dir)
{
	free(dir);
}

XP_DirEntryStruct *XP_ReadDir(XP_Dir dir)
{
	CInfoPBRec pb;
	Str255 name;
	unsigned char i;

	if (!dir)
		return NULL;
	memset(&pb, 0, sizeof pb);
	pb.hFileInfo.ioNamePtr = name;
	pb.hFileInfo.ioVRefNum = dir->dirSpecs.vRefNum;
	pb.hFileInfo.ioDirID = dir->dirSpecs.parID;
	pb.hFileInfo.ioFDirIndex = ++dir->index;
	if (PBGetCatInfoSync(&pb) != noErr)
		return NULL;
	/* A '/' in a name is ':' in URLs (see url_to_native), so folder
	 * listings link to the file rather than a path that isn't there. */
	for (i = 0; i < name[0]; i++)
		dir->dirent.d_name[i] = name[i + 1] == '/' ? ':' : (char)name[i + 1];
	dir->dirent.d_name[name[0]] = '\0';
	return &dir->dirent;
}

int XP_FileNumberOfFilesInDirectory(const char *name, XP_FileType type)
{
	XP_Dir dir = XP_OpenDir(name, type);
	int n = 0;

	if (!dir)
		return 0;
	while (XP_ReadDir(dir))
		n++;
	XP_CloseDir(dir);
	return n;
}

/* crawler.c: Mac path to the Unix-style form it uses for file URLs. */
OSErr ConvertMacPathToUnixPath(const char *macPath, char **unixPath)
{
	size_t n = strlen(macPath);
	char *p = (char *)malloc(n + 2), *s;

	if (!p)
		return memFullErr;
	p[0] = '/';
	strcpy(p + 1, macPath);
	for (s = p + 1; *s; s++)
		if (*s == ':')
			*s = '/';
		else if (*s == '/')
			*s = ':';
	*unixPath = p;
	return noErr;
}

/* mkfile.c: a local file's MIME type from its Mac file type. Not mapped yet,
 * so netlib goes by the name's extension and, failing that, sniffs the data
 * for HTML (images are recognised by their contents before this is asked). */
void FE_FileType(char * /*path*/, Bool *useDefault, char **fileType, char **encoding)
{
	*useDefault = TRUE;
	*fileType = NULL;
	*encoding = NULL;
}

/* MacBinary encoding is only used when posting files. */
int MB_Stat(const char * /*name*/, XP_StatStruct * /*outStat*/, XP_FileType /*type*/)
{
	return -1;
}

OSErr MB_Open(const char * /*name*/, MB_FileSpec * /*spec*/)
{
	return fnfErr;
}

int32 MB_Read(char * /*buf*/, int /*bufSize*/, MB_FileSpec * /*spec*/)
{
	return 0;
}

void MB_Close(MB_FileSpec * /*spec*/)
{
}
