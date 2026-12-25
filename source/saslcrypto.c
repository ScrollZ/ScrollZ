/*
 * saslcrypto.c: small self-contained crypto/encoding helpers for the SASL
 * client (see saslcrypto.h): SHA-256, SHA-512, HMAC, PBKDF2, strict base64
 * and a secure wipe.  SHA-1 comes from sha-1.c.
 *
 * Distributed under the same BSD-style terms as the rest of ScrollZ.
 */

#include <string.h>
#include <stdint.h>
#include "irc.h"
#include "sha-1.h"
#include "saslcrypto.h"

/**************************** PATCHED by Flier ******************************/

/* ------------------------------------------------------------------ */
/* Wipe / compare                                                     */
/* ------------------------------------------------------------------ */

void
saslc_wipe(void *p, size_t n)
{
	volatile unsigned char	*v = (volatile unsigned char *) p;

	while (n--)
		*v++ = 0;
}

int
saslc_equal(const unsigned char *a, const unsigned char *b, size_t n)
{
	unsigned char	diff = 0;
	size_t		i;

	for (i = 0; i < n; i++)
		diff |= a[i] ^ b[i];
	return diff == 0;
}

/* ------------------------------------------------------------------ */
/* SHA-256 (FIPS 180-4)                                               */
/* ------------------------------------------------------------------ */

typedef struct
{
	uint32_t	state[8];
	uint64_t	count;		/* bytes processed */
	unsigned char	buf[64];
	size_t		buflen;
} Sha256Ctx;

static const uint32_t k256[64] =
{
	0x428a2f98UL, 0x71374491UL, 0xb5c0fbcfUL, 0xe9b5dba5UL,
	0x3956c25bUL, 0x59f111f1UL, 0x923f82a4UL, 0xab1c5ed5UL,
	0xd807aa98UL, 0x12835b01UL, 0x243185beUL, 0x550c7dc3UL,
	0x72be5d74UL, 0x80deb1feUL, 0x9bdc06a7UL, 0xc19bf174UL,
	0xe49b69c1UL, 0xefbe4786UL, 0x0fc19dc6UL, 0x240ca1ccUL,
	0x2de92c6fUL, 0x4a7484aaUL, 0x5cb0a9dcUL, 0x76f988daUL,
	0x983e5152UL, 0xa831c66dUL, 0xb00327c8UL, 0xbf597fc7UL,
	0xc6e00bf3UL, 0xd5a79147UL, 0x06ca6351UL, 0x14292967UL,
	0x27b70a85UL, 0x2e1b2138UL, 0x4d2c6dfcUL, 0x53380d13UL,
	0x650a7354UL, 0x766a0abbUL, 0x81c2c92eUL, 0x92722c85UL,
	0xa2bfe8a1UL, 0xa81a664bUL, 0xc24b8b70UL, 0xc76c51a3UL,
	0xd192e819UL, 0xd6990624UL, 0xf40e3585UL, 0x106aa070UL,
	0x19a4c116UL, 0x1e376c08UL, 0x2748774cUL, 0x34b0bcb5UL,
	0x391c0cb3UL, 0x4ed8aa4aUL, 0x5b9cca4fUL, 0x682e6ff3UL,
	0x748f82eeUL, 0x78a5636fUL, 0x84c87814UL, 0x8cc70208UL,
	0x90befffaUL, 0xa4506cebUL, 0xbef9a3f7UL, 0xc67178f2UL
};

#define ROR32(x, n)	(((x) >> (n)) | ((x) << (32 - (n))))

static void
sha256_block(Sha256Ctx *c, const unsigned char *p)
{
	uint32_t	w[64],
			a, b, cc, d, e, f, g, h,
			t1, t2;
	int		i;

	for (i = 0; i < 16; i++)
		w[i] = ((uint32_t) p[4 * i] << 24) |
		       ((uint32_t) p[4 * i + 1] << 16) |
		       ((uint32_t) p[4 * i + 2] << 8) |
		       (uint32_t) p[4 * i + 3];
	for (i = 16; i < 64; i++)
	{
		uint32_t	s0 = ROR32(w[i - 15], 7) ^ ROR32(w[i - 15], 18) ^
				     (w[i - 15] >> 3),
				s1 = ROR32(w[i - 2], 17) ^ ROR32(w[i - 2], 19) ^
				     (w[i - 2] >> 10);

		w[i] = (w[i - 16] + s0 + w[i - 7] + s1) & 0xffffffffUL;
	}
	a = c->state[0]; b = c->state[1]; cc = c->state[2]; d = c->state[3];
	e = c->state[4]; f = c->state[5]; g = c->state[6]; h = c->state[7];
	for (i = 0; i < 64; i++)
	{
		t1 = h + (ROR32(e, 6) ^ ROR32(e, 11) ^ ROR32(e, 25)) +
		     ((e & f) ^ (~e & g)) + k256[i] + w[i];
		t2 = (ROR32(a, 2) ^ ROR32(a, 13) ^ ROR32(a, 22)) +
		     ((a & b) ^ (a & cc) ^ (b & cc));
		h = g; g = f; f = e;
		e = (d + t1) & 0xffffffffUL;
		d = cc; cc = b; b = a;
		a = (t1 + t2) & 0xffffffffUL;
	}
	c->state[0] += a; c->state[1] += b; c->state[2] += cc;
	c->state[3] += d; c->state[4] += e; c->state[5] += f;
	c->state[6] += g; c->state[7] += h;
	for (i = 0; i < 8; i++)
		c->state[i] &= 0xffffffffUL;
	saslc_wipe(w, sizeof(w));
}

