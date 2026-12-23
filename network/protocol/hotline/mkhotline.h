/* Hotline folders and downloads for NetScorch68k. */
#ifndef MKHOTLINE_H
#define MKHOTLINE_H

#include "structs.h"

extern void NET_InitHotlineProtocol(void);

/* The front end's, for the rest of a Mac file once the stream has the data
 * fork: both do nothing unless cx is saving it to disk. The first returns 0,
 * or an error to end the load; the second comes last, before the stream
 * completes. */
extern int FE_SaveResourceFork(MWContext *cx, const char *buf, int32 len);
extern void FE_SetFinderFlags(MWContext *cx, uint16 flags);

#endif
