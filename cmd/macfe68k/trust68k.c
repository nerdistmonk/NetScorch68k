/* The Mac's "Trusted Certificates" folder, next to NetScorch: every
 * certificate file in it (DER or PEM; a CA's, or a server's own) is
 * trusted as well as the built-in roots (network/ssl/tlstrust.c). The
 * folder is read at launch and made, empty, if it's missing, so it's
 * there to drop files into. Files that hold no certificate (the Finder's
 * own, say) are skipped. */

#include <string.h>
#include <Files.h>
#include <Errors.h>
#include "xp.h"
#include "tlsio.h"
#include "trust68k.h"

#define TRUST_DIR ":Trusted Certificates"
/* A PEM bundle of a few dozen certificates; anything bigger isn't one. */
#define MAX_FILE 65536L

static void load_file(long dir, ConstStr255Param name, long size)
{
	unsigned char *buf;
	short ref;
	long n = size;

	if (size <= 0 || size > MAX_FILE)
		return;
	buf = (unsigned char *)XP_ALLOC(size);
	if (!buf)
		return;
	if (HOpenDF(0, dir, name, fsRdPerm, &ref) == noErr) {
		if (FSRead(ref, &n, buf) == noErr && n == size)
			NET_TLSAddTrusted(buf, (size_t)n);
		FSClose(ref);
	}
	XP_FREE(buf);
}

void fe68k_LoadTrusted(void)
{
	CInfoPBRec pb;
	Str63 name;
	long dir;
	short i;

	name[0] = (unsigned char)(sizeof TRUST_DIR - 1);
	memcpy(name + 1, TRUST_DIR, sizeof TRUST_DIR - 1);
	memset(&pb, 0, sizeof pb);
	pb.dirInfo.ioNamePtr = name;
	if (PBGetCatInfoSync(&pb) != noErr) {
		DirCreate(0, 0, name, &dir);
		return;
	}
	if (!(pb.dirInfo.ioFlAttrib & ioDirMask))
		return;
	dir = pb.dirInfo.ioDrDirID;
	for (i = 1; ; i++) {
		memset(&pb, 0, sizeof pb);
		pb.hFileInfo.ioNamePtr = name;
		pb.hFileInfo.ioFDirIndex = i;
		pb.hFileInfo.ioDirID = dir;
		if (PBGetCatInfoSync(&pb) != noErr)
			break;
		if (!(pb.hFileInfo.ioFlAttrib & ioDirMask))
			load_file(dir, name, pb.hFileInfo.ioFlLgLen);
	}
}
