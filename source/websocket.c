/*
 * websocket.c — WebSocket (RFC 6455) client core for ScrollZ.
 *
 * Implements the client side of the IRCv3 websocket specification
 * (https://ircv3.net/specs/extensions/websocket):
 *
 *   - HTTP Upgrade handshake with Sec-WebSocket-Key/Accept verification
 *     (SHA-1, see sha-1.c) and IRCv3 subprotocol negotiation
 *     (binary.ircv3.net preferred, text.ircv3.net fallback).
 *   - Client-to-server frames are always masked (RFC 6455 section 5.1),
 *     one IRC line per frame, no trailing CRLF (spec requirement).
 *   - Server frames are decoded unmasked; fragmentation, ping/pong and
 *     close are handled. A hard message size cap (WS_MAX_MESSAGE) is
 *     enforced as a DoS measure (spec security considerations).
 *
 * This is Phase 1: a standalone core. Phase 2 wires it into server.c /
 * newio.c (dgets replacement, send_to_server, reconnects).  For wss://
 * the TLS upgrade happens before ws_client_handshake(); afterwards all
 * socket I/O is routed through the optional TLS transport hooks set by
 * ws_set_ssl() instead of raw read()/write() on the fd.
 *
 * Note on blocking: ws_read_line() blocks on read() like the legacy
 * dgets() path; timeout support (dgets_timeout style) is a Phase 2
 * concern for the main loop.
 */

#include "irc.h"
#include "ircaux.h"
#include "output.h"
#include "websocket.h"
#include "sha-1.h"

#include <sys/types.h>
#include <sys/socket.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <stdio.h>

/* ------------------------------------------------------------------ */
/* small helpers                                                       */
/* ------------------------------------------------------------------ */

static int ws_random_bytes(unsigned char *buf, size_t n)
{
    /* cached /dev/urandom fd, opened once and reopened on failure:
       avoids an open()/close() pair for every outgoing frame mask */
    static int urandom_fd = -1;
    size_t got = 0;
    ssize_t r;

    if (urandom_fd < 0) {
        urandom_fd = open("/dev/urandom", O_RDONLY);
        if (urandom_fd < 0)
            return -1;
    }
    while (got < n) {
        r = read(urandom_fd, buf + got, n - got);
        if (r > 0) {
            got += (size_t) r;
            continue;
        }
        if (r < 0 && errno == EINTR)
            continue;
        /* device error or unexpected EOF: drop the fd, reopen next call */
        close(urandom_fd);
        urandom_fd = -1;
        break;
    }
    return (got == n) ? 0 : -1;
}

