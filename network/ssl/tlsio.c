/*
 * TLS for netlib's sockets, with BearSSL (see tlsio.h).
 *
 * The record pump moves bytes between the BearSSL engine and the socket
 * underneath until the engine can do what's asked (give plaintext, take
 * plaintext, or finish the handshake) or the socket would block, in which
 * case the caller gets PR_WOULD_BLOCK_ERROR and netlib waits for the
 * socket, as it does without TLS. Records the socket wouldn't take are
 * sent on the next call, including PR_Poll's.
 */
#include <string.h>

#include "tlsio.h"
#include "tlsrand.h"
#include "tlsroots.h"
#include "prerror.h"
#include "prmem.h"

extern int MK_OUT_OF_MEMORY;
extern int MK_TLS_NO_RANDOM;
extern int MK_TLS_CERT_UNTRUSTED;
extern int MK_TLS_CERT_WRONG_NAME;
extern int MK_TLS_CERT_EXPIRED;
extern int MK_TLS_CERT_BAD;
extern int MK_TLS_TOO_OLD;
extern int MK_TLS_FAILED;
extern int SSL_ERROR_BAD_SERVER;

/* As BearSSL's "full" client profile, less the 3DES suites (Sweet32). */
static const uint16_t suites[] = {
	BR_TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256,
	BR_TLS_ECDHE_RSA_WITH_CHACHA20_POLY1305_SHA256,
	BR_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,
	BR_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,
	BR_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384,
	BR_TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384,
	BR_TLS_ECDHE_ECDSA_WITH_AES_128_CCM,
	BR_TLS_ECDHE_ECDSA_WITH_AES_256_CCM,
	BR_TLS_ECDHE_ECDSA_WITH_AES_128_CCM_8,
	BR_TLS_ECDHE_ECDSA_WITH_AES_256_CCM_8,
	BR_TLS_ECDHE_ECDSA_WITH_AES_128_CBC_SHA256,
	BR_TLS_ECDHE_RSA_WITH_AES_128_CBC_SHA256,
	BR_TLS_ECDHE_ECDSA_WITH_AES_256_CBC_SHA384,
	BR_TLS_ECDHE_RSA_WITH_AES_256_CBC_SHA384,
	BR_TLS_ECDHE_ECDSA_WITH_AES_128_CBC_SHA,
	BR_TLS_ECDHE_RSA_WITH_AES_128_CBC_SHA,
	BR_TLS_ECDHE_ECDSA_WITH_AES_256_CBC_SHA,
	BR_TLS_ECDHE_RSA_WITH_AES_256_CBC_SHA,
	BR_TLS_ECDH_ECDSA_WITH_AES_128_GCM_SHA256,
	BR_TLS_ECDH_RSA_WITH_AES_128_GCM_SHA256,
	BR_TLS_ECDH_ECDSA_WITH_AES_256_GCM_SHA384,
	BR_TLS_ECDH_RSA_WITH_AES_256_GCM_SHA384,
	BR_TLS_ECDH_ECDSA_WITH_AES_128_CBC_SHA256,
	BR_TLS_ECDH_RSA_WITH_AES_128_CBC_SHA256,
	BR_TLS_ECDH_ECDSA_WITH_AES_256_CBC_SHA384,
	BR_TLS_ECDH_RSA_WITH_AES_256_CBC_SHA384,
	BR_TLS_ECDH_ECDSA_WITH_AES_128_CBC_SHA,
	BR_TLS_ECDH_RSA_WITH_AES_128_CBC_SHA,
	BR_TLS_ECDH_ECDSA_WITH_AES_256_CBC_SHA,
	BR_TLS_ECDH_RSA_WITH_AES_256_CBC_SHA,
	BR_TLS_RSA_WITH_AES_128_GCM_SHA256,
	BR_TLS_RSA_WITH_AES_256_GCM_SHA384,
	BR_TLS_RSA_WITH_AES_128_CCM,
	BR_TLS_RSA_WITH_AES_256_CCM,
	BR_TLS_RSA_WITH_AES_128_CCM_8,
	BR_TLS_RSA_WITH_AES_256_CCM_8,
	BR_TLS_RSA_WITH_AES_128_CBC_SHA256,
	BR_TLS_RSA_WITH_AES_256_CBC_SHA256,
	BR_TLS_RSA_WITH_AES_128_CBC_SHA,
	BR_TLS_RSA_WITH_AES_256_CBC_SHA
};

