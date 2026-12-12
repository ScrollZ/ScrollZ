/*
 * sha-1.c — minimal SHA-1 implementation for ScrollZ.
 *
 * Used by the WebSocket client (RFC 6455 requires SHA-1 for the
 * Sec-WebSocket-Accept handshake verification). The tree already ships
 * sha-256.c but it is compiled out unless HAVE_GMP is defined, so this is
 * a separate, always-available implementation.
 *
 * Classic FIPS 180-1 construction, endian neutral: all 32-bit
 * loads/stores go through memcpy.
 */

#include <string.h>
#include "irc.h"
#include "sha-1.h"

#define SHA1_F0(b, c, d) (((b) & (c)) | (~(b) & (d)))
#define SHA1_F1(b, c, d) ((b) ^ (c) ^ (d))
#define SHA1_F2(b, c, d) (((b) & (c)) | ((b) & (d)) | ((c) & (d)))
#define SHA1_ROL(x, n) (((x) << (n)) | ((x) >> (32 - (n))))

static void sha1_be_load(uint32_t *dst, const unsigned char *src)
{
    unsigned char tmp[4];
    memcpy(tmp, src, 4);
    dst[0] = ((uint32_t) tmp[0] << 24) | ((uint32_t) tmp[1] << 16) |
             ((uint32_t) tmp[2] << 8) | ((uint32_t) tmp[3]);
}

static void sha1_be_store(unsigned char *dst, uint32_t src)
{
    dst[0] = (unsigned char) (src >> 24);
    dst[1] = (unsigned char) (src >> 16);
    dst[2] = (unsigned char) (src >> 8);
    dst[3] = (unsigned char) src;
}

static void sha1_transform(uint32_t state[5], const unsigned char chunk[64])
{
    uint32_t w[80];
    uint32_t a, b, c, d, e, temp;
    int i;

    for (i = 0; i < 16; i++)
        sha1_be_load(&w[i], chunk + 4 * i);
    for (i = 16; i < 80; i++)
        w[i] = SHA1_ROL(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);

    a = state[0]; b = state[1]; c = state[2]; d = state[3]; e = state[4];

    for (i = 0; i < 80; i++) {
        uint32_t f, k;
        if (i < 20)      { f = SHA1_F0(b, c, d); k = 0x5A827999; }
        else if (i < 40) { f = SHA1_F1(b, c, d); k = 0x6ED9EBA1; }
        else if (i < 60) { f = SHA1_F2(b, c, d); k = 0x8F1BBCDC; }
        else             { f = SHA1_F1(b, c, d); k = 0xCA62C1D6; }

        temp = SHA1_ROL(a, 5) + f + e + k + w[i];
        e = d;
        d = c;
        c = SHA1_ROL(b, 30);
        b = a;
        a = temp;
    }

    state[0] += a; state[1] += b; state[2] += c; state[3] += d; state[4] += e;
}

void SHA1_Init(SHA1_CTX *context)
{
    context->state[0] = 0x67452301;
    context->state[1] = 0xEFCDAB89;
    context->state[2] = 0x98BADCFE;
    context->state[3] = 0x10325476;
    context->state[4] = 0xC3D2E1F0;
    context->count = 0;
    context->bufloc = 0;
}

void SHA1_Update(SHA1_CTX *context, const unsigned char *data, size_t len)
{
    size_t i;

    context->count += len;

    /* finish a partially filled block first */
    if (context->bufloc) {
        size_t need = 64 - context->bufloc;
        if (len < need) {
            memcpy(context->buffer + context->bufloc, data, len);
            context->bufloc += len;
            return;
        }
        memcpy(context->buffer + context->bufloc, data, need);
        sha1_transform(context->state, context->buffer);
        context->bufloc = 0;
        data += need;
        len -= need;
    }

    /* whole blocks straight from the input */
    for (i = 0; i + 64 <= len; i += 64)
        sha1_transform(context->state, data + i);

    /* leftover */
    if (i < len) {
        memcpy(context->buffer, data + i, len - i);
        context->bufloc = len - i;
    }
}

void SHA1_Final(unsigned char digest[20], SHA1_CTX *context)
{
    unsigned char lenbuf[8];
    uint64_t bits = (uint64_t) context->count * 8;
    size_t padloc;
    int i;

    sha1_be_store(lenbuf, (uint32_t) (bits >> 32));
    sha1_be_store(lenbuf + 4, (uint32_t) bits);

    /* append 0x80, then zeros until 56 mod 64 */
    padloc = context->bufloc;
    context->buffer[padloc++] = 0x80;
    if (padloc > 56) {
        while (padloc < 64)
            context->buffer[padloc++] = 0;
        sha1_transform(context->state, context->buffer);
        padloc = 0;
    }
    while (padloc < 56)
        context->buffer[padloc++] = 0;

    memcpy(context->buffer + 56, lenbuf, 8);
    sha1_transform(context->state, context->buffer);

    for (i = 0; i < 5; i++)
        sha1_be_store(digest + 4 * i, context->state[i]);
}
