/*
 * Checks a generated tlsroots.c against the bundle it came from: every
 * certificate in the bundle must validate, as a chain of one, against
 * NET_TLSRoots with BearSSL's own X.509 checker, so each root is present,
 * has a key BearSSL can use and hasn't expired. Built and run by
 * mkroots.sh; not part of the browser.
 *
 * usage: rootcheck BUNDLE.pem
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "tlsroots.h"

static unsigned char *der;
static size_t der_len, der_cap;

static void
der_append(void *ctx, const void *data, size_t len)
{
	(void)ctx;
	if (der_len + len > der_cap) {
		der_cap = (der_len + len) * 2;
		der = realloc(der, der_cap);
		if (der == NULL) {
			perror("rootcheck");
			exit(2);
		}
	}
	memcpy(der + der_len, data, len);
	der_len += len;
}

static int
check_cert(void)
{
	br_x509_minimal_context xc;
	const br_x509_class **vt = &xc.vtable;

	br_x509_minimal_init_full(&xc, NET_TLSRoots, NET_TLSRootCount);
	(*vt)->start_chain(vt, NULL);
	(*vt)->start_cert(vt, (uint32_t)der_len);
	(*vt)->append(vt, der, der_len);
	(*vt)->end_cert(vt);
	return (int)(*vt)->end_chain(vt);
}

int
main(int argc, char **argv)
{
	br_pem_decoder_context pc;
	FILE *f;
	unsigned char buf[4096];
	size_t n;
	int in_cert = 0, certs = 0, bad = 0;

	if (argc != 2) {
		fprintf(stderr, "usage: rootcheck BUNDLE.pem\n");
		return 2;
	}
	f = fopen(argv[1], "rb");
	if (f == NULL) {
		perror(argv[1]);
		return 2;
	}
	br_pem_decoder_init(&pc);
	while ((n = fread(buf, 1, sizeof buf, f)) > 0) {
		unsigned char *p = buf;

		while (n > 0) {
			size_t k = br_pem_decoder_push(&pc, p, n);

			p += k;
			n -= k;
			switch (br_pem_decoder_event(&pc)) {
			case BR_PEM_BEGIN_OBJ:
				in_cert = strcmp(br_pem_decoder_name(&pc),
				    "CERTIFICATE") == 0;
				der_len = 0;
				br_pem_decoder_setdest(&pc,
				    in_cert ? der_append : NULL, NULL);
				break;
			case BR_PEM_END_OBJ:
				if (in_cert) {
					int err = check_cert();

					certs++;
					if (err != BR_ERR_OK) {
						fprintf(stderr, "rootcheck: "
						    "certificate %d: BearSSL "
						    "error %d\n", certs, err);
						bad++;
					}
				}
				in_cert = 0;
				break;
			case BR_PEM_ERROR:
				fprintf(stderr, "rootcheck: bad PEM in %s\n",
				    argv[1]);
				return 2;
			default:
				break;
			}
		}
	}
	fclose(f);
	free(der);
	if (certs != (int)NET_TLSRootCount) {
		fprintf(stderr, "rootcheck: %d certificates in %s, %d roots\n",
		    certs, argv[1], (int)NET_TLSRootCount);
		return 1;
	}
	if (bad > 0) {
		return 1;
	}
	printf("rootcheck: all %d roots verify\n", certs);
	return 0;
}
