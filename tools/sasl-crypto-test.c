/*
 * sasl-crypto-test.c: known-answer tests for the SASL primitives in
 * source/saslcrypto.c (SHA-1/256/512, HMAC, PBKDF2, strict base64) and the
 * RFC 5802 (SCRAM-SHA-1) / RFC 7677 (SCRAM-SHA-256) example exchanges.
 *
 * Build and run (from the workspace root; tools/sasl-test.py does this too):
 *
 *	gcc -std=gnu17 -Wall -Iinclude -DHAVE_CONFIG_H -o /tmp/sasl-crypto-test \
 *	    tools/sasl-crypto-test.c source/saslcrypto.c source/sha-1.c
 *	/tmp/sasl-crypto-test
 *
 * Prints "OK" and exits 0 if everything passes.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "irc.h"
#include "saslcrypto.h"

static int	failures = 0;
static int	checks = 0;

static void
tohex(const unsigned char *d, size_t n, char *out)
{
	size_t	i;

	for (i = 0; i < n; i++)
		sprintf(out + 2 * i, "%02x", d[i]);
	out[2 * n] = '\0';
}

static void
check_hex(const char *what, const unsigned char *d, size_t n, const char *want)
{
	char	hex[2 * SASLC_MAX_DIGEST + 1];

	checks++;
	tohex(d, n, hex);
	if (strcmp(hex, want))
	{
		failures++;
		printf("FAIL %s\n  got  %s\n  want %s\n", what, hex, want);
	}
}

static void
check_str(const char *what, const char *got, const char *want)
{
	checks++;
	if (strcmp(got, want))
	{
		failures++;
		printf("FAIL %s\n  got  %s\n  want %s\n", what, got, want);
	}
}

static void
check_int(const char *what, long got, long want)
{
	checks++;
	if (got != want)
	{
		failures++;
		printf("FAIL %s: got %ld want %ld\n", what, got, want);
	}
}

#define S(x)	((const unsigned char *) (x)), strlen(x)

static void
test_hash(void)
{
	unsigned char	d[SASLC_MAX_DIGEST];
	unsigned char	*big;
	size_t		i;

	saslc_hash(SASLC_SHA1, S("abc"), d);
	check_hex("sha1 abc", d, 20, "a9993e364706816aba3e25717850c26c9cd0d89d");
	saslc_hash(SASLC_SHA1, S(""), d);
	check_hex("sha1 empty", d, 20, "da39a3ee5e6b4b0d3255bfef95601890afd80709");

	saslc_hash(SASLC_SHA256, S("abc"), d);
	check_hex("sha256 abc", d, 32,
	    "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
	saslc_hash(SASLC_SHA256, S(""), d);
	check_hex("sha256 empty", d, 32,
	    "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
	saslc_hash(SASLC_SHA256,
	    S("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"), d);
	check_hex("sha256 448-bit", d, 32,
	    "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");

	saslc_hash(SASLC_SHA512, S("abc"), d);
	check_hex("sha512 abc", d, 64,
	    "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a"
	    "2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f");
	saslc_hash(SASLC_SHA512, S(""), d);
	check_hex("sha512 empty", d, 64,
	    "cf83e1357eefb8bdf1542850d66d8007d620e4050b5715dc83f4a921d36ce9ce"
	    "47d0d13c5d85f2b0ff8318d2877eec2f63b931bd47417a81a538327af927da3e");
	saslc_hash(SASLC_SHA512,
	    S("abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmn"
	      "hijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu"), d);
	check_hex("sha512 896-bit", d, 64,
	    "8e959b75dae313da8cf4f72814fc143f8f7779c6eb9f7fa17299aeadb6889018"
	    "501d289e4900f7e4331b99dec4b5433ac7d329eeb6dd26545e96e55b874be909");

	/* one million 'a' exercises many blocks and the length counter */
	big = malloc(1000000);
	for (i = 0; i < 1000000; i++)
		big[i] = 'a';
	saslc_hash(SASLC_SHA256, big, 1000000, d);
	check_hex("sha256 1M a", d, 32,
	    "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
	saslc_hash(SASLC_SHA512, big, 1000000, d);
	check_hex("sha512 1M a", d, 64,
	    "e718483d0ce769644e2e42c7bc15b4638e1f98b13b2044285632a803afa973eb"
	    "de0ff244877ea60a4cb0432ce577c31beb009c5c2c49aa2e4eadb217ad8cc09b");
	saslc_hash(SASLC_SHA1, big, 1000000, d);
	check_hex("sha1 1M a", d, 20, "34aa973cd4c4daa4f61eeb2bdbad27316534016f");
	free(big);

	check_int("digest_len sha1", (long) saslc_digest_len(SASLC_SHA1), 20);
	check_int("digest_len sha256", (long) saslc_digest_len(SASLC_SHA256), 32);
	check_int("digest_len sha512", (long) saslc_digest_len(SASLC_SHA512), 64);
	check_int("digest_len bad", (long) saslc_digest_len(99), 0);
}

