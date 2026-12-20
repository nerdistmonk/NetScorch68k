/*
 * TLS for netlib's sockets, with BearSSL.
 *
 * NET_TLSStart puts a TLS layer on top of a connected socket (an NSPR I/O
 * layer, so the same PRFileDesc goes on being used: PR_Read and PR_Write
 * then carry plaintext, PR_Poll reports data already decrypted as
 * readable, and PR_Close sends close_notify and closes the socket).
 * NET_TLSHandshake is then called whenever the socket is readable until
 * the handshake is done. Both are non-blocking.
 *
 * The server's certificate chain is checked against NET_TLSRoots (and any
 * anchors from NET_TLSSetExtraAnchors), for the host's name and for the
 * time now (FE_UTCTime). The keys come from the random pool
 * (tlsrand.h): with too little entropy, no TLS.
 */
#ifndef TLSIO_H
#define TLSIO_H

#include <stddef.h>
#include <time.h>

#include "xp.h"
#include "prio.h"
#include "bearssl.h"

/* Starts TLS on sock, connected to host (a URL's host part: any
 * user@ and :port are ignored). Returns 0, or a negative MK_ error code,
 * in which case the socket is unchanged. */
extern int NET_TLSStart(PRFileDesc *sock, const char *host);

/* Moves the handshake on: 1 when it's done, 0 while it's waiting for the
 * network, or a negative MK_ error code (MK_TLS_...). */
extern int NET_TLSHandshake(PRFileDesc *sock);

/* The BearSSL error code (BR_ERR_...) that ended sock's TLS, 0 if none. */
extern int NET_TLSError(PRFileDesc *sock);

/* Trusts these anchors as well as NET_TLSRoots (the caller keeps them
 * alive); for the host harness's test CA. */
extern void NET_TLSSetExtraAnchors(const br_x509_trust_anchor *tas,
				   size_t count);

/* From the front end: the time now in UTC, as seconds since 1970. */
extern time_t FE_UTCTime(void);

#endif
