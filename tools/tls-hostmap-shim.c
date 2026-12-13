/*
 * tls-hostmap-shim.c - test-only LD_PRELOAD shim for
 * tools/tls-cert-check-test.py (Chunk 7b certificate matrix).
 *
 * When the environment variable SZTEST_HOSTMAP is set, every hostname
 * that is not a numeric IP literal resolves to 127.0.0.1, so the TLS
 * certificate-verification matrix can exercise hostname matching with
 * names like "san-ok.test" while the test TLS server runs on the
 * loopback interface.  IP literals and "localhost" pass through to the
 * real resolver.  With SZTEST_HOSTMAP unset the shim is inert and
 * forwards everything to the real resolver.
 *
 * Build:
 *   gcc -shared -fPIC -o tls-hostmap-shim.so tls-hostmap-shim.c -ldl
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <netinet/in.h>
#include <arpa/inet.h>

static int
is_numeric_name(const char *name)
{
	struct in_addr v4;
	struct in6_addr v6;

	if (!name || !*name)
		return 1;
	if (inet_pton(AF_INET, name, &v4) == 1)
		return 1;
	if (inet_pton(AF_INET6, name, &v6) == 1)
		return 1;
	return 0;
}

static int
hostmap_active(void)
{
	return getenv("SZTEST_HOSTMAP") != NULL;
}

int
getaddrinfo(const char *nodename, const char *servname,
	    const struct addrinfo *hints, struct addrinfo **res)
{
	int (*real)(const char *, const char *, const struct addrinfo *,
		    struct addrinfo **);
	struct sockaddr_in *sa;
	struct addrinfo ai;

	real = (int (*)(const char *, const char *, const struct addrinfo *,
			struct addrinfo **)) dlsym(RTLD_NEXT, "getaddrinfo");
	if (!real)
		return EAI_SYSTEM;
	if (!hostmap_active() || is_numeric_name(nodename) ||
	    !strcmp(nodename, "localhost"))
		return real(nodename, servname, hints, res);

	memset(&ai, 0, sizeof(ai));
	ai.ai_family = AF_INET;
	ai.ai_socktype = hints ? hints->ai_socktype : SOCK_STREAM;
	ai.ai_protocol = (ai.ai_socktype == SOCK_DGRAM) ? IPPROTO_UDP
		: IPPROTO_TCP;
	sa = calloc(1, sizeof(*sa));
	if (!sa)
		return EAI_MEMORY;
	sa->sin_family = AF_INET;
	sa->sin_port = htons(servname ? (unsigned short) strtoul(servname, NULL, 10)
				      : 0);
	if (inet_pton(AF_INET, "127.0.0.1", &sa->sin_addr) != 1) {
		free(sa);
		return EAI_SYSTEM;
	}
	ai.ai_addrlen = sizeof(*sa);
	ai.ai_addr = (struct sockaddr *) sa;
	*res = malloc(sizeof(ai));
	if (!*res) {
		free(sa);
		return EAI_MEMORY;
	}
	**res = ai;
	return 0;
}

struct hostent *
gethostbyname(const char *name)
{
	struct hostent *(*real)(const char *);
	static struct hostent he;
	static struct in_addr addr;
	static char *list[2];

	real = (struct hostent *(*)(const char *))
		dlsym(RTLD_NEXT, "gethostbyname");
	if (!real) {
		h_errno = HOST_NOT_FOUND;
		return NULL;
	}
	if (!hostmap_active() || is_numeric_name(name) ||
	    !strcmp(name, "localhost"))
		return real(name);

	memset(&he, 0, sizeof(he));
	he.h_name = (char *) name;
	he.h_addrtype = AF_INET;
	he.h_length = sizeof(struct in_addr);
	if (inet_pton(AF_INET, "127.0.0.1", &addr) != 1) {
		h_errno = HOST_NOT_FOUND;
		return NULL;
	}
	list[0] = (char *) &addr;
	list[1] = NULL;
	he.h_addr_list = list;
	return &he;
}