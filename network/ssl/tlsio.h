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
 * time now (FE_UTCTime), unless the user has chosen to trust that
 * certificate for that host (NET_TLSContinue). The keys come from the random pool
 * (tlsrand.h): with too little entropy, no TLS.
 *
 * The last few servers' sessions are kept until NetScorch quits, and a
 * new connection to one (the same name and port) offers to resume its
 * session, which skips the certificate check and the public-key work.
 * A connection made while another to the same server is part-way through
 * a full handshake waits for it to finish, then resumes its session, so a
 * page's images don't each pay for a full handshake.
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

/* Whether sock has TLS with its handshake done and its certificate
 * passing the check: not when the user chose to trust it ("load anyway"),
 * so such a page gets no secure mark. */
extern XP_Bool NET_TLSSecure(PRFileDesc *sock);

/* After a failed certificate check: the SHA-256 of the server's own
 * certificate (FALSE if it couldn't be read). */
extern XP_Bool NET_TLSCertHash(PRFileDesc *sock, unsigned char hash[32]);

/* After a failed certificate check the user may override (any but a
 * weak key, if the server's certificate could be read): a one-time token
 * for an error page's "load anyway" link, which NET_TLSContinue takes;
 * NULL if there's no such choice. The caller frees it. Only the latest
 * few offers are kept. */
extern char *NET_TLSOffer(PRFileDesc *sock, const char *url);

/* Takes an offer's token: from now until NetScorch quits, that
 * certificate is trusted for that host's name (any port), and the URL
 * the offer was for is returned, for the caller to load and free. NULL
 * if the token isn't one on offer (each works once). */
extern char *NET_TLSContinue(const char *token);

/* Trusts these anchors as well as NET_TLSRoots, in place of any given
 * before (the caller keeps them alive). */
extern void NET_TLSSetExtraAnchors(const br_x509_trust_anchor *tas,
				   size_t count);

/* Trusts the certificates in a file's contents (DER, or PEM with any
 * number of certificates; other PEM objects such as keys are skipped) as
 * well as those already added, until NetScorch quits: a CA certificate
 * for all it signs, any other for itself only (tlstrust.c). Returns how
 * many were added; 0 if none could be read. At most 64 in all. */
extern int NET_TLSAddTrusted(const unsigned char *data, size_t len);

/* The HTML page shown in place of url, whose certificate check on sock
 * failed with code (MK_TLS_CERT_...; host is url's host part): what went
 * wrong, and a link to load it anyway if the user may (NET_TLSOffer).
 * NULL if out of memory. The caller frees it (tlspage.c). */
extern char *NET_TLSErrorPage(PRFileDesc *sock, int code, const char *host,
			      const char *url);

/* For the protocols netlib loads besides https: if status is a failed
 * certificate check and ce is loading a document, shows that page in its
 * place. FALSE if it wasn't shown (tlspage.c). */
struct _ActiveEntry;
extern XP_Bool NET_TLSShowErrorPage(struct _ActiveEntry *ce,
				    PRFileDesc *sock, int status,
				    const char *host);

/* From the front end: the time now in UTC, as seconds since 1970. */
extern time_t FE_UTCTime(void);

#endif
