/*
 * saslcrypto.h: small self-contained crypto/encoding helpers used by the
 * SASL client (source/sasl.c).
 *
 * Provides SHA-1 (via source/sha-1.c), SHA-256 and SHA-512, HMAC and a
 * single-block PBKDF2 (RFC 2898 / RFC 8018) on top of them, strict base64
 * (RFC 4648) and a non-optimizable memory wipe.  Everything here is
 * independent of the rest of the client (no allocation, no I/O) so it can
 * be unit-tested on its own (see tools/sasl-crypto-test.c).
 *
 * Distributed under the same BSD-style terms as the rest of ScrollZ.
 */

#ifndef __saslcrypto_h_
#define __saslcrypto_h_

#include <stddef.h>

/**************************** PATCHED by Flier ******************************/

/* Hash algorithms. */
#define SASLC_SHA1	0
#define SASLC_SHA256	1
#define SASLC_SHA512	2

#define SASLC_MAX_DIGEST	64	/* largest digest (SHA-512) */

/* Number of base64 characters (without the terminating NUL) for n bytes. */
#define SASLC_B64_LEN(n)	((((n) + 2) / 3) * 4)

/* Digest length in bytes of an algorithm, 0 for an unknown algorithm. */
size_t	saslc_digest_len _((int));

/* One-shot hash; out must hold saslc_digest_len(alg) bytes. */
void	saslc_hash _((int, const unsigned char *, size_t, unsigned char *));

/* One-shot HMAC; out must hold saslc_digest_len(alg) bytes. */
void	saslc_hmac _((int, const unsigned char *, size_t,
		      const unsigned char *, size_t, unsigned char *));

/*
 * PBKDF2-HMAC with a single output block (dkLen == digest length, which is
 * all SCRAM needs).  iterations must be >= 1.
 */
void	saslc_pbkdf2 _((int, const unsigned char *, size_t,
			const unsigned char *, size_t,
			unsigned long, unsigned char *));

/*
 * Base64 encode into out, which must hold SASLC_B64_LEN(len) + 1 bytes;
 * the result is NUL terminated.
 */
void	saslc_b64_encode _((const unsigned char *, size_t, char *));

/*
 * Strict base64 decode of exactly inlen characters: the length must be a
 * multiple of 4, only the standard alphabet is accepted, '=' padding is
 * only allowed (and required) at the very end, and unused trailing bits
 * must be zero.  out needs inlen / 4 * 3 bytes.  Returns 0 and sets
 * *outlen on success, -1 on any violation.
 */
int	saslc_b64_decode _((const char *, size_t, unsigned char *, size_t *));

/* Overwrite memory in a way the compiler may not optimize away. */
void	saslc_wipe _((void *, size_t));

/* Constant-time comparison; returns 1 if the n bytes are equal. */
int	saslc_equal _((const unsigned char *, const unsigned char *, size_t));

/****************************************************************************/

#endif /* __saslcrypto_h_ */
