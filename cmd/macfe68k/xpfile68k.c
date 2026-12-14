/* The XP_File layer for 68k, in plain C over Retro68's libc and the File
 * Manager. It replaces cmd/macfe/utility/xp_file_mac.cp, which needs
 * PowerPlant and the Mac front end's preference code.
 *
 * Files for every type other than xpURL live in the application's folder:
 * the name is used as a relative path (a leading colon), with '/' turned
 * into ':'. xpURL names are URL paths ("Volume/folder/file") and become
 * absolute Mac paths. */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <fcntl.h>
#include <Files.h>
#include <Errors.h>
#include "xp.h"
#include "xp_file.h"
#include "MacBinSupport.h"

extern int open(const char *, int, ...);

#define PATH_MAX_XP 1000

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
		} else
			*d++ = *src++;
	}
	*d = '\0';
}

char *xp_FileName(const char *name, XP_FileType type, char *buf, char * /*unused*/)
{
	if (!name)
		return NULL;
	if (strlen(name) > PATH_MAX_XP - 2)
		return NULL;
	url_to_native(name, buf, type == xpURL);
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

	if (!dir)
		return NULL;
	memset(&pb, 0, sizeof pb);
	pb.hFileInfo.ioNamePtr = name;
	pb.hFileInfo.ioVRefNum = dir->dirSpecs.vRefNum;
	pb.hFileInfo.ioDirID = dir->dirSpecs.parID;
	pb.hFileInfo.ioFDirIndex = ++dir->index;
	if (PBGetCatInfoSync(&pb) != noErr)
		return NULL;
	memcpy(dir->dirent.d_name, name + 1, name[0]);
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
	for (s = p; *s; s++)
		if (*s == ':')
			*s = '/';
	*unixPath = p;
	return noErr;
}

/* mkstemp() is renamed to this by compat/prefix68k.h; mcom_db.h declares it with a const argument. */
int moz_mkstemp(const char *path)
{
	char *tmpl = (char *)path;
	static unsigned int seq;
	size_t len = strlen(path);
	unsigned int tries;

	if (len < 6 || strcmp(tmpl + len - 6, "XXXXXX") != 0)
		return -1;
	for (tries = 0; tries < 1000; tries++) {
		unsigned long v = (unsigned long)TickCount() + seq++;
		int i, fd;

		for (i = 0; i < 6; i++) {
			tmpl[len - 1 - i] = "0123456789abcdefghijklmnopqrstuvwxyz"[v % 36];
			v /= 36;
		}
		fd = open(tmpl, O_RDWR | O_CREAT | O_EXCL, 0600);
		if (fd >= 0)
			return fd;
	}
	return -1;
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