static void
test_hmac(void)
{
	unsigned char	d[SASLC_MAX_DIGEST];
	unsigned char	key[131];

	memset(key, 0x0b, 20);
	saslc_hmac(SASLC_SHA1, key, 20, S("Hi There"), d);
	check_hex("hmac-sha1 rfc2202 #1", d, 20,
	    "b617318655057264e28bc0b6fb378c8ef146be00");
	saslc_hmac(SASLC_SHA256, key, 20, S("Hi There"), d);
	check_hex("hmac-sha256 rfc4231 #1", d, 32,
	    "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7");
	saslc_hmac(SASLC_SHA512, key, 20, S("Hi There"), d);
	check_hex("hmac-sha512 rfc4231 #1", d, 64,
	    "87aa7cdea5ef619d4ff0b4241a1d6cb02379f4e2ce4ec2787ad0b30545e17cde"
	    "daa833b7d6b8a702038b274eaea3f4e4be9d914eeb61f1702e696c203a126854");

	/* key longer than the block size is hashed first */
	memset(key, 0xaa, 131);
	saslc_hmac(SASLC_SHA256, key, 131,
	    S("Test Using Larger Than Block-Size Key - Hash Key First"), d);
	check_hex("hmac-sha256 rfc4231 #6", d, 32,
	    "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54");
	saslc_hmac(SASLC_SHA512, key, 131,
	    S("Test Using Larger Than Block-Size Key - Hash Key First"), d);
	check_hex("hmac-sha512 rfc4231 #6", d, 64,
	    "80b24263c7c1a3ebb71493c1dd7be8b49b46d1f41b4aeec1121b013783f8f352"
	    "6b56d037e05f2598bd0fd2215d6a1e5295e64f73f63f0aec8b915a985d786598");
}

static void
test_pbkdf2(void)
{
	unsigned char	d[SASLC_MAX_DIGEST];

	saslc_pbkdf2(SASLC_SHA1, S("password"), S("salt"), 1, d);
	check_hex("pbkdf2-sha1 c=1", d, 20,
	    "0c60c80f961f0e71f3a9b524af6012062fe037a6");
	saslc_pbkdf2(SASLC_SHA1, S("password"), S("salt"), 2, d);
	check_hex("pbkdf2-sha1 c=2", d, 20,
	    "ea6c014dc72d6f8ccd1ed92ace1d41f0d8de8957");
	saslc_pbkdf2(SASLC_SHA1, S("password"), S("salt"), 4096, d);
	check_hex("pbkdf2-sha1 c=4096", d, 20,
	    "4b007901b765489abead49d926f721d065a429c1");

	saslc_pbkdf2(SASLC_SHA256, S("password"), S("salt"), 1, d);
	check_hex("pbkdf2-sha256 c=1", d, 32,
	    "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b");
	saslc_pbkdf2(SASLC_SHA256, S("password"), S("salt"), 4096, d);
	check_hex("pbkdf2-sha256 c=4096", d, 32,
	    "c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a");

	saslc_pbkdf2(SASLC_SHA512, S("password"), S("salt"), 1, d);
	check_hex("pbkdf2-sha512 c=1", d, 64,
	    "867f70cf1ade02cff3752599a3a53dc4af34c7a669815ae5d513554e1c8cf252"
	    "c02d470a285a0501bad999bfe943c08f050235d7d68b1da55e63f73b60a57fce");
}

static void
test_base64(void)
{
	static const struct { const char *plain; const char *enc; } v[] = {
		{ "", "" }, { "f", "Zg==" }, { "fo", "Zm8=" },
		{ "foo", "Zm9v" }, { "foob", "Zm9vYg==" },
		{ "fooba", "Zm9vYmE=" }, { "foobar", "Zm9vYmFy" }
	};
	static const char *bad[] = {
		"Zg=",		/* length not a multiple of 4 */
		"Zg",		/* missing padding */
		"Zm9v!A==",	/* illegal character */
		"Zg==Zg==",	/* padding in the middle */
		"Z===",		/* too much padding */
		"=Zg=",		/* padding first */
		"Zh==",		/* non-zero trailing bits */
		"Zm9=",		/* non-zero trailing bits */
		"Zm 9v",	/* whitespace */
		"Zm9v\n",	/* newline */
		"Zm-_",		/* URL-safe alphabet */
		"Zg=A"		/* data after padding */
	};
	char		enc[64];
	unsigned char	dec[64];
	size_t		outlen;
	size_t		i;
	char		what[64];

	for (i = 0; i < sizeof(v) / sizeof(v[0]); i++)
	{
		saslc_b64_encode((const unsigned char *) v[i].plain,
				 strlen(v[i].plain), enc);
		sprintf(what, "b64 encode '%s'", v[i].plain);
		check_str(what, enc, v[i].enc);
		sprintf(what, "b64 decode '%s'", v[i].enc);
		check_int(what, saslc_b64_decode(v[i].enc, strlen(v[i].enc),
						 dec, &outlen), 0);
		check_int(what, (long) outlen, (long) strlen(v[i].plain));
		check_int(what, memcmp(dec, v[i].plain, outlen), 0);
	}
	for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
	{
		sprintf(what, "b64 reject '%s'", bad[i]);
		check_int(what, saslc_b64_decode(bad[i], strlen(bad[i]),
						 dec, &outlen), -1);
	}
	check_int("b64 SASLC_B64_LEN(0)", SASLC_B64_LEN(0), 0);
	check_int("b64 SASLC_B64_LEN(1)", SASLC_B64_LEN(1), 4);
	check_int("b64 SASLC_B64_LEN(3)", SASLC_B64_LEN(3), 4);
	check_int("b64 SASLC_B64_LEN(4)", SASLC_B64_LEN(4), 8);
}

