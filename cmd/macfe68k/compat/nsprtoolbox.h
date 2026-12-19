/* Prototypes for the toolbox helpers in nsprtoolbox.c, which stand in for
   the MoreFiles and NSStdLib routines NSPR's Mac layer expected. */
#ifndef NSPRTOOLBOX_H
#define NSPRTOOLBOX_H

#include <Files.h>
#include <CodeFragments.h>

OSErr FSpLocationFromFullPath(short len, const void *path, FSSpec *spec);
OSErr NSFindSymbol(CFragConnectionID connID, ConstStr255Param name,
                   Ptr *addr, CFragSymbolClass *symClass);

#endif
