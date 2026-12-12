/*
 * ws-test.c — standalone test harness for the ScrollZ WebSocket core
 * (Phase 1 of doc/websocket-plan.md).
 *
 * Compiles websocket.c + sha-1.c outside the ircII build by providing
 * stubs for the few ScrollZ helpers they use (new_malloc, new_realloc,
 * new_free, say). Connects to tools/ws-test-server.py, performs the
 * handshake, exchanges lines and verifies framing/reassembly.
 *
 * Build:
 *   gcc -std=gnu17 -Wall -Iinclude -DHAVE_CONFIG_H -o /tmp/ws-test \
 *       tools/ws-test.c source/websocket.c source/sha-1.c
 * Run:
 *   /tmp/ws-test 127.0.0.1 9001
 *
 * With the "hardening" flag (against ws-test-server.py --hardening),
 * four adversarial scenarios run after the basic one:
 *   1. non-minimal 64-bit length frame   -> must be rejected
 *   2. 64-bit frame declaring 4 GiB      -> must be rejected from the
 *                                          header, without buffering
 *   3. fragmented message > WS_MAX_MESSAGE -> must be rejected
 *   4. CLOSE frame mid-message           -> partial message dropped,
 *                                          close echoed, clean EOF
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

#include "websocket.h"

/* ---- stubs for ScrollZ helpers (signatures match ircaux.h) ---- */

char *new_malloc(size_t n)
{
    char *p = malloc(n);
    if (!p) {
        fprintf(stderr, "ws-test: out of memory\n");
        exit(1);
    }
    return p;
}

char *new_realloc(char *p, size_t n)
{
    char *np = realloc(p, n);
    if (!np) {
        fprintf(stderr, "ws-test: out of memory\n");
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

/* One Phase 5 hardening scenario on a fresh connection: the server
   performs the handshake and then throws its adversarial frames at
   us; we check how ws_read_line() reacted. */
static void hardening_case(const char *host, int port, int scenario)
{
    char buf[WS_MAX_MESSAGE + 1];
    WebSocket *ws;
    ssize_t r;
    int fd;

    fd = tcp_connect(host, port);
    if (fd < 0) {
        fprintf(stderr, "ws-test: scenario %d: cannot connect\n", scenario);
        failures++;
        return;
    }
    ws = ws_new(fd);
    if (ws_client_handshake(ws, host, port)) {
        fprintf(stderr, "ws-test: scenario %d: handshake failed\n", scenario);
        ws_free(ws);
        failures++;
        return;
    }
    /* The adversarial frames are already in flight; one read call
       must surface the reaction (error, or clean EOF for close). */
    r = ws_read_line(ws, buf, sizeof(buf));
    switch (scenario) {
    case 1: /* non-minimal 64-bit length frame */
        check(r == -1, "non-minimal 64-bit length frame rejected");
        break;
    case 2: /* 64-bit length declaring 4 GiB, payload truncated */
        check(r == -1, "oversized 64-bit length frame rejected "
              "(without waiting for the payload)");
        break;
    case 3: /* fragmented message exceeding WS_MAX_MESSAGE */
        check(r == -1, "oversized fragmented message rejected");
        break;
    case 4: /* CLOSE frame mid-message */
        check(r == 0, "close mid-message: partial dropped, clean EOF "
              "(server checks the close echo)");
        break;
    }
    ws_close_fd(ws);
    ws_free(ws);
}

int main(int argc, char **argv)
{
    const char *host = (argc > 1) ? argv[1] : "127.0.0.1";
    int port = (argc > 2) ? atoi(argv[2]) : 9001;
    int hardening = (argc > 3 && strcmp(argv[3], "hardening") == 0);
    char longline[LONG_LEN + 1];
    char expected_echo[LONG_LEN + 8];
    char buf[WS_MAX_MESSAGE + 1];
    WebSocket *ws;
    int fd;
    int n;
    int got_reassembled = 0, got_long_echo = 0;

    alarm(hardening ? 90 : 20); /* safety net: never hang forever */

    fd = tcp_connect(host, port);
    if (fd < 0) {
        fprintf(stderr, "ws-test: cannot connect to %s:%d\n", host, port);
        return 2;
    }

    ws = ws_new(fd);
    if (ws_client_handshake(ws, host, port)) {
        fprintf(stderr, "ws-test: handshake failed\n");
        return 1;
    }
    check(ws->state == WS_STATE_OPEN, "handshake reached OPEN state");

    /* send four lines: two normal, one PING, one exercising 16-bit
       frame length (200 bytes > 125) */
    memset(longline, 'x', LONG_LEN);
    longline[LONG_LEN] = '\0';
    memcpy(longline, "LONG:", 5);
    snprintf(expected_echo, sizeof(expected_echo), ":%s", longline);

    check(ws_send_line(ws, "NICK wstest") == 0, "send NICK");
    check(ws_send_line(ws, "USER wstest 0 * :wstest") == 0, "send USER");
    check(ws_send_line(ws, "PING hello") == 0, "send PING");
    check(ws_send_line(ws, longline) == 0, "send 200-byte line");

    /* read everything the server sends: 3 initial + 1 fragmented +
       4 echoes = 8 lines */
    n = 0;
    while (n < EXPECTED_LINES) {
        ssize_t r = ws_read_line(ws, buf, sizeof(buf));
        if (r == 0) {
            printf("ws-test: EOF after %d lines\n", n);
            break;
        }
        if (r < 0) {
            printf("ws-test: read error\n");
            failures++;
            break;
        }
        n++;
        printf("ws-test: line %d (%zd bytes): %.70s%s\n", n, r, buf,
               r > 70 ? "..." : "");
        if (strcmp(buf, ":test.server 376 wstest :End ofMOTD") == 0)
            got_reassembled = 1;
        if (strcmp(buf, expected_echo) == 0)
            got_long_echo = 1;
    }

    check(n == EXPECTED_LINES, "received all 8 expected lines");
    check(got_reassembled, "fragmented message reassembled correctly");
    check(got_long_echo, "200-byte line echoed back intact (16-bit length)");

    ws_close_fd(ws);
    ws_free(ws);

    if (hardening) {
        int s;

        for (s = 1; s <= 4; s++)
            hardening_case(host, port, s);
    }

    printf(failures ? "ws-test: FAIL (%d)\n" : "ws-test: PASS\n", failures);
    return failures ? 1 : 0;
}
