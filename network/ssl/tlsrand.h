/*
 * The random pool for TLS. BearSSL has no random source on the Mac, so
 * the front end feeds this pool (timings, mouse and key events, network
 * timing), crediting each input with a cautious guess of its entropy.
 * TLS asks it for its seed, and gets none until 128 bits have been
 * credited: with too little entropy NetScorch refuses TLS rather than
 * guess. A seed file carries 256 bits from one run to the next.
 */
#ifndef TLSRAND_H
#define TLSRAND_H

#include <stddef.h>

#include "xp.h"

/* Mixes len bytes into the pool, crediting them with bits of entropy
 * (0 when unsure: the bytes are still mixed in). */
extern void NET_RandAdd(const void *data, size_t len, unsigned bits);

/* TRUE once 128 bits have been credited. */
extern XP_Bool NET_RandReady(void);

/* Fills out with len random bytes. FALSE, with out untouched, if the
 * pool isn't ready. */
extern XP_Bool NET_RandBytes(void *out, size_t len);

/* Mixes in the seed file, crediting it 256 bits if it is whole, then
 * replaces it at once, so a crash can't make the next run reuse it. */
extern void NET_RandLoadSeed(void);

/* Writes a new seed file, if the pool is ready. Called at quit. */
extern void NET_RandSaveSeed(void);

/* Wipes the pool; nothing is credited afterwards. */
extern void NET_RandClear(void);

#endif
