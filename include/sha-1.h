/*
 * sha-1.h — minimal SHA-1 for ScrollZ.
 *
 * Needed by the WebSocket client handshake (RFC 6455 Sec-WebSocket-Accept
 * verification). Standalone, endian neutral, no dependencies.
 */

#ifndef _sha_1_h_
#define _sha_1_h_

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t state[5];
    size_t count;               /* total bytes fed so far */
    unsigned char buffer[64];
    size_t bufloc;
} SHA1_CTX;

void SHA1_Init(SHA1_CTX *context);
void SHA1_Update(SHA1_CTX *context, const unsigned char *data, size_t len);
void SHA1_Final(unsigned char digest[20], SHA1_CTX *context);

#endif /* _sha_1_h_ */