/* One connection's TLS: the layer's secret. */
typedef struct TLSConn {
	br_ssl_client_context cc;
	br_x509_minimal_context xc;
	XP_Bool eof;		/* the socket has reached its end */
	PRErrorCode ioerr;	/* the socket's error, 0 if none */
	int err;		/* the BearSSL error that ended TLS, 0 if none */
	unsigned char buf[BR_SSL_BUFSIZE_BIDI];
} TLSConn;

#define CONN(fd) ((TLSConn *)(void *)(fd)->secret)

static PRDescIdentity tls_identity = PR_INVALID_IO_LAYER;
static PRIOMethods tls_methods;

static const br_x509_trust_anchor *anchors = NET_TLSRoots;
static size_t anchor_count;
static br_x509_trust_anchor *merged;

static void
wipe(void *p, size_t len)
{
	volatile unsigned char *v = (volatile unsigned char *)p;

	while (len-- > 0)
		*v++ = 0;
}

static void
free_conn(TLSConn *tc)
{
	wipe(tc, sizeof *tc);
	PR_Free(tc);
}

/* Sends the records the engine has until there are none or the socket
 * would block; FALSE if the socket failed. */
static XP_Bool
send_out(TLSConn *tc, PRFileDesc *lower)
{
	br_ssl_engine_context *eng = &tc->cc.eng;

	while (!tc->ioerr &&
	       (br_ssl_engine_current_state(eng) & BR_SSL_SENDREC)) {
		size_t len;
		unsigned char *p = br_ssl_engine_sendrec_buf(eng, &len);
		PRInt32 n = lower->methods->write(lower, p, (PRInt32)len);

		if (n > 0)
			br_ssl_engine_sendrec_ack(eng, (size_t)n);
		else if (n < 0 && PR_GetError() != PR_WOULD_BLOCK_ERROR)
			tc->ioerr = PR_GetError();
		else
			break;
	}
	return !tc->ioerr;
}

/* The record pump: 1 once the engine's state has one of want's bits, 0 if
 * the socket would block first, -1 if TLS or the socket has ended (see
 * tc's eof, ioerr and err). */
static int
pump(TLSConn *tc, PRFileDesc *lower, unsigned want)
{
	br_ssl_engine_context *eng = &tc->cc.eng;

	for (;;) {
		unsigned st;
		size_t len;
		unsigned char *p;
		PRInt32 n;

		if (!send_out(tc, lower))
			return -1;
		st = br_ssl_engine_current_state(eng);
		if (st & BR_SSL_CLOSED) {
			tc->err = br_ssl_engine_last_error(eng);
			return -1;
		}
		if (st & want)
			return 1;
		if (tc->eof)
			return -1;
		if (!(st & BR_SSL_RECVREC))
			return 0;	/* records still to send */
		p = br_ssl_engine_recvrec_buf(eng, &len);
		n = lower->methods->read(lower, p, (PRInt32)len);
		if (n > 0) {
			br_ssl_engine_recvrec_ack(eng, (size_t)n);
		} else if (n == 0) {
			tc->eof = TRUE;
		} else if (PR_GetError() == PR_WOULD_BLOCK_ERROR) {
			return 0;
		} else {
			tc->ioerr = PR_GetError();
			return -1;
		}
	}
}

/* What a read or write returns once the pump has said TLS has ended. */
static PRInt32
ended(TLSConn *tc, XP_Bool reading)
{
	if (tc->ioerr) {
		PR_SetError(tc->ioerr, 0);
		return -1;
	}
	if (tc->err) {
		PR_SetError(SSL_ERROR_BAD_SERVER, tc->err);
		return -1;
	}
	/* The server closed, with close_notify or (as many do) without: the
	 * end of the data, as for a plain socket. */
	if (reading)
		return 0;
	PR_SetError(PR_CONNECT_RESET_ERROR, 0);
	return -1;
}

