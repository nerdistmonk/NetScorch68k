/*
 * The random pool for TLS (see tlsrand.h).
 *
 * Inputs go into a running SHA-256 hash, each with a counter and its
 * length, so no two inputs can run together. Output comes from an
 * HMAC-DRBG (SHA-256), reseeded from the hash's current value before
 * every request: everything mixed in so far counts, and the DRBG's own
 * update after each request means earlier output can't be recovered
 * from its state.
 */
#include <string.h>

#include "tlsrand.h"
#include "xp_file.h"
#include "bearssl.h"

#define READY_BITS 128
#define MAX_BITS 256
#define SEED_LEN 32

static br_sha256_context pool;
static br_hmac_drbg_context drbg;
static XP_Bool pool_started, drbg_started;
static unsigned credit;
static unsigned long inputs;

static void
wipe(void *p, size_t len)
{
	volatile unsigned char *v = (volatile unsigned char *)p;

	while (len-- > 0)
		*v++ = 0;
}

static void
mix(const void *data, size_t len)
{
	unsigned char head[8];
	unsigned long n = ++inputs;
	int i;

	if (!pool_started) {
		br_sha256_init(&pool);
		pool_started = TRUE;
	}
	for (i = 0; i < 4; i++)
		head[i] = (unsigned char)(n >> (24 - 8 * i));
	for (i = 0; i < 4; i++)
		head[4 + i] = (unsigned char)((unsigned long)len >> (24 - 8 * i));
	br_sha256_update(&pool, head, sizeof head);
	br_sha256_update(&pool, data, len);
}

void
NET_RandAdd(const void *data, size_t len, unsigned bits)
{
	mix(data, len);
	credit = bits >= MAX_BITS - credit ? MAX_BITS : credit + bits;
}

XP_Bool
NET_RandReady(void)
{
	return credit >= READY_BITS;
}

XP_Bool
NET_RandBytes(void *out, size_t len)
{
	unsigned char seed[br_sha256_SIZE];

	if (!NET_RandReady())
		return FALSE;
	br_sha256_out(&pool, seed);
	if (drbg_started) {
		br_hmac_drbg_update(&drbg, seed, sizeof seed);
	} else {
		br_hmac_drbg_init(&drbg, &br_sha256_vtable, seed, sizeof seed);
		drbg_started = TRUE;
	}
	wipe(seed, sizeof seed);
	/* Moves the hash on, so the next request reseeds with a new value
	 * even if nothing new has come in. */
	mix("", 0);
	br_hmac_drbg_generate(&drbg, out, len);
	return TRUE;
}

void
NET_RandLoadSeed(void)
{
	unsigned char seed[SEED_LEN + 1];
	XP_File f;
	size_t n;

	f = XP_FileOpen("", xpRandomSeed, XP_FILE_READ_BIN);
	if (f) {
		n = XP_FileRead(seed, sizeof seed, f);
		XP_FileClose(f);
		/* A short or long file (a crash mid-write, say) is mixed in
		 * but not trusted. */
		NET_RandAdd(seed, n, n == SEED_LEN ? MAX_BITS : 0);
		wipe(seed, sizeof seed);
	}
	NET_RandSaveSeed();
}

void
NET_RandSaveSeed(void)
{
	unsigned char seed[SEED_LEN];
	XP_File f;
	int ok;

	if (!NET_RandBytes(seed, sizeof seed))
		return;
	f = XP_FileOpen("", xpRandomSeed, XP_FILE_WRITE_BIN);
	if (f) {
		ok = XP_FileWrite(seed, sizeof seed, f) == (int)sizeof seed;
		if (XP_FileClose(f) != 0 || !ok)
			XP_FileRemove("", xpRandomSeed);
	}
	wipe(seed, sizeof seed);
}

void
NET_RandClear(void)
{
	wipe(&pool, sizeof pool);
	wipe(&drbg, sizeof drbg);
	pool_started = drbg_started = FALSE;
	credit = 0;
	inputs = 0;
}
