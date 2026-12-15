/* malloc for 68k Macs.
 *
 * Retro68's malloc is a bare NewPtr. The browser makes thousands of small
 * allocations, and with a couple of thousand blocks in a nearly full heap
 * each NewPtr takes milliseconds while the Memory Manager searches and
 * compacts the heap. Here requests of up to SMALL_MAX bytes are carved out
 * of PAGE_BYTES pages, one size class per page; larger ones still go to
 * NewPtr. When the heap is full, the registered cache flushers free memory
 * and the allocation is retried.
 *
 * Every block is preceded by a 4-byte word: the page it belongs to, or 0
 * for a NewPtr block. Defining all of Retro68's malloc.c entry points here
 * keeps its malloc out of the link. */

#include <errno.h>
#include <reent.h>
#include <stdint.h>
#include <string.h>
#include <Memory.h>
#include "malloc68k.h"

#define PAGE_BYTES	2048
#define SMALL_MAX	256
#define NCLASS		16
#define HDR		4
#define MAX_FLUSHERS	4

typedef struct Page Page;
struct Page {
	Page *prev, *next;	/* in avail[cls] while it has room */
	void *free;		/* freed blocks, linked through their first word */
	char *bump;		/* first slot never handed out */
	char *end;		/* end of the last whole slot */
	unsigned short live;
	unsigned short cls;
};

static const unsigned short class_size[NCLASS] = {
	8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256
};

/* Size class for (n + 7) / 8, n from 1 to SMALL_MAX. */
static const unsigned char class_of[SMALL_MAX / 8 + 1] = {
	0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 8, 9, 9, 10, 10, 11, 11,
	12, 12, 12, 12, 13, 13, 13, 13, 14, 14, 14, 14, 15, 15, 15, 15
};

static Page *avail[NCLASS];
static MemoryCacheFlusherProc flushers[MAX_FLUSHERS];
static int nflushers;
static int reclaiming;

void InstallMemoryCacheFlusher(MemoryCacheFlusherProc flusher)
{
	if (nflushers < MAX_FLUSHERS)
		flushers[nflushers++] = flusher;
}

unsigned char CallCacheFlushers(size_t size)
{
	int i;

	for (i = 0; i < nflushers; i++)
		if (flushers[i](size))
			return 1;
	return 0;
}

static void link_page(Page *pg)
{
	pg->prev = NULL;
	pg->next = avail[pg->cls];
	if (pg->next)
		pg->next->prev = pg;
	avail[pg->cls] = pg;
}

static void unlink_page(Page *pg)
{
	if (pg->prev)
		pg->prev->next = pg->next;
	else
		avail[pg->cls] = pg->next;
	if (pg->next)
		pg->next->prev = pg->prev;
}

/* Releases pages with no blocks in use; returns nonzero if there were any. */
static int drop_empty_pages(void)
{
	Page *pg, *next;
	int i, dropped = 0;

	for (i = 0; i < NCLASS; i++)
		for (pg = avail[i]; pg; pg = next) {
			next = pg->next;
			if (pg->live == 0) {
				unlink_page(pg);
				DisposePtr((Ptr)pg);
				dropped = 1;
			}
		}
	return dropped;
}

/* Frees memory for a failed allocation of n bytes; returns nonzero if
 * anything was freed. The flushers free through this allocator, and any
 * allocation they make fails rather than flushing again. */
static int reclaim(size_t n)
{
	int freed;

	if (reclaiming)
		return 0;
	reclaiming = 1;
	freed = drop_empty_pages() || CallCacheFlushers(n);
	reclaiming = 0;
	return freed;
}

static Ptr new_block(Size n, int clear)
{
	Ptr p;

	for (;;) {
		p = clear ? NewPtrClear(n) : NewPtr(n);
		if (p || !reclaim((size_t)n))
			return p;
	}
}

static void *small_alloc(int cls)
{
	Page *pg = avail[cls];
	char *p;

	if (!pg) {
		unsigned slot = HDR + class_size[cls];

		pg = (Page *)new_block(PAGE_BYTES, 0);
		if (!pg)
			return NULL;
		pg->free = NULL;
		pg->bump = (char *)(pg + 1);
		pg->end = pg->bump + (PAGE_BYTES - sizeof(Page)) / slot * slot;
		pg->live = 0;
		pg->cls = cls;
		link_page(pg);
	}
	if (pg->free) {
		p = pg->free;
		pg->free = *(void **)p;
	} else {
		*(Page **)pg->bump = pg;
		p = pg->bump + HDR;
		pg->bump += HDR + class_size[cls];
	}
	pg->live++;
	if (!pg->free && pg->bump == pg->end)
		unlink_page(pg);
	return p;
}

static void small_free(Page *pg, void *p)
{
	int was_full = !pg->free && pg->bump == pg->end;

	*(void **)p = pg->free;
	pg->free = p;
	pg->live--;
	if (was_full)
		link_page(pg);
	else if (pg->live == 0 && (avail[pg->cls] != pg || pg->next)) {
		/* Keep one empty page per class so that a block allocated
		 * and freed over and over doesn't cost a NewPtr each time. */
		unlink_page(pg);
		DisposePtr((Ptr)pg);
	}
}

static Page *owner(void *p)
{
	return ((Page **)p)[-1];
}

static void *alloc(size_t n, int clear)
{
	char *b;

	if (n <= SMALL_MAX) {
		void *p = small_alloc(class_of[(n + 7) / 8]);

		if (p && clear)
			memset(p, 0, n);
		return p;
	}
	if (n > 0x7FFFFFFF - HDR)
		return NULL;
	b = new_block((Size)(n + HDR), clear);
	if (!b)
		return NULL;
	*(Page **)b = NULL;
	return b + HDR;
}

static void release(void *p)
{
	Page *pg;

	if (!p)
		return;
	pg = owner(p);
	if (pg)
		small_free(pg, p);
	else
		DisposePtr((Ptr)p - HDR);
}

static size_t usable_size(void *p)
{
	Page *pg = owner(p);

	return pg ? class_size[pg->cls] : (size_t)GetPtrSize((Ptr)p - HDR) - HDR;
}

void *_malloc_r(struct _reent *r, size_t n)
{
	void *p = alloc(n, 0);

	if (!p)
		r->_errno = ENOMEM;
	return p;
}

void *_calloc_r(struct _reent *r, size_t count, size_t size)
{
	void *p = NULL;

	if (!size || count <= SIZE_MAX / size)
		p = alloc(count * size, 1);
	if (!p)
		r->_errno = ENOMEM;
	return p;
}

void _free_r(struct _reent *r, void *p)
{
	(void)r;
	release(p);
}

void *_realloc_r(struct _reent *r, void *p, size_t n)
{
	size_t old;
	void *q;

	if (!p)
		return _malloc_r(r, n);
	if (n == 0) {
		release(p);
		return NULL;
	}
	if (owner(p)) {
		if (n <= class_size[owner(p)->cls])
			return p;
	} else if (n <= 0x7FFFFFFF - HDR) {
		SetPtrSize((Ptr)p - HDR, (Size)(n + HDR));
		if (MemError() == noErr)
			return p;
	}
	q = _malloc_r(r, n);
	if (!q)
		return NULL;
	old = usable_size(p);
	memcpy(q, p, old < n ? old : n);
	release(p);
	return q;
}

void *malloc(size_t n)
{
	return _malloc_r(_REENT, n);
}

void *calloc(size_t count, size_t size)
{
	return _calloc_r(_REENT, count, size);
}

void free(void *p)
{
	release(p);
}

void *realloc(void *p, size_t n)
{
	return _realloc_r(_REENT, p, n);
}