static PRInt32 PR_CALLBACK
tls_read(PRFileDesc *fd, void *buf, PRInt32 amount)
{
	TLSConn *tc = CONN(fd);
	br_ssl_engine_context *eng = &tc->cc.eng;
	unsigned char *p;
	size_t len;
	int r;

	if (amount <= 0)
		return 0;
	r = pump(tc, fd->lower, BR_SSL_RECVAPP);
	if (r == 0) {
		PR_SetError(PR_WOULD_BLOCK_ERROR, 0);
		return -1;
	}
	if (r < 0)
		return ended(tc, TRUE);
	p = br_ssl_engine_recvapp_buf(eng, &len);
	if (len > (size_t)amount)
		len = (size_t)amount;
	memcpy(buf, p, len);
	br_ssl_engine_recvapp_ack(eng, len);
	return (PRInt32)len;
}

static PRInt32 PR_CALLBACK
tls_write(PRFileDesc *fd, const void *buf, PRInt32 amount)
{
	TLSConn *tc = CONN(fd);
	br_ssl_engine_context *eng = &tc->cc.eng;
	unsigned char *p;
	size_t len;
	int r;

	if (amount <= 0)
		return 0;
	r = pump(tc, fd->lower, BR_SSL_SENDAPP);
	if (r == 0) {
		PR_SetError(PR_WOULD_BLOCK_ERROR, 0);
		return -1;
	}
	if (r < 0)
		return ended(tc, FALSE);
	p = br_ssl_engine_sendapp_buf(eng, &len);
	if (len > (size_t)amount)
		len = (size_t)amount;
	memcpy(p, buf, len);
	br_ssl_engine_sendapp_ack(eng, len);
	br_ssl_engine_flush(eng, 0);
	/* A failure here shows on the next call. */
	(void)send_out(tc, fd->lower);
	return (PRInt32)len;
}

/* Readable without waiting for the socket: plaintext already decrypted,
 * or an end a read will report. Sends any records left over, too. */
static PRInt16 PR_CALLBACK
tls_poll(PRFileDesc *fd, PRInt16 in_flags, PRInt16 *out_flags)
{
	TLSConn *tc = CONN(fd);

	*out_flags = 0;
	if (send_out(tc, fd->lower) && !tc->eof &&
	    !(br_ssl_engine_current_state(&tc->cc.eng) &
	      (BR_SSL_RECVAPP | BR_SSL_CLOSED)))
		return in_flags;
	if (in_flags & PR_POLL_READ)
		*out_flags = PR_POLL_READ;
	return in_flags;
}

static PRStatus PR_CALLBACK
tls_close(PRFileDesc *fd)
{
	TLSConn *tc = CONN(fd);
	PRFileDesc *lower = fd->lower;
	PRStatus rv;

	if (tc) {
		/* close_notify, if the socket takes it now */
		if (!tc->eof && !tc->ioerr && !tc->err) {
			br_ssl_engine_close(&tc->cc.eng);
			(void)send_out(tc, lower);
		}
		free_conn(tc);
	}
	fd->secret = NULL;
	/* Unlinked first: the destructor mustn't touch the closed socket. */
	fd->lower = NULL;
	lower->higher = NULL;
	rv = lower->methods->close(lower);
	fd->dtor(fd);
	return rv;
}

/* host's name, less any user@, :port, [] and final dot. */
static XP_Bool
host_name(const char *host, char *out, size_t size)
{
	const char *at = strrchr(host, '@'), *end;
	size_t len;

	if (at)
		host = at + 1;
	if (*host == '[') {
		end = strchr(++host, ']');
		if (!end)
			return FALSE;
	} else {
		end = strchr(host, ':');
		if (!end)
			end = host + strlen(host);
	}
	len = (size_t)(end - host);
	if (len > 0 && host[len - 1] == '.')
		len--;
	if (len == 0 || len >= size)
		return FALSE;
	memcpy(out, host, len);
	out[len] = '\0';
	return TRUE;
}

void
NET_TLSSetExtraAnchors(const br_x509_trust_anchor *tas, size_t count)
{
	br_x509_trust_anchor *all;

	all = (br_x509_trust_anchor *)PR_Malloc(
		(PRUint32)((NET_TLSRootCount + count) * sizeof *all));
	if (!all)
		return;
	memcpy(all, NET_TLSRoots, NET_TLSRootCount * sizeof *all);
	memcpy(all + NET_TLSRootCount, tas, count * sizeof *all);
	PR_FREEIF(merged);
	merged = all;
	anchors = all;
	anchor_count = NET_TLSRootCount + count;
}

