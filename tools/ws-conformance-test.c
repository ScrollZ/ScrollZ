/*
 * ws-conformance-test.c — client-side harness for tools/ws-conformance-test.py.
 *
 * Builds against websocket.c + sha-1.c with stubs for the few ScrollZ
 * helpers they use (same approach as ws-test.c) and performs one action
 * against the fake server of the Python driver, printing a single
 * machine-readable result line:
 *
 *   hs   <host> <port> <path>   handshake only      -> "HS rc=<rc>"
 *   read <host> <port>          handshake + one ws_read_line()
 *                               -> "READ r=<r> state=<state> line=<text>"
 *   send <host> <port>          handshake + send a Latin-1 line, then wait
 *                               for the server to close -> "SEND done"
 *
 * Build:
 *   gcc -std=gnu17 -Wall -Iinclude -DHAVE_CONFIG_H -o /tmp/ws-conf \
 *       tools/ws-conformance-test.c source/websocket.c source/sha-1.c
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#include "websocket.h"

char *new_malloc(size_t n)
{
    char *p = malloc(n);

    if (!p)
        exit(1);
    return p;
}

char *new_realloc(char *p, size_t n)
{
    char *np = realloc(p, n);

    if (!np)
        exit(1);
    return np;
}

void new_free(void *iptr)
{
    void **ptr = (void **) iptr;

    free(*ptr);
    *ptr = NULL;
}

void *say(const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    fprintf(stderr, "say: ");
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    return NULL;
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
    if (inet_pton(AF_INET, host, &sa.sin_addr) != 1 ||
        connect(fd, (struct sockaddr *) &sa, sizeof(sa))) {
        close(fd);
        return -1;
    }
    return fd;
}

int main(int argc, char **argv)
{
    const char *mode, *host, *path = "/";
    int port, fd;
    WebSocket *ws;
    char buf[WS_MAX_MESSAGE + 1];

    if (argc < 4) {
        fprintf(stderr, "usage: %s hs|read|send host port [path]\n", argv[0]);
        return 2;
    }
    mode = argv[1];
    host = argv[2];
    port = atoi(argv[3]);
    if (argc > 4)
        path = argv[4];

    fd = tcp_connect(host, port);
    if (fd < 0) {
        printf("CONNECT failed\n");
        return 2;
    }
    ws = ws_new(fd);

    if (!strcmp(mode, "hs")) {
        printf("HS rc=%d\n", ws_client_handshake(ws, host, port, path));
    } else if (!strcmp(mode, "read")) {
        ssize_t r;

        if (ws_client_handshake(ws, host, port, path)) {
            printf("READ handshake-failed\n");
            return 1;
        }
        r = ws_read_line(ws, buf, sizeof(buf));
        printf("READ r=%zd state=%d line=%s\n", r, (int) ws->state,
               r > 0 ? buf : "");
    } else if (!strcmp(mode, "send")) {
        ssize_t r;

        if (ws_client_handshake(ws, host, port, path)) {
            printf("SEND handshake-failed\n");
            return 1;
        }
        ws_send_line(ws, "PRIVMSG #c :caf\xe9");
        r = ws_read_line(ws, buf, sizeof(buf));    /* until the server closes */
        printf("SEND done r=%zd\n", r);
    } else {
        return 2;
    }
    fflush(stdout);
    ws_close_fd(ws);
    ws_free(ws);
    return 0;
}