static void ws_b64_encode(const unsigned char *in, size_t len, char *out)
{
    static const char tbl[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t i, o = 0;

    for (i = 0; i + 2 < len; i += 3) {
        out[o++] = tbl[in[i] >> 2];
        out[o++] = tbl[((in[i] & 0x03) << 4) | (in[i + 1] >> 4)];
        out[o++] = tbl[((in[i + 1] & 0x0F) << 2) | (in[i + 2] >> 6)];
        out[o++] = tbl[in[i + 2] & 0x3F];
    }
    if (i + 1 == len) {
        out[o++] = tbl[in[i] >> 2];
        out[o++] = tbl[(in[i] & 0x03) << 4];
        out[o++] = '=';
        out[o++] = '=';
    } else if (i + 2 == len) {
        out[o++] = tbl[in[i] >> 2];
        out[o++] = tbl[((in[i] & 0x03) << 4) | (in[i + 1] >> 4)];
        out[o++] = tbl[(in[i + 1] & 0x0F) << 2];
        out[o++] = '=';
    }
    out[o] = '\0';
}

/*
 * Write everything, honouring short writes and EINTR.  With a TLS
 * transport attached (wss://) the bytes go through ssl_write() instead
 * of the raw socket.
 */
static int ws_write_all(WebSocket *ws, const unsigned char *buf, size_t len)
{
    while (len > 0) {
        ssize_t n;

        if (ws->ssl_write)
            n = ws->ssl_write(ws->ssl_handle, buf, len);
        else
            n = write(ws->fd, buf, len);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (n == 0)
            return -1;
        buf += n;
        len -= (size_t) n;
    }
    return 0;
}

static int ws_grow_uchar(unsigned char **p, size_t *cap, size_t need)
{
    size_t newcap;
    unsigned char *np;

    if (need <= *cap)
        return 0;
    newcap = *cap ? *cap : 256;
    while (newcap < need)
        newcap *= 2;
    np = (unsigned char *) new_realloc((char *) *p, newcap);
    if (!np)
        return -1;
    *p = np;
    *cap = newcap;
    return 0;
}

/* Case-insensitive search for "name:" at the start of a header line;
   returns pointer to the value or NULL. The value is NUL-terminated
   in place inside hdr, so the returned pointer is invalidated by any
   later modification of the buffer (e.g. rxbuf compaction) — use it
   before the next read(). */
static char *ws_find_header(const char *hdr, size_t hdrlen, const char *name)
{
    size_t namelen = strlen(name);
    size_t i = 0;

    while (i < hdrlen) {
        size_t start = i;
        /* skip to end of this header line */
        while (i < hdrlen && hdr[i] != '\n')
            i++;
        /* line is hdr[start..i) possibly ending with '\r' */
        if (i - start >= namelen + 1 &&
            start + namelen < hdrlen &&
            strncasecmp(hdr + start, name, namelen) == 0 &&
            hdr[start + namelen] == ':') {
            char *v = (char *) hdr + start + namelen + 1;
            char *end = (char *) hdr + i;
            while (v < end && (*v == ' ' || *v == '\t'))
                v++;
            while (end > v && (end[-1] == ' ' || end[-1] == '\t' ||
                               end[-1] == '\r'))
                end--;
            *end = '\0';
            return v;
        }
        i++; /* skip the '\n' */
    }
    return NULL;
}

/* Case-insensitive match of one comma-separated token in a header
   value (used for Connection: and Sec-WebSocket-Protocol: lists);
   surrounding whitespace around each token is ignored. */
static int ws_header_has_token(const char *value, const char *token)
{
    const char *p = value;
    size_t tlen = strlen(token);

    while (*p) {
        const char *comma = strchr(p, ',');
        const char *s = p;
        const char *e = comma ? comma : p + strlen(p);

        while (s < e && (*s == ' ' || *s == '\t'))
            s++;
        while (e > s && (e[-1] == ' ' || e[-1] == '\t'))
            e--;
        if ((size_t) (e - s) == tlen && strncasecmp(s, token, tlen) == 0)
            return 1;
        if (!comma)
            break;
        p = comma + 1;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* construction / destruction                                          */
/* ------------------------------------------------------------------ */

WebSocket *ws_new(int fd)
{
    WebSocket *ws = (WebSocket *) new_malloc(sizeof(WebSocket));

    memset(ws, 0, sizeof(WebSocket));
    ws->fd = fd;
    ws->state = WS_STATE_NEW;
    ws->rxcap = WS_MAX_MESSAGE + 64;
    ws->rxbuf = (unsigned char *) new_malloc(ws->rxcap);
    return ws;
}

void ws_free(WebSocket *ws)
{
    int i;

    if (!ws)
        return;
    for (i = 0; i < ws->nlines; i++)
        if (ws->lines[i])
            new_free((void *) &ws->lines[i]);
    new_free((void *) &ws->lines);
    new_free((void *) &ws->rxbuf);
    new_free((void *) &ws->msgbuf);
    new_free((void *) &ws);
}

void
ws_set_ssl(WebSocket *ws, void *handle,
           ssize_t (*read_fn)(void *, void *, size_t),
           ssize_t (*write_fn)(void *, const void *, size_t),
           int (*pending_fn)(void *))
{
    if (!ws)
        return;
    ws->ssl_handle = handle;
    ws->ssl_read = read_fn;
    ws->ssl_write = write_fn;
    ws->ssl_pending = pending_fn;
}

/* ------------------------------------------------------------------ */
/* handshake                                                           */
/* ------------------------------------------------------------------ */

int ws_client_handshake(WebSocket *ws, const char *host, int port)
{
    unsigned char key[16];
    char key_b64[32];
    char expected_accept[32];
    SHA1_CTX ctx;
    unsigned char accept_raw[20];
    char *req;
    int reqlen;
    size_t hdr_end = 0;

    if (ws_random_bytes(key, sizeof(key))) {
        say("WebSocket: cannot read /dev/urandom for handshake key");
        return -1;
    }
    ws_b64_encode(key, sizeof(key), key_b64);

    /* expected Sec-WebSocket-Accept = base64(SHA1(key + GUID)) */
    SHA1_Init(&ctx);
    SHA1_Update(&ctx, (const unsigned char *) key_b64, strlen(key_b64));
    SHA1_Update(&ctx, (const unsigned char *) WS_GUID, strlen(WS_GUID));
    SHA1_Final(accept_raw, &ctx);
    ws_b64_encode(accept_raw, sizeof(accept_raw), expected_accept);

    reqlen = snprintf(NULL, 0,
        "GET / HTTP/1.1\r\n"
        "Host: %s:%d\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        "Sec-WebSocket-Key: %s\r\n"
        "Sec-WebSocket-Version: 13\r\n"
        "Sec-WebSocket-Protocol: %s, %s\r\n"
        "\r\n",
        host, port, key_b64, WS_SUBPROTO_BINARY, WS_SUBPROTO_TEXT);
    req = new_malloc((size_t) reqlen + 1);
    snprintf(req, (size_t) reqlen + 1,
        "GET / HTTP/1.1\r\n"
        "Host: %s:%d\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        "Sec-WebSocket-Key: %s\r\n"
        "Sec-WebSocket-Version: 13\r\n"
        "Sec-WebSocket-Protocol: %s, %s\r\n"
        "\r\n",
        host, port, key_b64, WS_SUBPROTO_BINARY, WS_SUBPROTO_TEXT);

    ws->state = WS_STATE_HANDSHAKE;
    if (ws_write_all(ws, (const unsigned char *) req, (size_t) reqlen)) {
        say("WebSocket: handshake request write failed: %s", strerror(errno));
        new_free((void *) &req);
        ws->state = WS_STATE_CLOSED;
        return -1;
    }
    new_free((void *) &req);

    /* read the response headers until the blank line */
    for (;;) {
        size_t i;
        for (i = ws->rxoff; i + 4 <= ws->rxlen; i++) {
            if (ws->rxbuf[i] == '\r' && ws->rxbuf[i + 1] == '\n' &&
                ws->rxbuf[i + 2] == '\r' && ws->rxbuf[i + 3] == '\n') {
                hdr_end = i + 4;
                break;
            }
        }
        if (hdr_end)
            break;
        if (ws->rxlen >= WS_MAX_HEADER) {
            say("WebSocket: handshake response too large");
            ws->state = WS_STATE_CLOSED;
            return -1;
        }
        if (ws->rxlen == ws->rxcap &&
            ws_grow_uchar(&ws->rxbuf, &ws->rxcap, ws->rxlen + 1024)) {
            say("WebSocket: out of memory during handshake");
            ws->state = WS_STATE_CLOSED;
            return -1;
        }
        {
            ssize_t n;

            if (ws->ssl_read)
                n = ws->ssl_read(ws->ssl_handle, ws->rxbuf + ws->rxlen,
                                 ws->rxcap - ws->rxlen);
            else
                n = read(ws->fd, ws->rxbuf + ws->rxlen,
                         ws->rxcap - ws->rxlen);
            if (n == 0) {
                say("WebSocket: connection closed during handshake");
                ws->state = WS_STATE_CLOSED;
                return -1;
            }
            if (n < 0) {
                if (errno == EINTR)
                    continue;
                say("WebSocket: handshake read failed: %s", strerror(errno));
                ws->state = WS_STATE_CLOSED;
                return -1;
            }
            ws->rxlen += (size_t) n;
        }
    }

    /* status line must be "HTTP/1.x 101 ..." */
    {
        size_t p = 5;

        if (hdr_end < 12 || memcmp(ws->rxbuf, "HTTP/", 5)) {
            say("WebSocket: server rejected the upgrade (not an HTTP response)");
            ws->state = WS_STATE_CLOSED;
            return -1;
        }
        /* skip the version token, then require the 3-digit code to be 101 */
        while (p < hdr_end && ws->rxbuf[p] != ' ' && ws->rxbuf[p] != '\r')
            p++;
        if (p + 4 > hdr_end || memcmp(ws->rxbuf + p + 1, "101", 3)) {
            say("WebSocket: server rejected the upgrade (not a 101 response)");
            ws->state = WS_STATE_CLOSED;
            return -1;
        }
    }

    /* RFC 6455 4.1: a 101 response must also carry
       "Upgrade: websocket" and "Connection: Upgrade" */
    {
        char *upgrade = ws_find_header((char *) ws->rxbuf, hdr_end, "Upgrade");
        char *connection = ws_find_header((char *) ws->rxbuf, hdr_end,
                                          "Connection");

        if (!upgrade || strcasecmp(upgrade, "websocket") ||
            !connection || !ws_header_has_token(connection, "upgrade")) {
            say("WebSocket: missing/invalid Upgrade or Connection header");
            ws->state = WS_STATE_CLOSED;
            return -1;
        }
    }

    /* verify Sec-WebSocket-Accept */
    {
        char *accept = ws_find_header((char *) ws->rxbuf, hdr_end,
                                      "Sec-WebSocket-Accept");
        if (!accept || strcmp(accept, expected_accept)) {
            say("WebSocket: bad Sec-WebSocket-Accept (handshake failed)");
            ws->state = WS_STATE_CLOSED;
            return -1;
        }
    }

    /* subprotocol negotiation: the server echoes exactly one of the
       tokens we offered, so match whole comma-separated tokens */
    {
        char *proto = ws_find_header((char *) ws->rxbuf, hdr_end,
                                     "Sec-WebSocket-Protocol");
        if (proto && ws_header_has_token(proto, WS_SUBPROTO_BINARY))
            ws->use_binary = 1;
        else if (proto && ws_header_has_token(proto, WS_SUBPROTO_TEXT))
            ws->use_binary = 0;
        else {
            /* spec: if no subprotocol is agreed, behaviour is
               implementation-defined; we fall back to text frames */
            ws->use_binary = 0;
            say("WebSocket: no IRCv3 subprotocol negotiated, using text frames");
        }
    }

    /* keep any bytes the server pipelined after the headers */
    ws->rxoff = hdr_end;
    ws->state = WS_STATE_OPEN;
    say("WebSocket: connected to %s:%d (%s)", host, port,
        ws->use_binary ? WS_SUBPROTO_BINARY : WS_SUBPROTO_TEXT);
    return 0;
}

/* ------------------------------------------------------------------ */
/* frame sending                                                       */
/* ------------------------------------------------------------------ */

/* build one masked frame (RFC 6455 5.1) into a fresh buffer */
static unsigned char *ws_build_frame(int opcode, const void *payload,
                                     size_t paylen, size_t *outlen)
{
    unsigned char mask[4];
    unsigned char *frame;
    size_t hlen = 2 + 4, i;

    if (ws_random_bytes(mask, sizeof(mask)))
        return NULL;

    if (paylen >= 126)
        hlen += (paylen < 65536) ? 2 : 8;
    frame = (unsigned char *) new_malloc(hlen + paylen);

    frame[0] = (unsigned char) (0x80 | opcode);   /* FIN + opcode */
    if (paylen < 126) {
        frame[1] = (unsigned char) (0x80 | paylen);
    } else if (paylen < 65536) {
        frame[1] = (unsigned char) (0x80 | 126);
        frame[2] = (unsigned char) (paylen >> 8);
        frame[3] = (unsigned char) (paylen & 0xFF);
    } else {
        frame[1] = (unsigned char) (0x80 | 127);
        for (i = 0; i < 8; i++)
            frame[2 + i] = (unsigned char) ((uint64_t) paylen >> (56 - 8 * i));
    }
    memcpy(frame + hlen - 4, mask, 4);
    for (i = 0; i < paylen; i++)
        frame[hlen + i] = ((const unsigned char *) payload)[i] ^ mask[i & 3];

    *outlen = hlen + paylen;
    return frame;
}

static int ws_send_frame(WebSocket *ws, int opcode, const void *payload,
                         size_t paylen)
{
    size_t flen = 0;
    unsigned char *frame = ws_build_frame(opcode, payload, paylen, &flen);
    int r;

    if (!frame)
        return -1;
    r = ws_write_all(ws, frame, flen);
    new_free((void *) &frame);
    if (r)
        ws->state = WS_STATE_CLOSED;
    return r;
}

int ws_send_line(WebSocket *ws, const char *line)
{
    size_t len = strlen(line);

    if (ws->state != WS_STATE_OPEN)
        return -1;

    /* the spec forbids trailing CR/LF inside messages; strip defensively */
    while (len && (line[len - 1] == '\r' || line[len - 1] == '\n'))
        len--;

    return ws_send_frame(ws, ws->use_binary ? WS_OP_BIN : WS_OP_TEXT,
                         line, len);
}

/*
 * Best-effort, never-blocking control-frame send: one write() on a
 * temporarily non-blocking fd; partial writes and errors are ignored.
 * Used for pong/close replies, where a dead or slow peer must never
 * stall the client. Data frames keep the blocking path.
 *
 * Over TLS (wss://) the O_NONBLOCK trick is not used: a partially
 * written TLS record cannot safely be resumed later, and control
 * frames are tiny, so the write goes through ssl_write() blocking.
 */
static void ws_send_control_frame_nowait(WebSocket *ws, int opcode,
                                         const void *payload, size_t paylen)
{
    size_t flen = 0;
    unsigned char *frame = ws_build_frame(opcode, payload, paylen, &flen);
    int flags;

    if (!frame || ws->fd < 0)
        return;
    if (ws->ssl_write) {
        ssize_t n = ws->ssl_write(ws->ssl_handle, frame, flen);

        (void) n; /* best effort */
        new_free((void *) &frame);
        return;
    }
    flags = fcntl(ws->fd, F_GETFL);
    if (flags >= 0)
        fcntl(ws->fd, F_SETFL, flags | O_NONBLOCK);
    {
        ssize_t n = write(ws->fd, frame, flen);

        (void) n; /* best effort */
    }
    if (flags >= 0)
        fcntl(ws->fd, F_SETFL, flags);
    new_free((void *) &frame);
}

/* ------------------------------------------------------------------ */
/* frame receiving                                                     */
/* ------------------------------------------------------------------ */

/*
 * Try to consume one complete frame from rxbuf.
 * Returns 1 (frame consumed, details in out params), 0 (need more
 * data) or -1 (protocol violation).
 */
static int ws_decode_frame(WebSocket *ws, int *opcode,
                           unsigned char **payload, size_t *paylen, int *fin)
{
    size_t off = ws->rxoff, avail = ws->rxlen - ws->rxoff;
    unsigned char b0, b1;
    size_t plen, hlen;
    int i;

    if (avail < 2)
        return 0;
    b0 = ws->rxbuf[off];
    b1 = ws->rxbuf[off + 1];

    if (b0 & 0x70)
        return -1;               /* RSV bits must be zero (no extensions) */
    if (b1 & 0x80)
        return -1;               /* server-to-client frames MUST NOT be masked */

    *fin = (b0 & 0x80) != 0;
    *opcode = b0 & 0x0F;
    plen = b1 & 0x7F;
    hlen = 2;

    if (plen == 126) {
        if (avail < 4)
            return 0;
        plen = ((size_t) ws->rxbuf[off + 2] << 8) | ws->rxbuf[off + 3];
        hlen = 4;
        if (plen < 126)
            return -1;           /* non-minimal encoding */
    } else if (plen == 127) {
        if (avail < 10)
            return 0;
        if (ws->rxbuf[off + 2] & 0x80)
            return -1;
        plen = 0;
        for (i = 0; i < 8; i++)
            plen = (plen << 8) | ws->rxbuf[off + 2 + i];
        hlen = 10;
        if (plen < 65536)
            return -1;           /* non-minimal encoding */
    }

    if (*opcode >= 0x8 && plen > 125)
        return -1;               /* control frames carry at most 125 bytes */
    if (plen > WS_MAX_MESSAGE)
        return -1;               /* DoS limit (spec security considerations) */
    if (avail < hlen + plen)
        return 0;

    *payload = ws->rxbuf + off + hlen;
    *paylen = plen;
    ws->rxoff = off + hlen + plen;
    return 1;
}

static void ws_queue_line(WebSocket *ws, const char *line)
{
    char *copy;

    if (ws->nlines >= ws->lines_cap) {
        int newcap = ws->lines_cap ? ws->lines_cap * 2 : 8;
        char **np = (char **) new_realloc((char *) ws->lines,
                                          (size_t) newcap * sizeof(char *));
        if (!np)
            return;
        ws->lines = np;
        ws->lines_cap = newcap;
    }
    copy = new_malloc(strlen(line) + 1);
    strcpy(copy, line);
    ws->lines[ws->nlines++] = copy;
}

/*
 * Consume as many complete frames as available.
 * Returns 0 (keep reading), 1 (at least one line queued), 2 (close
 * frame received) or -1 (protocol error).
 */
static int ws_pump(WebSocket *ws)
{
    int queued = 0;

    for (;;) {
        int opcode, fin, r;
        unsigned char *payload;
        size_t paylen;

        r = ws_decode_frame(ws, &opcode, &payload, &paylen, &fin);
        if (r < 0) {
            say("WebSocket: protocol error from server");
            return -1;
        }
        if (r == 0)
            return queued ? 1 : 0;

        switch (opcode) {
        case WS_OP_CLOSE:
            ws->closed_recv = 1;
            if (!ws->closed_sent) {
                unsigned char status[2];
                status[0] = 0x03; /* 1000 */
                status[1] = 0xE8;
                ws_send_control_frame_nowait(ws, WS_OP_CLOSE, status, 2);
                ws->closed_sent = 1;
            }
            return 2;

        case WS_OP_PING:
            /* answer with the same payload (RFC 6455 5.5.2/5.5.3) */
            ws_send_control_frame_nowait(ws, WS_OP_PONG, payload, paylen);
            break;

        case WS_OP_PONG:
            break;               /* unsolicited pong: ignore */

        case WS_OP_TEXT:
        case WS_OP_BIN:
            if (ws->msg_open) {
                say("WebSocket: data frame while message open");
                return -1;
            }
            ws->msg_open = 1;
            ws->msglen = 0;
            /* fall through to append */
            /* FALLTHROUGH */
        case WS_OP_CONT:
            if (opcode == WS_OP_CONT && !ws->msg_open) {
                say("WebSocket: continuation without start");
                return -1;
            }
            if (ws->msglen + paylen > WS_MAX_MESSAGE) {
                say("WebSocket: message larger than %d bytes, dropping",
                    WS_MAX_MESSAGE);
                return -1;
            }
            if (ws_grow_uchar(&ws->msgbuf, &ws->msgcap, ws->msglen + paylen + 1))
                return -1;
            memcpy(ws->msgbuf + ws->msglen, payload, paylen);
            ws->msglen += paylen;
            if (fin) {
                ws->msgbuf[ws->msglen] = '\0';
                ws_queue_line(ws, (char *) ws->msgbuf);
                ws->msg_open = 0;
                ws->msglen = 0;
                queued = 1;
            }
            break;

        default:
            say("WebSocket: reserved opcode %d", opcode);
            return -1;
        }
    }
}

ssize_t ws_read_line(WebSocket *ws, char *buf, size_t buflen)
{
    if (buflen == 0)
        return -1;

    for (;;) {
        /* 1. hand out a queued line if we have one */
        if (ws->line_head < ws->nlines) {
            int idx = ws->line_head++;
            char *line = ws->lines[idx];
            size_t n = strlen(line);
            if (n >= buflen)
                n = buflen - 1;
            memcpy(buf, line, n);
            buf[n] = '\0';
            new_free((void *) &line);
            ws->lines[idx] = NULL; /* consumed slot must not be freed twice */
            if (ws->line_head >= ws->nlines) {
                ws->line_head = 0;
                ws->nlines = 0;
            }
            return (ssize_t) n;
        }

        /* 2. connection finished? */
        if (ws->closed_recv || ws->state == WS_STATE_CLOSED)
            return 0;

        /* 3. compact rxbuf and read more from the socket */
        if (ws->rxoff) {
            memmove(ws->rxbuf, ws->rxbuf + ws->rxoff, ws->rxlen - ws->rxoff);
            ws->rxlen -= ws->rxoff;
            ws->rxoff = 0;
        }
        if (ws->rxlen == ws->rxcap &&
            ws_grow_uchar(&ws->rxbuf, &ws->rxcap, ws->rxlen + 1024))
            return -1;
        {
            ssize_t n;

            if (ws->ssl_read)
                n = ws->ssl_read(ws->ssl_handle, ws->rxbuf + ws->rxlen,
                                 ws->rxcap - ws->rxlen);
            else
                n = read(ws->fd, ws->rxbuf + ws->rxlen,
                         ws->rxcap - ws->rxlen);
            if (n == 0) {
                ws->state = WS_STATE_CLOSED;
                return 0;
            }
            if (n < 0) {
                if (errno == EINTR)
                    continue;
                /* A non-blocking connect() that was reported as pending
                   and then failed (e.g. auto-reconnect to a server that
                   stayed down) surfaces here as a connection-level
                   errno.  The caller already reports the disconnect,
                   so don't add a scary WebSocket-specific message. */
                if (errno != ECONNREFUSED && errno != ECONNRESET &&
                    errno != ECONNABORTED && errno != EPIPE &&
                    errno != ENOTCONN)
                    say("WebSocket: read error: %s", strerror(errno));
                ws->state = WS_STATE_CLOSED;
                return -1;
            }
            ws->rxlen += (size_t) n;
        }

        /* 4. decode whatever we now have */
        {
            int r = ws_pump(ws);
            if (r < 0) {
                ws->state = WS_STATE_CLOSED;
                return -1;
            }
            /* r == 1: loop around and hand out the line
               r == 2: closed_recv set, loop returns 0 (after queue drain)
               r == 0: loop around and read more */
        }
    }
}

/* ------------------------------------------------------------------ */
/* closing                                                             */
/* ------------------------------------------------------------------ */

int ws_close(WebSocket *ws)
{
    if (ws->state == WS_STATE_OPEN || ws->state == WS_STATE_CLOSING) {
        if (!ws->closed_sent) {
            unsigned char status[2];
            status[0] = 0x03; /* 1000 */
            status[1] = 0xE8;
            ws_send_control_frame_nowait(ws, WS_OP_CLOSE, status, 2);
            ws->closed_sent = 1;
        }
        ws->state = WS_STATE_CLOSED;
    }
    return 0;
}

void ws_close_fd(WebSocket *ws)
{
    ws_close(ws);
    if (ws->fd >= 0) {
        close(ws->fd);
        ws->fd = -1;
    }
}
