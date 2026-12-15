/* Cache flushing for the 68k allocator (malloc68k.c), with the names and
 * types of Netscape's Mac allocator (lib/mac/MacMemoryAllocator). */
#ifndef MALLOC68K_H
#define MALLOC68K_H

#include <stddef.h>

/* Frees some cached memory; returns nonzero if it freed anything. */
typedef unsigned char (*MemoryCacheFlusherProc)(size_t size);

void InstallMemoryCacheFlusher(MemoryCacheFlusherProc flusher);
unsigned char CallCacheFlushers(size_t size);

#endif