static void
test_wipe_equal(void)
{
	unsigned char	a[8] = "abcdefg";
	unsigned char	b[8] = "abcdefg";

	check_int("equal same", saslc_equal(a, b, 8), 1);
	b[7] = 'x';
	check_int("equal differ last", saslc_equal(a, b, 8), 0);
	saslc_wipe(a, sizeof(a));
	check_int("wipe", a[0] | a[3] | a[7], 0);
}

/*
 * The full SCRAM computation (RFC 5802 section 3) on top of the
 * primitives, with the nonces of the RFC examples.
 */
static void
scram_example(const char *what, int alg, const char *gs2,
	      const char *user, const char *pw,
	      const char *cnonce, const char *snonce_ext,
	      const char *salt_b64, unsigned long iter,
	      const char *want_proof, const char *want_server_sig)
{
	unsigned char	salt[64], salted[SASLC_MAX_DIGEST],
			ckey[SASLC_MAX_DIGEST], skey[SASLC_MAX_DIGEST],
			stored[SASLC_MAX_DIGEST], csig[SASLC_MAX_DIGEST],
			proof[SASLC_MAX_DIGEST], ssig[SASLC_MAX_DIGEST];
	char		bare[256], sfirst[256], cfwp[256], authmsg[1024],
			gs2b64[64], b64[2 * SASLC_MAX_DIGEST], name[96];
	size_t		saltlen, dlen = saslc_digest_len(alg), i;

	snprintf(bare, sizeof(bare), "n=%s,r=%s", user, cnonce);
	snprintf(sfirst, sizeof(sfirst), "r=%s%s,s=%s,i=%lu", cnonce,
		 snonce_ext, salt_b64, iter);
	saslc_b64_encode((const unsigned char *) gs2, strlen(gs2), gs2b64);
	snprintf(cfwp, sizeof(cfwp), "c=%s,r=%s%s", gs2b64, cnonce, snonce_ext);
	snprintf(authmsg, sizeof(authmsg), "%s,%s,%s", bare, sfirst, cfwp);

	saslc_b64_decode(salt_b64, strlen(salt_b64), salt, &saltlen);
	saslc_pbkdf2(alg, S(pw), salt, saltlen, iter, salted);
	saslc_hmac(alg, salted, dlen, S("Client Key"), ckey);
	saslc_hash(alg, ckey, dlen, stored);
	saslc_hmac(alg, stored, dlen, S(authmsg), csig);
	for (i = 0; i < dlen; i++)
		proof[i] = ckey[i] ^ csig[i];
	saslc_b64_encode(proof, dlen, b64);
	sprintf(name, "%s ClientProof", what);
	check_str(name, b64, want_proof);

	saslc_hmac(alg, salted, dlen, S("Server Key"), skey);
	saslc_hmac(alg, skey, dlen, S(authmsg), ssig);
	saslc_b64_encode(ssig, dlen, b64);
	sprintf(name, "%s ServerSignature", what);
	check_str(name, b64, want_server_sig);
}

static void
test_scram(void)
{
	/* RFC 5802 section 5 (SCRAM-SHA-1) */
	scram_example("RFC5802 SCRAM-SHA-1", SASLC_SHA1, "n,,", "user", "pencil",
	    "fyko+d2lbbFgONRv9qkxdawL", "3rfcNHYJY1ZVvWVs7j",
	    "QSXCR+Q6sek8bf92", 4096,
	    "v0X8v3Bz2T0CJGbJQyF0X+HI4Ts=", "rmF9pqV8S7suAoZWja4dJRkFsKQ=");
	/* RFC 7677 section 3 (SCRAM-SHA-256) */
	scram_example("RFC7677 SCRAM-SHA-256", SASLC_SHA256, "n,,", "user",
	    "pencil", "rOprNGfwEbeRWgbNEkqO",
	    "%hvYDpWUa2RaTCAfuxFIlj)hNlF$k0",
	    "W22ZaJ0SNY7soEsUEjb6gQ==", 4096,
	    "dHzbZapWIk4jUhN+Ute9ytag9zjfMHgsqmmiz7AndVQ=",
	    "6rriTRBi23WpRR/wtup+mMhUZUn/dB5nLTJRsjl95G4=");
}

int
main(void)
{
	test_hash();
	test_hmac();
	test_pbkdf2();
	test_base64();
	test_wipe_equal();
	test_scram();
	if (failures)
	{
		printf("%d of %d checks FAILED\n", failures, checks);
		return 1;
	}
	printf("OK (%d checks)\n", checks);
	return 0;
}
