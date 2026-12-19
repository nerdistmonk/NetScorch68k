/* Toolbox-side functions NSPR's Mac layer expected from CodeWarrior-era
   libraries (MoreFiles, NSStdLib). C calling convention, matching how
   NSPR calls them. */
#include <Files.h>
#include <CodeFragments.h>
#include <string.h>
#include "nsprtoolbox.h"

long _MD_MacCloseFile(long refNum)
{
	return FSClose((short)refNum);
}

/* Mac full path ("Vol:dir:file") to FSSpec, like MoreFiles' version. A
   missing file in an existing folder gives fnfErr with a valid spec. */
OSErr FSpLocationFromFullPath(short len, const void *path, FSSpec *spec)
{
	Str255 p;

	if (len < 0 || len > 255)
		return paramErr;
	p[0] = (unsigned char)len;
	memcpy(p + 1, path, len);
	return FSMakeFSSpec(0, 0, p, spec);
}

/* 68k has no Code Fragment Manager, so NSPR's dynamic loading cannot find symbols. */
OSErr NSFindSymbol(CFragConnectionID connID, ConstStr255Param name,
                   Ptr *addr, CFragSymbolClass *symClass)
{
	(void)connID; (void)name; (void)addr; (void)symClass;
	return cfragNoSymbolErr;
}
