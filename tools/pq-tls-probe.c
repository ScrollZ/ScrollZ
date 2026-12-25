/*
 * pq-tls-probe.c - hybrid post-quantum key exchange probe.
 *
 * Two modes, used by tools/pq-tls-test.py:
 *
 *   client <port>
 *       Connect to a TLS server using EXACTLY the OpenSSL setup that
 *       ScrollZ's login_to_server() uses (source/server.c):
 *       TLS_client_method(), minimum TLS 1.2, SSL_VERIFY_NONE with
 *       manual certificate checking, no cipher list, no group list.
 *       Then report the negotiated key-exchange group.  This makes the
 *       probe's results reflect what the real client negotiates.
 *
 *   server <port> <cert> <key> [min_ver] [max_ver]
 *       One-shot TLS server (min_ver/max_ver are "1.2"/"1.3", optional).
 *       Accepts one connection, completes the handshake, reports the
 *       group it accepted, then exits.  Prints "READY" once listening,
 *       so the driver can synchronise.
 *
 * Output (both modes), one KEY=value per line:
 *   OPENSSL=       library version (client mode only)
 *   ROLE=          client or server
 *   VERSION=       negotiated TLS version
 *   CIPHER=        negotiated cipher suite
 *   GROUP-NID=     SSL_get_negotiated_group() value
 *   GROUP=         group name (SSL_group_to_name()), e.g. X25519MLKEM768
 *   TMPKEY=        peer ephemeral key group, or id/bits when unnamed
 *   RESULT=        OK or HANDSHAKE-FAILED / SETUP-ERROR
 *
 * Exit status: 0 = handshake completed, 1 = handshake failed,
 *              2 = setup error (listen/load cert/...).
 *
 * API notes (OpenSSL 3.x):
 * - SSL_get_curve() was removed in OpenSSL 3.0; the negotiated group is
 *   reported via SSL_get_negotiated_group() + SSL_group_to_name().
 * - The NIDs of the hybrid ML-KEM groups (e.g. X25519MLKEM768) are
 *   dynamically allocated, so OBJ_nid2ln() does not resolve them -
 *   SSL_group_to_name() must be used.
 * - On TLS 1.2, SSL_get_negotiated_group() reports the ECDH group used
 *   for the ephemeral key (e.g. x25519); ML-KEM is TLS 1.3-only.
 *
 * Build (OpenSSL >= 1.1.1; the PQ groups themselves need OpenSSL >= 3.5):
 *   gcc -std=gnu17 -Wall -o /tmp/pq-tls-probe tools/pq-tls-probe.c -lssl -lcrypto
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <openssl/ssl.h>
#include <openssl/err.h>
#include <openssl/evp.h>

static int tcp_listen(int port)
{
    struct sockaddr_in sa;
    int fd, on = 1;

    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sa.sin_port = htons(port);
    if (bind(fd, (struct sockaddr *)&sa, sizeof(sa))) {
        close(fd);
        return -1;
    }
    if (listen(fd, 1)) {
        close(fd);
        return -1;
    }
    return fd;
}

static int tcp_connect(int port)
{
    struct sockaddr_in sa;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(fd, (struct sockaddr *)&sa, sizeof(sa))) {
        close(fd);
        return -1;
    }
    return fd;
}

static int parse_version(const char *s)
{
    if (!strcmp(s, "1.2"))
        return TLS1_2_VERSION;
    if (!strcmp(s, "1.3"))
        return TLS1_3_VERSION;
    fprintf(stderr, "bad version '%s' (use 1.2 or 1.3)\n", s);
    return -1;
}

/* Report the negotiated key exchange of a completed handshake. */
static void report(const char *role, SSL *ssl)
{
    int nid = SSL_get_negotiated_group(ssl);
    const char *gname = SSL_group_to_name(ssl, nid);
    EVP_PKEY *pk = NULL;
    char gbuf[80];

    printf("ROLE=%s\n", role);
    printf("VERSION=%s\n", SSL_get_version(ssl));
    printf("CIPHER=%s\n", SSL_get_cipher(ssl));
    printf("GROUP-NID=%d\n", nid);
    printf("GROUP=%s\n", gname ? gname : "(unknown)");
    if (SSL_get_peer_tmp_key(ssl, &pk) == 1 && pk) {
        if (EVP_PKEY_get_group_name(pk, gbuf, sizeof(gbuf), NULL) > 0)
            printf("TMPKEY=%s\n", gbuf);
        else
            printf("TMPKEY=id:%d bits:%d\n", EVP_PKEY_id(pk), EVP_PKEY_bits(pk));
        EVP_PKEY_free(pk);
    }
    printf("RESULT=OK\n");
    fflush(stdout);
}