static void
sha256_init(Sha256Ctx *c)
{
	static const uint32_t	iv[8] =
	{
		0x6a09e667UL, 0xbb67ae85UL, 0x3c6ef372UL, 0xa54ff53aUL,
		0x510e527fUL, 0x9b05688cUL, 0x1f83d9abUL, 0x5be0cd19UL
	};

	memcpy(c->state, iv, sizeof(iv));
	c->count = 0;
	c->buflen = 0;
}

static void
sha256_update(Sha256Ctx *c, const unsigned char *data, size_t len)
{
	c->count += len;
	while (len)
	{
		size_t	n = 64 - c->buflen;

		if (n > len)
			n = len;
		memcpy(c->buf + c->buflen, data, n);
		c->buflen += n;
		data += n;
		len -= n;
		if (c->buflen == 64)
		{
			sha256_block(c, c->buf);
			c->buflen = 0;
		}
	}
}

static void
sha256_final(Sha256Ctx *c, unsigned char *out)
{
	uint64_t	bits = c->count * 8;
	unsigned char	pad[72];
	size_t		padlen;
	int		i;

	padlen = (c->buflen < 56) ? 56 - c->buflen : 120 - c->buflen;
	memset(pad, 0, sizeof(pad));
	pad[0] = 0x80;
	for (i = 0; i < 8; i++)
		pad[padlen + i] = (unsigned char) (bits >> (56 - 8 * i));
	sha256_update(c, pad, padlen + 8);
	for (i = 0; i < 32; i++)
		out[i] = (unsigned char) (c->state[i >> 2] >>
					  (24 - 8 * (i & 3)));
}

/* ------------------------------------------------------------------ */
/* SHA-512 (FIPS 180-4)                                               */
/* ------------------------------------------------------------------ */

typedef struct
{
	uint64_t	state[8];
	uint64_t	count;		/* bytes processed (< 2^61 is plenty) */
	unsigned char	buf[128];
	size_t		buflen;
} Sha512Ctx;

