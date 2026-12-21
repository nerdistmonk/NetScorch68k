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
#include "plstr.h"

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

/* The certificate check: BearSSL's, which a certificate the user has
 * chosen to trust (NET_TLSContinue) may override. The server's own
 * certificate is decoded and hashed alongside, for the key BearSSL's
 * check won't give once it has failed, and to name the certificate. */
typedef struct TLSCheck {
	const br_x509_class *vtable;
	br_x509_minimal_context xc;
	br_x509_decoder_context dec;
	br_sha256_context sha;
	unsigned depth;		/* certificates begun so far */
	unsigned char hash[32];	/* the server's certificate's SHA-256 */
	XP_Bool leaf_ok;	/* it was decoded, and hash is set */
	XP_Bool overridden;	/* trusted by the user, not by the check */
	int failed;		/* the check's error, 0 if it passed */
	char name[256];		/* the host's name */
} TLSCheck;

/* One connection's TLS: the layer's secret. */
typedef struct TLSConn {
	br_ssl_client_context cc;
	TLSCheck chk;
	XP_Bool eof;		/* the socket has reached its end */
	PRErrorCode ioerr;	/* the socket's error, 0 if none */
	int err;		/* the BearSSL error that ended TLS, 0 if none */
	int phase;		/* WAITING, SHAKING or DONE */
	XP_Bool full;		/* the handshake isn't a resumption */
	char key[262];		/* the server's "name:port", for the cache */
	struct TLSConn *next;	/* in the live list */
	unsigned char buf[BR_SSL_BUFSIZE_BIDI];
} TLSConn;

#define CONN(fd) ((TLSConn *)(void *)(fd)->secret)

/* A connection's handshake waits (WAITING) while another to the same
 * server is in a full handshake, then resumes that one's session: a page's
 * images on a new server would otherwise each start a full handshake at
 * once, and on the IIci each takes about 20 s of the processor. */
#define WAITING 0
#define SHAKING 1
#define DONE 2

static TLSConn *live;		/* every connection with TLS on */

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
	TLSConn **pp;

	for (pp = &live; *pp; pp = &(*pp)->next)
		if (*pp == tc) {
			*pp = tc->next;
			break;
		}
	wipe(tc, sizeof *tc);
	PR_Free(tc);
}

/* Sessions to resume (RFC 5246's session IDs), by the server's name and
 * port, until NetScorch quits: a resumed handshake skips the public-key
 * work, about 20 s on the IIci. The server decides how long one lasts;
 * one it no longer has gets a full handshake. A session is kept only
 * after its handshake is done, and dropped when one with its server
 * fails. */
#define SESSIONS 8
static struct {
	char key[262];		/* "" if the slot is free */
	br_ssl_session_parameters params;
	XP_Bool overridden;	/* its certificate was trusted by the user */
} sessions[SESSIONS];

static int
find_session(const char *key)
{
	int i;

	for (i = 0; i < SESSIONS; i++)
		if (sessions[i].key[0] && !strcmp(sessions[i].key, key))
			return i;
	return -1;
}

static void
forget_session(const char *key)
{
	int i = find_session(key);

	if (i >= 0)
		wipe(&sessions[i], sizeof sessions[i]);
}

/* Newest first: the oldest goes when the cache is full. */
static void
save_session(TLSConn *tc)
{
	int i = find_session(tc->key);

	if (i < 0)
		i = SESSIONS - 1;
	wipe(&sessions[i], sizeof sessions[i]);
	memmove(&sessions[1], &sessions[0], (size_t)i * sizeof sessions[0]);
	strcpy(sessions[0].key, tc->key);
	br_ssl_engine_get_session_parameters(&tc->cc.eng, &sessions[0].params);
	sessions[0].overridden = tc->chk.overridden;
	tc->phase = DONE;
}

/* Whether tc must wait for another connection's full handshake with its
 * server. */
static XP_Bool
must_wait(TLSConn *tc)
{
	TLSConn *o;

	for (o = live; o; o = o->next)
		if (o != tc && o->phase == SHAKING && o->full &&
		    !strcmp(o->key, tc->key))
			return TRUE;
	return FALSE;
}

/* Starts tc's handshake, resuming its server's session if there is one. */
static XP_Bool
begin(TLSConn *tc)
{
	int i = find_session(tc->key);

	/* A resumed session's certificate isn't checked again, so it keeps
	 * the first one's verdict; a full handshake's check starts afresh. */
	if (i >= 0) {
		br_ssl_engine_set_session_parameters(&tc->cc.eng,
						     &sessions[i].params);
		tc->chk.overridden = sessions[i].overridden;
	}
	if (!br_ssl_client_reset(&tc->cc, tc->chk.name, i >= 0))
		return FALSE;
	tc->full = i < 0;
	tc->phase = SHAKING;
	return TRUE;
}

/* Certificates the user has chosen to trust, each for one host's name,
 * until NetScorch quits. */
typedef struct TLSTrusted {
	struct TLSTrusted *next;
	unsigned char hash[32];
	char name[1];		/* allocated to fit */
} TLSTrusted;

static TLSTrusted *trusted;