static int run_client(int port)
{
    /* Same setup as ScrollZ login_to_server() (source/server.c):
     * TLS_client_method(), min TLS 1.2, no cipher list, no group list,
     * verification left to the manual cert checks (SSL_VERIFY_NONE). */
    SSL_CTX *ctx;
    SSL *ssl;
    int fd, ret = 1;

    printf("OPENSSL=%s\n", OpenSSL_version(OPENSSL_VERSION));
    fd = tcp_connect(port);
    if (fd < 0) {
        printf("RESULT=SETUP-ERROR\n");
        return 2;
    }
    ctx = SSL_CTX_new(TLS_client_method());
    if (!ctx) {
        printf("RESULT=SETUP-ERROR\n");
        close(fd);
        return 2;
    }
    SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION);
    SSL_CTX_set_verify(ctx, SSL_VERIFY_NONE, NULL);
    SSL_CTX_set_default_verify_paths(ctx);
    ssl = SSL_new(ctx);
    if (!ssl) {
        printf("RESULT=SETUP-ERROR\n");
        SSL_CTX_free(ctx);
        close(fd);
        return 2;
    }
    SSL_set_fd(ssl, fd);
    if (SSL_connect(ssl) <= 0) {
        printf("RESULT=HANDSHAKE-FAILED\n");
        fprintf(stderr, "SSL_connect: %s\n",
                ERR_error_string(ERR_get_error(), NULL));
        ret = 1;
    } else {
        report("client", ssl);
        ret = 0;
    }
    SSL_shutdown(ssl);
    SSL_free(ssl);
    SSL_CTX_free(ctx);
    close(fd);
    return ret;
}

static int run_server(int port, const char *certfile, const char *keyfile,
                      int min_ver, int max_ver)
{
    SSL_CTX *ctx;
    SSL *ssl;
    int lfd, fd, ret = 1;

    ctx = SSL_CTX_new(TLS_server_method());
    if (!ctx) {
        fprintf(stderr, "SSL_CTX_new failed\n");
        return 2;
    }
    if (min_ver > 0)
        SSL_CTX_set_min_proto_version(ctx, min_ver);
    if (max_ver > 0)
        SSL_CTX_set_max_proto_version(ctx, max_ver);
    if (SSL_CTX_use_certificate_chain_file(ctx, certfile) != 1 ||
        SSL_CTX_use_PrivateKey_file(ctx, keyfile, SSL_FILETYPE_PEM) != 1) {
        fprintf(stderr, "cannot load %s/%s: %s\n", certfile, keyfile,
                ERR_error_string(ERR_get_error(), NULL));
        SSL_CTX_free(ctx);
        return 2;
    }
    lfd = tcp_listen(port);
    if (lfd < 0) {
        fprintf(stderr, "listen on %d failed: %s\n", port, strerror(errno));
        SSL_CTX_free(ctx);
        return 2;
    }
    printf("READY port=%d\n", port);
    fflush(stdout);
    fd = accept(lfd, NULL, NULL);
    close(lfd);
    if (fd < 0) {
        fprintf(stderr, "accept failed: %s\n", strerror(errno));
        SSL_CTX_free(ctx);
        return 2;
    }
    ssl = SSL_new(ctx);
    SSL_set_fd(ssl, fd);
    if (SSL_accept(ssl) <= 0) {
        printf("RESULT=HANDSHAKE-FAILED\n");
        fprintf(stderr, "SSL_accept: %s\n",
                ERR_error_string(ERR_get_error(), NULL));
        ret = 1;
    } else {
        report("server", ssl);
        ret = 0;
    }
    SSL_shutdown(ssl);
    SSL_free(ssl);
    SSL_CTX_free(ctx);
    close(fd);
    return ret;
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr,
            "usage:\n"
            "  %s client <port>\n"
            "  %s server <port> <cert> <key> [min_ver] [max_ver]\n",
            argv[0], argv[0]);
        return 2;
    }
    /* Safety net so a stuck peer cannot hang the test run. */
    alarm(30);
    /* The peer may close before TLS 1.3 session tickets are written. */
    signal(SIGPIPE, SIG_IGN);
    if (!strcmp(argv[1], "client")) {
        if (argc != 3)
            return 2;
        return run_client(atoi(argv[2]));
    }
    if (!strcmp(argv[1], "server")) {
        int min_ver = -1, max_ver = -1;
        if (argc != 5 && argc != 7)
            return 2;
        if (argc == 7) {
            min_ver = parse_version(argv[5]);
            max_ver = parse_version(argv[6]);
            if (min_ver < 0 || max_ver < 0)
                return 2;
        }
        return run_server(atoi(argv[2]), argv[3], argv[4], min_ver, max_ver);
    }
    fprintf(stderr, "unknown mode '%s'\n", argv[1]);
    return 2;
}