static const uint64_t k512[80] =
{
	0x428a2f98d728ae22ULL, 0x7137449123ef65cdULL,
	0xb5c0fbcfec4d3b2fULL, 0xe9b5dba58189dbbcULL,
	0x3956c25bf348b538ULL, 0x59f111f1b605d019ULL,
	0x923f82a4af194f9bULL, 0xab1c5ed5da6d8118ULL,
	0xd807aa98a3030242ULL, 0x12835b0145706fbeULL,
	0x243185be4ee4b28cULL, 0x550c7dc3d5ffb4e2ULL,
	0x72be5d74f27b896fULL, 0x80deb1fe3b1696b1ULL,
	0x9bdc06a725c71235ULL, 0xc19bf174cf692694ULL,
	0xe49b69c19ef14ad2ULL, 0xefbe4786384f25e3ULL,
	0x0fc19dc68b8cd5b5ULL, 0x240ca1cc77ac9c65ULL,
	0x2de92c6f592b0275ULL, 0x4a7484aa6ea6e483ULL,
	0x5cb0a9dcbd41fbd4ULL, 0x76f988da831153b5ULL,
	0x983e5152ee66dfabULL, 0xa831c66d2db43210ULL,
	0xb00327c898fb213fULL, 0xbf597fc7beef0ee4ULL,
	0xc6e00bf33da88fc2ULL, 0xd5a79147930aa725ULL,
	0x06ca6351e003826fULL, 0x142929670a0e6e70ULL,
	0x27b70a8546d22ffcULL, 0x2e1b21385c26c926ULL,
	0x4d2c6dfc5ac42aedULL, 0x53380d139d95b3dfULL,
	0x650a73548baf63deULL, 0x766a0abb3c77b2a8ULL,
	0x81c2c92e47edaee6ULL, 0x92722c851482353bULL,
	0xa2bfe8a14cf10364ULL, 0xa81a664bbc423001ULL,
	0xc24b8b70d0f89791ULL, 0xc76c51a30654be30ULL,
	0xd192e819d6ef5218ULL, 0xd69906245565a910ULL,
	0xf40e35855771202aULL, 0x106aa07032bbd1b8ULL,
	0x19a4c116b8d2d0c8ULL, 0x1e376c085141ab53ULL,
	0x2748774cdf8eeb99ULL, 0x34b0bcb5e19b48a8ULL,
	0x391c0cb3c5c95a63ULL, 0x4ed8aa4ae3418acbULL,
	0x5b9cca4f7763e373ULL, 0x682e6ff3d6b2b8a3ULL,
	0x748f82ee5defb2fcULL, 0x78a5636f43172f60ULL,
	0x84c87814a1f0ab72ULL, 0x8cc702081a6439ecULL,
	0x90befffa23631e28ULL, 0xa4506cebde82bde9ULL,
	0xbef9a3f7b2c67915ULL, 0xc67178f2e372532bULL,
	0xca273eceea26619cULL, 0xd186b8c721c0c207ULL,
	0xeada7dd6cde0eb1eULL, 0xf57d4f7fee6ed178ULL,
	0x06f067aa72176fbaULL, 0x0a637dc5a2c898a6ULL,
	0x113f9804bef90daeULL, 0x1b710b35131c471bULL,
	0x28db77f523047d84ULL, 0x32caab7b40c72493ULL,
	0x3c9ebe0a15c9bebcULL, 0x431d67c49c100d4cULL,
	0x4cc5d4becb3e42b6ULL, 0x597f299cfc657e2aULL,
	0x5fcb6fab3ad6faecULL, 0x6c44198c4a475817ULL
};

#define ROR64(x, n)	(((x) >> (n)) | ((x) << (64 - (n))))

static void
sha512_block(Sha512Ctx *c, const unsigned char *p)
{
	uint64_t	w[80],
			a, b, cc, d, e, f, g, h,
			t1, t2;
	int		i,
			j;

	for (i = 0; i < 16; i++)
	{
		w[i] = 0;
		for (j = 0; j < 8; j++)
			w[i] = (w[i] << 8) | p[8 * i + j];
	}
	for (i = 16; i < 80; i++)
	{
		uint64_t	s0 = ROR64(w[i - 15], 1) ^ ROR64(w[i - 15], 8) ^
				     (w[i - 15] >> 7),
				s1 = ROR64(w[i - 2], 19) ^ ROR64(w[i - 2], 61) ^
				     (w[i - 2] >> 6);

		w[i] = w[i - 16] + s0 + w[i - 7] + s1;
	}
	a = c->state[0]; b = c->state[1]; cc = c->state[2]; d = c->state[3];
	e = c->state[4]; f = c->state[5]; g = c->state[6]; h = c->state[7];
	for (i = 0; i < 80; i++)
	{
		t1 = h + (ROR64(e, 14) ^ ROR64(e, 18) ^ ROR64(e, 41)) +
		     ((e & f) ^ (~e & g)) + k512[i] + w[i];
		t2 = (ROR64(a, 28) ^ ROR64(a, 34) ^ ROR64(a, 39)) +
		     ((a & b) ^ (a & cc) ^ (b & cc));
		h = g; g = f; f = e;
		e = d + t1;
		d = cc; cc = b; b = a;
		a = t1 + t2;
	}
	c->state[0] += a; c->state[1] += b; c->state[2] += cc;
	c->state[3] += d; c->state[4] += e; c->state[5] += f;
	c->state[6] += g; c->state[7] += h;
	saslc_wipe(w, sizeof(w));
}

static void
sha512_init(Sha512Ctx *c)
{
	static const uint64_t	iv[8] =
	{
		0x6a09e667f3bcc908ULL, 0xbb67ae8584caa73bULL,
		0x3c6ef372fe94f82bULL, 0xa54ff53a5f1d36f1ULL,
		0x510e527fade682d1ULL, 0x9b05688c2b3e6c1fULL,
		0x1f83d9abfb41bd6bULL, 0x5be0cd19137e2179ULL
	};

	memcpy(c->state, iv, sizeof(iv));
	c->count = 0;
	c->buflen = 0;
}