/* Error pages' offers to trust a certificate, each with a one-time
 * token its "load anyway" link carries, so no other page can make it. */
#define OFFERS 4
static struct {
	char token[33];		/* hex; "" if the slot is free */
	unsigned char hash[32];
	char *name;
	char *url;
} offers[OFFERS];
static unsigned next_offer;

static XP_Bool
is_trusted(const char *name, const unsigned char *hash)
{
	TLSTrusted *t;

	for (t = trusted; t; t = t->next)
		if (!memcmp(t->hash, hash, sizeof t->hash) &&
		    !PL_strcasecmp(t->name, name))
			return TRUE;
	return FALSE;
}

/* The errors a user may override: any of the chain's, but a key too
 * weak to protect anything. */
static XP_Bool
overridable(int err)
{
	return err > BR_ERR_X509_OK && err <= BR_ERR_X509_NOT_TRUSTED &&
	       err != BR_ERR_X509_WEAK_PUBLIC_KEY;
}

#define CHECK(ctx) ((TLSCheck *)(void *)(ctx))

static void
chk_start_chain(const br_x509_class **ctx, const char *server_name)
{
	TLSCheck *c = CHECK(ctx);

	c->depth = 0;
	c->leaf_ok = FALSE;
	c->overridden = FALSE;
	c->failed = 0;
	c->xc.vtable->start_chain(&c->xc.vtable, server_name);
}

static void
chk_start_cert(const br_x509_class **ctx, uint32_t length)
{
	TLSCheck *c = CHECK(ctx);

	if (c->depth == 0) {
		br_x509_decoder_init(&c->dec, NULL, NULL);
		br_sha256_init(&c->sha);
	}
	c->xc.vtable->start_cert(&c->xc.vtable, length);
}

static void
chk_append(const br_x509_class **ctx, const unsigned char *buf, size_t len)
{
	TLSCheck *c = CHECK(ctx);

	if (c->depth == 0) {
		br_x509_decoder_push(&c->dec, buf, len);
		br_sha256_update(&c->sha, buf, len);
	}
	c->xc.vtable->append(&c->xc.vtable, buf, len);
}

static void
chk_end_cert(const br_x509_class **ctx)
{
	TLSCheck *c = CHECK(ctx);

	if (c->depth == 0) {
		br_sha256_out(&c->sha, c->hash);
		c->leaf_ok = br_x509_decoder_last_error(&c->dec) == 0;
	}
	c->depth++;
	c->xc.vtable->end_cert(&c->xc.vtable);
}

static unsigned
chk_end_chain(const br_x509_class **ctx)
{
	TLSCheck *c = CHECK(ctx);
	unsigned err = c->xc.vtable->end_chain(&c->xc.vtable);

	c->failed = (int)err;
	if (err && c->leaf_ok && overridable((int)err) &&
	    is_trusted(c->name, c->hash)) {
		c->overridden = TRUE;
		return 0;
	}
	return err;
}

static const br_x509_pkey *
chk_get_pkey(const br_x509_class *const *ctx, unsigned *usages)
{
	const TLSCheck *c = (const TLSCheck *)(const void *)ctx;

	if (c->overridden) {
		if (usages)
			*usages = BR_KEYTYPE_KEYX | BR_KEYTYPE_SIGN;
		return &c->dec.pkey;
	}
	return c->xc.vtable->get_pkey(&c->xc.vtable, usages);
}

static const br_x509_class chk_class = {
	sizeof(TLSCheck),
	chk_start_chain,
	chk_start_cert,
	chk_append,
	chk_end_cert,
	chk_end_chain,
	chk_get_pkey
};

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
 * an end a read will report, or a handshake that's done but not yet
 * reported. The last comes after a resumed handshake, which ends with the
 * client's records: once they're out, the server waits for the request,
 * so the socket won't turn readable. Sends any records left over, too. */
