/*
 * Certificates the user trusts, on top of the built-in roots: the files
 * in the Mac's "Trusted Certificates" folder (nethost -a on the host).
 *
 * A CA certificate trusts every certificate it has signed. Any other
 * certificate (a home server's own, say) is trusted for itself only, as
 * BearSSL's "direct trust": the server must send that exact certificate,
 * and its name and dates are still checked.
 */
#include <string.h>

#include "prmem.h"
#include "tlsio.h"

/* Enough for anyone's own servers; each costs about 300 bytes to 1 KB. */
#define MAX_TRUSTED 64

static br_x509_trust_anchor trusted[MAX_TRUSTED];
static size_t trusted_count;

typedef struct {
	unsigned char *p;
	size_t len, cap;
	XP_Bool failed;
} Buf;

static void
buf_append(void *ctx, const void *data, size_t len)
{
	Buf *b = (Buf *)ctx;
	unsigned char *np;
	size_t cap;

	if (b->failed)
		return;
	if (b->len + len > b->cap) {
		cap = b->cap ? b->cap : 512;
		while (cap < b->len + len)
			cap *= 2;
		np = (unsigned char *)PR_Realloc(b->p, (PRUint32)cap);
		if (!np) {
			b->failed = TRUE;
			return;
		}
		b->p = np;
		b->cap = cap;
	}
	memcpy(b->p + b->len, data, len);
	b->len += len;
}

static unsigned char *
copy_of(const unsigned char *p, size_t len)
{
	unsigned char *c = (unsigned char *)PR_Malloc((PRUint32)(len ? len : 1));

	if (c)
		memcpy(c, p, len);
	return c;
}

/* Adds one DER certificate; FALSE if it can't be read or there's no room. */
static XP_Bool
add_der(const unsigned char *der, size_t len)
{
	/* Static: the decoder is large for a 68k stack. */
	static br_x509_decoder_context dc;
	br_x509_trust_anchor ta;
	const br_x509_pkey *pk;
	Buf dn;

	if (trusted_count >= MAX_TRUSTED)
		return FALSE;
	memset(&dn, 0, sizeof dn);
	br_x509_decoder_init(&dc, buf_append, &dn);
	br_x509_decoder_push(&dc, der, len);
	pk = br_x509_decoder_get_pkey(&dc);
	if (!pk || dn.failed || !dn.p) {
		PR_FREEIF(dn.p);
		return FALSE;
	}
	memset(&ta, 0, sizeof ta);
	ta.dn.data = dn.p;
	ta.dn.len = dn.len;
	ta.flags = br_x509_decoder_isCA(&dc) ? BR_X509_TA_CA : 0;
	ta.pkey.key_type = pk->key_type;
	if (pk->key_type == BR_KEYTYPE_RSA) {
		ta.pkey.key.rsa.n = copy_of(pk->key.rsa.n, pk->key.rsa.nlen);
		ta.pkey.key.rsa.nlen = pk->key.rsa.nlen;
		ta.pkey.key.rsa.e = copy_of(pk->key.rsa.e, pk->key.rsa.elen);
		ta.pkey.key.rsa.elen = pk->key.rsa.elen;
		if (!ta.pkey.key.rsa.n || !ta.pkey.key.rsa.e) {
			PR_FREEIF(ta.pkey.key.rsa.n);
			PR_FREEIF(ta.pkey.key.rsa.e);
			PR_Free(dn.p);
			return FALSE;
		}
	} else {
		ta.pkey.key.ec.curve = pk->key.ec.curve;
		ta.pkey.key.ec.q = copy_of(pk->key.ec.q, pk->key.ec.qlen);
		ta.pkey.key.ec.qlen = pk->key.ec.qlen;
		if (!ta.pkey.key.ec.q) {
			PR_Free(dn.p);
			return FALSE;
		}
	}
	trusted[trusted_count++] = ta;
	return TRUE;
}

static XP_Bool
is_cert_name(const char *name)
{
	return strcmp(name, "CERTIFICATE") == 0 ||
	       strcmp(name, "X509 CERTIFICATE") == 0;
}

int
NET_TLSAddTrusted(const unsigned char *data, size_t len)
{
	/* Static, as the decoder keeps a pointer to obj. */
	static br_pem_decoder_context pc;
	static Buf obj;
	unsigned char chunk[256];
	size_t i = 0, n, k, off;
	int added = 0;
	XP_Bool in_cert = FALSE, done = FALSE;

	if (len > 0 && data[0] == 0x30) {
		added = add_der(data, len) ? 1 : 0;
	} else {
		memset(&obj, 0, sizeof obj);
		br_pem_decoder_init(&pc);
		/* The file goes in chunks with a lone CR (a Mac text file's line
		 * end) made LF, the only line end BearSSL knows, and a final LF
		 * so the last line ends. */
		while (!done) {
			for (n = 0; n < sizeof chunk && i < len; i++) {
				chunk[n] = data[i];
				if (chunk[n] == '\r' && (i + 1 == len || data[i + 1] != '\n'))
					chunk[n] = '\n';
				n++;
			}
			if (n == 0) {
				chunk[n++] = '\n';
				done = TRUE;
			}
			for (off = 0; off < n; off += k) {
				k = br_pem_decoder_push(&pc, chunk + off, n - off);
				switch (br_pem_decoder_event(&pc)) {
				case BR_PEM_BEGIN_OBJ:
					in_cert = is_cert_name(br_pem_decoder_name(&pc));
					obj.len = 0;
					obj.failed = FALSE;
					br_pem_decoder_setdest(&pc, in_cert ? buf_append : 0, &obj);
					break;
				case BR_PEM_END_OBJ:
					if (in_cert && !obj.failed && add_der(obj.p, obj.len))
						added++;
					in_cert = FALSE;
					break;
				case BR_PEM_ERROR:
					done = TRUE;
					off = n;
					k = 0;
					break;
				default:
					break;
				}
			}
		}
		PR_FREEIF(obj.p);
		memset(&obj, 0, sizeof obj);
	}
	if (added)
		NET_TLSSetExtraAnchors(trusted, trusted_count);
	return added;
}