static void
sha512_update(Sha512Ctx *c, const unsigned char *data, size_t len)
{
	c->count += len;
	while (len)
	{
		size_t	n = 128 - c->buflen;

		if (n > len)
			n = len;
		memcpy(c->buf + c->buflen, data, n);
		c->buflen += n;
		data += n;
		len -= n;
		if (c->buflen == 128)
		{
			sha512_block(c, c->buf);
			c->buflen = 0;
		}
	}
}

static void
sha512_final(Sha512Ctx *c, unsigned char *out)
{
	uint64_t	bits = c->count * 8;
	unsigned char	pad[144];
	size_t		padlen;
	int		i;

	/* The length field is 128 bits; the upper 64 bits stay zero. */
	padlen = (c->buflen < 112) ? 112 - c->buflen : 240 - c->buflen;
	memset(pad, 0, sizeof(pad));
	pad[0] = 0x80;
	for (i = 0; i < 8; i++)
		pad[padlen + 8 + i] = (unsigned char) (bits >> (56 - 8 * i));
	sha512_update(c, pad, padlen + 16);
	for (i = 0; i < 64; i++)
		out[i] = (unsigned char) (c->state[i >> 3] >>
					  (56 - 8 * (i & 7)));
}

/* ------------------------------------------------------------------ */
/* Generic hash context                                               */
/* ------------------------------------------------------------------ */

typedef struct
{
	int	alg;
	union
	{
		SHA1_CTX	s1;
		Sha256Ctx	s256;
		Sha512Ctx	s512;
	} u;
} HashCtx;

size_t
saslc_digest_len(int alg)
{
	switch (alg)
	{
	case SASLC_SHA1:	return 20;
	case SASLC_SHA256:	return 32;
	case SASLC_SHA512:	return 64;
	default:		return 0;
	}
}

static size_t
hash_block_len(int alg)
{
	return (alg == SASLC_SHA512) ? 128 : 64;
}

static void
hash_init(HashCtx *c, int alg)
{
	c->alg = alg;
	switch (alg)
	{
	case SASLC_SHA1:	SHA1_Init(&c->u.s1); break;
	case SASLC_SHA256:	sha256_init(&c->u.s256); break;
	default:		sha512_init(&c->u.s512); break;
	}
}

static void
hash_update(HashCtx *c, const unsigned char *data, size_t len)
{
	switch (c->alg)
	{
	case SASLC_SHA1:	SHA1_Update(&c->u.s1, data, len); break;
	case SASLC_SHA256:	sha256_update(&c->u.s256, data, len); break;
	default:		sha512_update(&c->u.s512, data, len); break;
	}
}

static void
hash_final(HashCtx *c, unsigned char *out)
{
	switch (c->alg)
	{
	case SASLC_SHA1:	SHA1_Final(out, &c->u.s1); break;
	case SASLC_SHA256:	sha256_final(&c->u.s256, out); break;
	default:		sha512_final(&c->u.s512, out); break;
	}
}

void
saslc_hash(int alg, const unsigned char *data, size_t len, unsigned char *out)
{
	HashCtx	c;

	hash_init(&c, alg);
	hash_update(&c, data, len);
	hash_final(&c, out);
	saslc_wipe(&c, sizeof(c));
}

/* ------------------------------------------------------------------ */
/* HMAC (RFC 2104) and PBKDF2 (RFC 8018)                              */
/* ------------------------------------------------------------------ */

/* A key already absorbed into the inner and outer hash states. */
typedef struct
{
	int	alg;
	HashCtx	inner;
	HashCtx	outer;
} HmacKey;

static void
hmac_setkey(HmacKey *k, int alg, const unsigned char *key, size_t klen)
{
	unsigned char	block[128],
			pad[128];
	size_t		blen = hash_block_len(alg),
			i;

	memset(block, 0, sizeof(block));
	if (klen > blen)
		saslc_hash(alg, key, klen, block);
	else if (klen)
		memcpy(block, key, klen);

	k->alg = alg;
	for (i = 0; i < blen; i++)
		pad[i] = block[i] ^ 0x36;
	hash_init(&k->inner, alg);
	hash_update(&k->inner, pad, blen);
	for (i = 0; i < blen; i++)
		pad[i] = block[i] ^ 0x5c;
	hash_init(&k->outer, alg);
	hash_update(&k->outer, pad, blen);
	saslc_wipe(block, sizeof(block));
	saslc_wipe(pad, sizeof(pad));
}

