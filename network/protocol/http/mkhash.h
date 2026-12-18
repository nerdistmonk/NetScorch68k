/* MD5 (RFC 1321) and SHA-256 (FIPS 180-4) of a whole buffer, for HTTP
 * Digest authentication. The security library's hashes are stubs in
 * this build.
 */
#ifndef MKHASH_H
#define MKHASH_H

#include "prtypes.h"

#define NET_MD5_LEN    16
#define NET_SHA256_LEN 32

extern void NET_MD5(const unsigned char *data, PRUint32 len,
		    unsigned char out[NET_MD5_LEN]);
extern void NET_SHA256(const unsigned char *data, PRUint32 len,
		       unsigned char out[NET_SHA256_LEN]);

#endif /* MKHASH_H */
