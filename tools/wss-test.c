/*
 * wss-test.c — TLS test harness for the ScrollZ WebSocket core
 * (Phase 4 of doc/websocket-plan.md).
 *
 * Mirrors ws-test.c, but wraps the socket in TLS (OpenSSL) and routes
 * the WebSocket's I/O through the ws_set_ssl() transport hooks — the
 * same mechanism server.c uses for wss://.  Verifies that the HTTP
 * upgrade and all frame I/O (handshake, data frames, PING/PONG,
 * close) work transparently over TLS.
 *
 * Build:
 *   gcc -std=gnu17 -Wall -Iinclude -DHAVE_CONFIG_H -o /tmp/wss-test \
 *       tools/wss-test.c source/websocket.c source/sha-1.c -lssl -lcrypto
 * Run (with tools/wss-test-server.py listening):
 *   /tmp/wss-test 127.0.0.1 9443
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <openssl/ssl.h>

#include "websocket.h"

/* ---- stubs for ScrollZ helpers (signatures match ircaux.h) ---- */

char *new_malloc(size_t n)
{
    char *p = malloc(n);
    if (!p) {
        fprintf(stderr, "wss-test: out of memory\n");
        exit(1);
    }
    return p;
}

char *new_realloc(char *p, size_t n)
{
    char *np = realloc(p, n);
    if (!np) {
        fprintf(stderr, "wss-test: out of memory\n");
        exit(1);
    }
    return np;
}

void new_free(void *iptr)
{
    void **ptr = (void **) iptr;
    free(*ptr);
    *ptr = NULL;
}

/* output.h declares Window *say(char *, ...); ABI-compatible stub */
void *say(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stdout, fmt, ap);
    va_end(ap);
    fputc('\n', stdout);
    return NULL;
}

/* ---- TLS transport adapters: same shape as server.c's wss:// ones -- */

static ssize_t
tls_read(void *handle, void *buf, size_t len)
{
    return (ssize_t) SSL_read((SSL *) handle, buf, (int) len);
}

static ssize_t
tls_write(void *handle, const void *buf, size_t len)
{
    return (ssize_t) SSL_write((SSL *) handle, buf, (int) len);
}

static int
tls_pending(void *handle)
{
    return SSL_pending((SSL *) handle);
}

/* ---- test ---- */

#define EXPECTED_LINES 8
#define LONG_LEN 200

static int failures = 0;

static void check(int cond, const char *what)
{
    printf("%s: %s\n", cond ? "ok" : "FAIL", what);
    if (!cond)
        failures++;
}

static int tcp_connect(const char *host, int port)
{
    struct sockaddr_in sa;
    int fd = socket(AF_INET, SOCK_STREAM, 0);

    if (fd < 0)
        return -1;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons((unsigned short) port);
    if (inet_pton(AF_INET, host, &sa.sin_addr) != 1) {
        struct hostent *he = gethostbyname(host);
        if (!he) {
            close(fd);
            return -1;
        }
        memcpy(&sa.sin_addr, he->h_addr_list[0], sizeof(sa.sin_addr));
    }
    if (connect(fd, (struct sockaddr *) &sa, sizeof(sa))) {
        close(fd);
        return -1;
    }
    return fd;
}

int main(int argc, char **argv)
{
    const char *host = (argc > 1) ? argv[1] : "127.0.0.1";
    int port = (argc > 2) ? atoi(argv[2]) : 9443;
    char longline[LONG_LEN + 1];
    char expected_echo[LONG_LEN + 8];
    char buf[WS_MAX_MESSAGE + 1];
    WebSocket *ws;
    SSL_CTX *ctx;
    SSL *ssl;
    int fd;
    int n;
    int got_reassembled = 0, got_long_echo = 0;

    alarm(20); /* safety net: never hang forever */

    fd = tcp_connect(host, port);
    if (fd < 0) {
        fprintf(stderr, "wss-test: cannot connect to %s:%d\n", host, port);
        return 2;
    }

    ctx = SSL_CTX_new(TLS_client_method());
    if (!ctx) {
        fprintf(stderr, "wss-test: SSL_CTX_new failed\n");
        return 2;
    }
    SSL_CTX_set_verify(ctx, SSL_VERIFY_NONE, NULL); /* self-signed cert */
    ssl = SSL_new(ctx);
    SSL_set_fd(ssl, fd);
    if (SSL_connect(ssl) <= 0) {
        fprintf(stderr, "wss-test: TLS handshake failed\n");
        SSL_free(ssl);
        SSL_CTX_free(ctx);
        close(fd);
        return 2;
    }
    printf("wss-test: TLS %s established\n", SSL_get_version(ssl));

    /* Attach the TLS transport, then handshake: this is exactly the
       wss:// sequence used by server.c (upgrade first, hooks second,
       ws_client_handshake() last). */
    ws = ws_new(fd);
    ws_set_ssl(ws, ssl, tls_read, tls_write, tls_pending);
    if (ws_client_handshake(ws, host, port)) {
        fprintf(stderr, "wss-test: handshake failed\n");
        SSL_shutdown(ssl);
        SSL_free(ssl);
        SSL_CTX_free(ctx);
        return 1;
    }
    check(ws->state == WS_STATE_OPEN, "handshake reached OPEN state over TLS");

    /* send four lines: two normal, one PING, one exercising 16-bit
       frame length (200 bytes > 125) */
    memset(longline, 'x', LONG_LEN);
    longline[LONG_LEN] = '\0';
    memcpy(longline, "LONG:", 5);
    snprintf(expected_echo, sizeof(expected_echo), ":%s", longline);

    check(ws_send_line(ws, "NICK wstest") == 0, "send NICK over TLS");
    check(ws_send_line(ws, "USER wstest 0 * :wstest") == 0, "send USER over TLS");
    check(ws_send_line(ws, "PING hello") == 0, "send PING over TLS");
    check(ws_send_line(ws, longline) == 0, "send 200-byte line over TLS");

    /* read everything the server sends: 3 initial + 1 fragmented +
       4 echoes = 8 lines */
    n = 0;
    while (n < EXPECTED_LINES) {
        ssize_t r = ws_read_line(ws, buf, sizeof(buf));
        if (r == 0) {
            printf("wss-test: EOF after %d lines\n", n);
            break;
        }
        if (r < 0) {
            printf("wss-test: read error\n");
            failures++;
            break;
        }
        n++;
        printf("wss-test: line %d (%zd bytes): %.70s%s\n", n, r, buf,
               r > 70 ? "..." : "");
        if (strcmp(buf, ":test.server 376 wstest :End ofMOTD") == 0)
            got_reassembled = 1;
        if (strcmp(buf, expected_echo) == 0)
            got_long_echo = 1;
    }

    check(n == EXPECTED_LINES, "received all 8 expected lines over TLS");
    check(got_reassembled, "fragmented message reassembled correctly");
    check(got_long_echo, "200-byte line echoed back intact (16-bit length)");

    ws_close(ws);          /* close frame via ssl_write() */
    SSL_shutdown(ssl);     /* TLS close notify while the fd is still open */
    SSL_free(ssl);
    SSL_CTX_free(ctx);
    close(fd);
    ws_free(ws);

    printf(failures ? "wss-test: FAIL (%d)\n" : "wss-test: PASS\n", failures);
    return failures ? 1 : 0;
}