int
NET_TLSStart(PRFileDesc *sock, const char *host)
{
	char name[256];
	unsigned char seed[32];
	TLSConn *tc;
	PRFileDesc *layer;
	time_t now;
	br_ssl_engine_context *eng;

	if (!host_name(host, name, sizeof name))
		return MK_TLS_FAILED;
	if (!NET_RandReady())
		return MK_TLS_NO_RANDOM;
	if (tls_identity == PR_INVALID_IO_LAYER) {
		tls_identity = PR_GetUniqueIdentity("NetScorch TLS");
		if (tls_identity == PR_INVALID_IO_LAYER)
			return MK_OUT_OF_MEMORY;
		tls_methods = *PR_GetDefaultIOMethods();
		tls_methods.close = tls_close;
		tls_methods.read = tls_read;
		tls_methods.write = tls_write;
		tls_methods.poll = tls_poll;
	}
	if (!anchor_count && anchors == NET_TLSRoots)
		anchor_count = NET_TLSRootCount;

	tc = (TLSConn *)PR_Calloc(1, sizeof *tc);
	if (!tc)
		return MK_OUT_OF_MEMORY;
	eng = &tc->cc.eng;
	br_ssl_client_init_full(&tc->cc, &tc->xc, anchors, anchor_count);
	br_ssl_engine_set_versions(eng, BR_TLS12, BR_TLS12);
	br_ssl_engine_set_suites(eng, suites, sizeof suites / sizeof suites[0]);
	br_ssl_engine_set_buffer(eng, tc->buf, sizeof tc->buf, 1);
	/* BearSSL counts days from 1 January of year 0. */
	now = FE_UTCTime();
	br_x509_minimal_set_time(&tc->xc,
				 (uint32_t)(now / 86400) + 719528,
				 (uint32_t)(now % 86400));
	if (!NET_RandBytes(seed, sizeof seed)) {
		free_conn(tc);
		return MK_TLS_NO_RANDOM;
	}
	br_ssl_engine_inject_entropy(eng, seed, sizeof seed);
	wipe(seed, sizeof seed);
	if (!br_ssl_client_reset(&tc->cc, name, 0)) {
		free_conn(tc);
		return MK_TLS_FAILED;
	}

	layer = PR_CreateIOLayerStub(tls_identity, &tls_methods);
	if (!layer) {
		free_conn(tc);
		return MK_OUT_OF_MEMORY;
	}
	layer->secret = (PRFilePrivate *)(void *)tc;
	if (PR_PushIOLayer(sock, PR_TOP_IO_LAYER, layer) != PR_SUCCESS) {
		layer->secret = NULL;
		layer->dtor(layer);
		free_conn(tc);
		return MK_TLS_FAILED;
	}
	return 0;
}

int
NET_TLSHandshake(PRFileDesc *sock)
{
	TLSConn *tc;
	int r;

	if (sock->identity != tls_identity || !sock->secret)
		return MK_TLS_FAILED;
	tc = CONN(sock);
	r = pump(tc, sock->lower, BR_SSL_SENDAPP | BR_SSL_RECVAPP);
	if (r >= 0)
		return r;
	if (!tc->err)
		tc->err = BR_ERR_IO;	/* the connection ended or failed */
	switch (tc->err) {
	case BR_ERR_X509_NOT_TRUSTED:
		return MK_TLS_CERT_UNTRUSTED;
	case BR_ERR_X509_BAD_SERVER_NAME:
		return MK_TLS_CERT_WRONG_NAME;
	case BR_ERR_X509_EXPIRED:
		return MK_TLS_CERT_EXPIRED;
	case BR_ERR_BAD_VERSION:
	case BR_ERR_RECV_FATAL_ALERT + 70:	/* protocol_version */
		return MK_TLS_TOO_OLD;
	default:
		if (tc->err >= BR_ERR_X509_OK &&
		    tc->err <= BR_ERR_X509_NOT_TRUSTED)
			return MK_TLS_CERT_BAD;
		return MK_TLS_FAILED;
	}
}

int
NET_TLSError(PRFileDesc *sock)
{
	if (sock->identity != tls_identity || !sock->secret)
		return 0;
	return CONN(sock)->err;
}