/* HMAC of up to two message pieces (second may be empty). */
static void
hmac_compute(const HmacKey *k, const unsigned char *m1, size_t l1,
	     const unsigned char *m2, size_t l2, unsigned char *out)
{
	HashCtx		c;
	unsigned char	tmp[SASLC_MAX_DIGEST];
	size_t		dlen = saslc_digest_len(k->alg);

	c = k->inner;
	if (l1)
		hash_update(&c, m1, l1);
	if (l2)
		hash_update(&c, m2, l2);
	hash_final(&c, tmp);
	c = k->outer;
	hash_update(&c, tmp, dlen);
	hash_final(&c, out);
	saslc_wipe(&c, sizeof(c));
	saslc_wipe(tmp, sizeof(tmp));
}

void
saslc_hmac(int alg, const unsigned char *key, size_t klen,
	   const unsigned char *msg, size_t mlen, unsigned char *out)
{
	HmacKey	k;

	hmac_setkey(&k, alg, key, klen);
	hmac_compute(&k, msg, mlen, NULL, 0, out);
	saslc_wipe(&k, sizeof(k));
}

void
saslc_pbkdf2(int alg, const unsigned char *pw, size_t pwlen,
	     const unsigned char *salt, size_t saltlen,
	     unsigned long iterations, unsigned char *out)
{
	static const unsigned char	one[4] = { 0, 0, 0, 1 };
	HmacKey		k;
	unsigned char	u[SASLC_MAX_DIGEST],
			t[SASLC_MAX_DIGEST];
	size_t		dlen = saslc_digest_len(alg),
			i;
	unsigned long	n;

	hmac_setkey(&k, alg, pw, pwlen);
	hmac_compute(&k, salt, saltlen, one, sizeof(one), u);
	memcpy(t, u, dlen);
	for (n = 1; n < iterations; n++)
	{
		hmac_compute(&k, u, dlen, NULL, 0, u);
		for (i = 0; i < dlen; i++)
			t[i] ^= u[i];
	}
	memcpy(out, t, dlen);
	saslc_wipe(&k, sizeof(k));
	saslc_wipe(u, sizeof(u));
	saslc_wipe(t, sizeof(t));
}

/* ------------------------------------------------------------------ */
/* Base64 (RFC 4648), strict                                          */
/* ------------------------------------------------------------------ */

static const char	b64alpha[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

void
saslc_b64_encode(const unsigned char *data, size_t len, char *out)
{
	size_t		i,
			j = 0;
	unsigned long	val;

	for (i = 0; i < len; i += 3)
	{
		val = (unsigned long) data[i] << 16;
		if (i + 1 < len)
			val |= (unsigned long) data[i + 1] << 8;
		if (i + 2 < len)
			val |= (unsigned long) data[i + 2];
		out[j++] = b64alpha[(val >> 18) & 0x3F];
		out[j++] = b64alpha[(val >> 12) & 0x3F];
		out[j++] = (i + 1 < len) ? b64alpha[(val >> 6) & 0x3F] : '=';
		out[j++] = (i + 2 < len) ? b64alpha[val & 0x3F] : '=';
	}
	out[j] = '\0';
}

static int
b64_index(char c)
{
	if (c >= 'A' && c <= 'Z')
		return c - 'A';
	if (c >= 'a' && c <= 'z')
		return c - 'a' + 26;
	if (c >= '0' && c <= '9')
		return c - '0' + 52;
	if (c == '+')
		return 62;
	if (c == '/')
		return 63;
	return -1;
}

int
saslc_b64_decode(const char *in, size_t inlen, unsigned char *out,
		 size_t *outlen)
{
	size_t		i,
			j = 0;
	int		v[4],
			k,
			pad;
	unsigned long	val;

	*outlen = 0;
	if (inlen % 4)
		return -1;
	for (i = 0; i < inlen; i += 4)
	{
		pad = 0;
		for (k = 0; k < 4; k++)
		{
			if (in[i + k] == '=')
			{
				/* padding: last quantum only, last 1-2 chars */
				if (i + 4 != inlen || k < 2)
					return -1;
				v[k] = 0;
				pad++;
			}
			else
			{
				if (pad)	/* data after padding */
					return -1;
				v[k] = b64_index(in[i + k]);
				if (v[k] < 0)
					return -1;
			}
		}
		val = ((unsigned long) v[0] << 18) | ((unsigned long) v[1] << 12) |
		      ((unsigned long) v[2] << 6) | (unsigned long) v[3];
		/* unused bits must be zero (canonical encoding) */
		if ((pad == 2 && (val & 0xFFFF)) || (pad == 1 && (val & 0xFF)))
			return -1;
		out[j++] = (unsigned char) (val >> 16);
		if (pad < 2)
			out[j++] = (unsigned char) (val >> 8);
		if (pad < 1)
			out[j++] = (unsigned char) val;
	}
	*outlen = j;
	return 0;
}

/****************************************************************************/