static PRInt16 PR_CALLBACK
tls_poll(PRFileDesc *fd, PRInt16 in_flags, PRInt16 *out_flags)
{
	TLSConn *tc = CONN(fd);

	*out_flags = 0;
	if (tc->phase == WAITING) {
		/* Readable, so the handshake is moved on, once it may start. */
		if (!must_wait(tc) && (in_flags & PR_POLL_READ))
			*out_flags = PR_POLL_READ;
		return in_flags;
	}
	if (send_out(tc, fd->lower) && !tc->eof &&
	    !(br_ssl_engine_current_state(&tc->cc.eng) &
	      (BR_SSL_RECVAPP | BR_SSL_CLOSED |
	       (tc->phase == DONE ? 0 : BR_SSL_SENDAPP))))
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

/* The cache's key for host: its name (as host_name, lowercased) and
 * port (443 if none). */
static XP_Bool
host_key(const char *host, const char *name, char *out, size_t size)
{
	const char *at = strrchr(host, '@'), *port, *p;
	size_t len = strlen(name);
	char *q;

	if (at)
		host = at + 1;
	p = *host == '[' ? strchr(host, ']') : host;
	port = p ? strchr(p, ':') : NULL;
	port = port && port[1] ? port + 1 : "443";
	if (len + 1 + strlen(port) >= size)
		return FALSE;
	memcpy(out, name, len);
	out[len] = ':';
	strcpy(out + len + 1, port);
	for (q = out; *q; q++)
		if (*q >= 'A' && *q <= 'Z')
			*q = (char)(*q - 'A' + 'a');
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
	br_ssl_client_init_full(&tc->cc, &tc->chk.xc, anchors, anchor_count);
	tc->chk.vtable = &chk_class;
	strcpy(tc->chk.name, name);
	if (!host_key(host, name, tc->key, sizeof tc->key)) {
		free_conn(tc);
		return MK_TLS_FAILED;
	}
	br_ssl_engine_set_x509(eng, &tc->chk.vtable);
	br_ssl_engine_set_versions(eng, BR_TLS12, BR_TLS12);
	br_ssl_engine_set_suites(eng, suites, sizeof suites / sizeof suites[0]);
	br_ssl_engine_set_buffer(eng, tc->buf, sizeof tc->buf, 1);
	/* BearSSL counts days from 1 January of year 0. */
	now = FE_UTCTime();
	br_x509_minimal_set_time(&tc->chk.xc,
				 (uint32_t)(now / 86400) + 719528,
				 (uint32_t)(now % 86400));
	if (!NET_RandBytes(seed, sizeof seed)) {
		free_conn(tc);
		return MK_TLS_NO_RANDOM;
	}
	br_ssl_engine_inject_entropy(eng, seed, sizeof seed);
	wipe(seed, sizeof seed);
	tc->phase = WAITING;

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
	tc->next = live;
	live = tc;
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
	if (tc->phase == WAITING) {
		if (must_wait(tc))
			return 0;
		if (!begin(tc))
			return MK_TLS_FAILED;
	}
	r = pump(tc, sock->lower, BR_SSL_SENDAPP | BR_SSL_RECVAPP);
	if (r > 0 && tc->phase != DONE)
		save_session(tc);
	if (r >= 0)
		return r;
	forget_session(tc->key);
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

XP_Bool
NET_TLSSecure(PRFileDesc *sock)
{
	TLSConn *tc;

	if (!sock || sock->identity != tls_identity || !sock->secret)
		return FALSE;
	tc = CONN(sock);
	return tc->phase == DONE && !tc->chk.overridden;
}

XP_Bool
NET_TLSCertHash(PRFileDesc *sock, unsigned char hash[32])
{
	TLSCheck *c;

	if (sock->identity != tls_identity || !sock->secret)
		return FALSE;
	c = &CONN(sock)->chk;
	if (!c->leaf_ok)
		return FALSE;
	memcpy(hash, c->hash, sizeof c->hash);
	return TRUE;
}

char *
NET_TLSOffer(PRFileDesc *sock, const char *url)
{
	static const char hex[] = "0123456789abcdef";
	unsigned char rnd[16];
	TLSCheck *c;
	unsigned i, slot;

	if (sock->identity != tls_identity || !sock->secret)
		return NULL;
	c = &CONN(sock)->chk;
	if (!c->leaf_ok || !overridable(c->failed) || !NET_RandBytes(rnd,
								     sizeof rnd))
		return NULL;
	slot = next_offer;
	next_offer = (next_offer + 1) % OFFERS;
	PR_FREEIF(offers[slot].name);
	PR_FREEIF(offers[slot].url);
	offers[slot].token[0] = '\0';
	offers[slot].name = PL_strdup(c->name);
	offers[slot].url = PL_strdup(url);
	if (!offers[slot].name || !offers[slot].url) {
		PR_FREEIF(offers[slot].name);
		PR_FREEIF(offers[slot].url);
		return NULL;
	}
	memcpy(offers[slot].hash, c->hash, sizeof c->hash);
	for (i = 0; i < sizeof rnd; i++) {
		offers[slot].token[2 * i] = hex[rnd[i] >> 4];
		offers[slot].token[2 * i + 1] = hex[rnd[i] & 15];
	}
	offers[slot].token[2 * sizeof rnd] = '\0';
	wipe(rnd, sizeof rnd);
	return PL_strdup(offers[slot].token);
}

char *
NET_TLSContinue(const char *token)
{
	unsigned i;
	char *url;
	TLSTrusted *t;
	size_t len;

	if (!token || strlen(token) != 32)
		return NULL;
	for (i = 0; i < OFFERS; i++)
		if (offers[i].token[0] && !strcmp(offers[i].token, token))
			break;
	if (i == OFFERS)
		return NULL;
	if (!is_trusted(offers[i].name, offers[i].hash)) {
		len = strlen(offers[i].name);
		t = (TLSTrusted *)PR_Malloc((PRUint32)(sizeof *t + len));
		if (!t)
			return NULL;
		memcpy(t->hash, offers[i].hash, sizeof t->hash);
		memcpy(t->name, offers[i].name, len + 1);
		t->next = trusted;
		trusted = t;
	}
	url = offers[i].url;
	PR_Free(offers[i].name);
	offers[i].name = NULL;
	offers[i].url = NULL;
	offers[i].token[0] = '\0';
	return url;
}
