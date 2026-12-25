/*
 * sasl.c: IRCv3 SASL authentication (client side) for ScrollZ.
 *
 * Implements the "sasl" capability of IRCv3 (SASL 3.1 / 3.2,
 * https://ircv3.net/specs/extensions/sasl-3.2) on top of "CAP LS 302" /
 * "CAP REQ" / "CAP END" negotiation, with the mechanisms
 *
 *	PLAIN (RFC 4616)                       -- TLS connections only
 *	EXTERNAL (RFC 4422)                    -- TLS connections only
 *	SCRAM-SHA-1 / -SHA-256 / -SHA-512 (RFC 5802, RFC 7677)
 *
 * Not implemented: channel binding (SCRAM-*-PLUS) and SASLprep (RFC 4013 /
 * RFC 7613); credentials are sent as UTF-8 exactly as typed.
 *
 * Flow: sasl_start() (called from server.c instead of the immediate
 * PASS/NICK/USER burst) sends "CAP LS 302" and arms a timeout timer.  The
 * server's CAP, AUTHENTICATE and 900-908 (and 421 for CAP) messages are
 * routed here by irc2_parse_server() in parse.c.  Whatever happens
 * (success, failure, refusal, NAK, no sasl capability, no CAP support,
 * timeout) sasl_conclude() is the single exit: it wipes the context, sends
 * "CAP END" (not after a 421, the server does not know CAP) and then the
 * normal PASS/NICK/USER registration, exactly once.
 *
 * Distributed under the same BSD-style terms as the rest of ScrollZ.
 */

#include "irc.h"
#include "server.h"
#include "sasl.h"
#include "ircaux.h"
#include "vars.h"
#include "output.h"
#include "edit.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <fcntl.h>
#include <unistd.h>

/**************************** PATCHED by Flier ******************************/

#define SASL_MAX_LS_LINES	64	/* CAP LS continuation lines */
#define SASL_MAX_MECHLIST	1024	/* length of a "sasl=" value we keep */
#define SASL_NONCE_BYTES	24	/* random bytes (48 hex chars) */
#define SASL_MAX_TIMEOUT	600
#define SASL_MAXPARA		15	/* as MAXPARA in parse.c */

extern	void	timercmd _((char *, char *, char *));

typedef struct
{
	const char	*name;
	int		id;
	int		needs_pw;	/* needs a non-empty SASL_PASSWORD */
	int		needs_tls;	/* refused on unencrypted connections */
	int		hash;		/* SASLC_*, SCRAM only, else -1 */
} SaslMech;

/* Default preference order for selection is the user's list order. */
static const SaslMech sasl_mechs[] =
{
	{ "SCRAM-SHA-512", SASL_MECH_SCRAM_SHA512, 1, 0, SASLC_SHA512 },
	{ "SCRAM-SHA-256", SASL_MECH_SCRAM_SHA256, 1, 0, SASLC_SHA256 },
	{ "SCRAM-SHA-1",   SASL_MECH_SCRAM_SHA1,   1, 0, SASLC_SHA1 },
	{ "PLAIN",         SASL_MECH_PLAIN,        1, 1, -1 },
	{ "EXTERNAL",      SASL_MECH_EXTERNAL,     0, 1, -1 }
};
#define SASL_NMECHS	(sizeof(sasl_mechs) / sizeof(sasl_mechs[0]))

static unsigned long	sasl_next_id = 0;

static void	sasl_timeout_cb _((char *));

/* ------------------------------------------------------------------ */
/* Small helpers                                                      */
/* ------------------------------------------------------------------ */

/* printf into a new_malloc()ed buffer of exactly the right size. */
static char *
sasl_asprintf(const char *fmt, ...)
{
	va_list	ap,
		ap2;
	int	n;
	char	*out;

	va_start(ap, fmt);
	va_copy(ap2, ap);
	n = vsnprintf((char *) 0, 0, fmt, ap);
	va_end(ap);
	if (n < 0)
		n = 0;
	out = new_malloc((size_t) n + 1);
	if (n > 0)
		vsnprintf(out, (size_t) n + 1, fmt, ap2);
	else
		*out = '\0';
	va_end(ap2);
	return out;
}

/* Wipe and free a string. */
static void
sasl_free_str(char **p)
{
	if (*p)
	{
		saslc_wipe(*p, strlen(*p));
		new_free(p);
	}
}

/* Copy server supplied text for display: control characters become '?'. */
static void
sasl_clean(char *dst, size_t size, const char *src)
{
	size_t	i = 0;

	if (!src)
		src = "";
	for (; *src && i + 1 < size; src++)
		dst[i++] = ((unsigned char) *src < 0x20 || *src == 0x7f) ?
			'?' : *src;
	dst[i] = '\0';
}

/* i'th entry of an ArgList, NULL if it, or any entry before it, is NULL. */
static char *
sasl_arg(char **args, int i)
{
	int	j;

	if (!args)
		return (char *) 0;
	for (j = 0; j <= i; j++)
		if (!args[j])
			return (char *) 0;
	return args[i];
}

/* Last non-NULL entry of an ArgList (the human readable text), or NULL. */
static char *
sasl_lastarg(char **args)
{
	int	i;

	if (!args)
		return (char *) 0;
	for (i = 0; args[i] && i < SASL_MAXPARA; i++)
		;
	return i ? args[i - 1] : (char *) 0;
}

/* Next space separated token of *p; NULL at the end. */
static const char *
sasl_token(const char **p, size_t *len)
{
	const char	*s = *p,
			*e;

	while (*s == ' ')
		s++;
	if (!*s)
	{
		*p = s;
		return (const char *) 0;
	}
	for (e = s; *e && *e != ' '; e++)
		;
	*len = (size_t) (e - s);
	*p = e;
	return s;
}

/* Is name one of the comma separated entries of list (case-insensitive)? */
static int
sasl_list_has(const char *list, const char *name)
{
	size_t		nlen = strlen(name),
			len;
	const char	*e;

	if (!list)
		return 0;
	while (*list)
	{
		e = strchr(list, ',');
		len = e ? (size_t) (e - list) : strlen(list);
		if (len == nlen && !strncasecmp(list, name, len))
			return 1;
		if (!e)
			break;
		list = e + 1;
	}
	return 0;
}

static const SaslMech *
sasl_mech_by_name(const char *s, size_t len)
{
	size_t	i;

	for (i = 0; i < SASL_NMECHS; i++)
		if (strlen(sasl_mechs[i].name) == len &&
		    !strncasecmp(sasl_mechs[i].name, s, len))
			return &sasl_mechs[i];
	return (const SaslMech *) 0;
}

static const SaslMech *
sasl_mech_by_id(int id)
{
	size_t	i;

	for (i = 0; i < SASL_NMECHS; i++)
		if (sasl_mechs[i].id == id)
			return &sasl_mechs[i];
	return (const SaslMech *) 0;
}

static int
sasl_is_scram(int mech)
{
	return mech == SASL_MECH_SCRAM_SHA1 || mech == SASL_MECH_SCRAM_SHA256 ||
	       mech == SASL_MECH_SCRAM_SHA512;
}

/* Is the connection to this server encrypted with TLS (also for wss://)? */
static int
sasl_is_tls(int server)
{
#if defined(HAVE_SSL)
	return server_list[server].enable_ssl && server_list[server].session;
#elif defined(HAVE_OPENSSL)
	return server_list[server].enable_ssl && server_list[server].ssl_fd;
#else
	(void) server;
	return 0;
#endif
}

/* Send one line to a specific server (send_to_server() uses from_server). */
static void
sasl_send(int server, const char *line)
{
	int	old = from_server;

	from_server = server;
	send_to_server("%s", line);
	from_server = old;
}

/* Hex encoded random nonce from the kernel; 0 on success. */
static int
sasl_make_nonce(char *out)
{
	static const char	hex[] = "0123456789abcdef";
	unsigned char		rnd[SASL_NONCE_BYTES];
	size_t			got = 0;
	ssize_t			n;
	int			fd,
				i;

	if ((fd = open("/dev/urandom", O_RDONLY)) < 0)
		return -1;
	while (got < sizeof(rnd))
	{
		n = read(fd, rnd + got, sizeof(rnd) - got);
		if (n <= 0)
		{
			close(fd);
			return -1;
		}
		got += (size_t) n;
	}
	close(fd);
	for (i = 0; i < SASL_NONCE_BYTES; i++)
	{
		out[2 * i] = hex[rnd[i] >> 4];
		out[2 * i + 1] = hex[rnd[i] & 15];
	}
	out[2 * SASL_NONCE_BYTES] = '\0';
	saslc_wipe(rnd, sizeof(rnd));
	return 0;
}

/* RFC 5802: '=' -> "=3D", ',' -> "=2C". */
static char *
sasl_scram_escape(const char *s)
{
	size_t		n = 0;
	const char	*p;
	char		*out,
			*q;

	for (p = s; *p; p++)
		n += (*p == '=' || *p == ',') ? 3 : 1;
	out = new_malloc(n + 1);
	for (q = out, p = s; *p; p++)
	{
		if (*p == '=')
		{
			memcpy(q, "=3D", 3);
			q += 3;
		}
		else if (*p == ',')
		{
			memcpy(q, "=2C", 3);
			q += 3;
		}
		else
			*q++ = *p;
	}
	*q = '\0';
	return out;
}

/*
 * Strict base64 decode into a new_malloc()ed buffer which is also NUL
 * terminated; NULL if the input is not valid.
 */
static unsigned char *
sasl_b64_alloc(const char *in, size_t inlen, size_t *outlen)
{
	unsigned char	*out = (unsigned char *) new_malloc(inlen / 4 * 3 + 1);

	if (saslc_b64_decode(in, inlen, out, outlen))
	{
		new_free(&out);
		return (unsigned char *) 0;
	}
	out[*outlen] = '\0';
	return out;
}

/* ------------------------------------------------------------------ */
/* Timeout timer                                                      */
/* ------------------------------------------------------------------ */

static void
sasl_timer_start(int server, SaslCtx *ctx)
{
	char	buf[96];
	int	secs = get_int_var(SASL_TIMEOUT_VAR),
		old = from_server;

	if (secs < 1)
		secs = SASL_DEFAULT_TIMEOUT;
	if (secs > SASL_MAX_TIMEOUT)
		secs = SASL_MAX_TIMEOUT;
	snprintf(buf, sizeof(buf), "-INV %d sasl %d %lu", secs, server,
		 ctx->id);
	from_server = server;
	timercmd("FTIMER", buf, (char *) sasl_timeout_cb);
	from_server = old;
}

/* Remove any pending SASL timer of this server. */
static void
sasl_timer_cancel(int server)
{
	TimerList	**pp = &PendingTimers,
			*t;
	char		prefix[32];
	size_t		len;

	snprintf(prefix, sizeof(prefix), "sasl %d ", server);
	len = strlen(prefix);
	while ((t = *pp) != NULL)
	{
		if (t->func == sasl_timeout_cb && t->command &&
		    !strncmp(t->command, prefix, len))
		{
			*pp = t->next;
			new_free(&t->command);
			new_free(&t);
		}
		else
			pp = &t->next;
	}
}

/* ------------------------------------------------------------------ */
/* Context lifetime                                                   */
/* ------------------------------------------------------------------ */

void
sasl_free(int server)
{
	SaslCtx	*ctx;

	if (!server_list || server < 0 || server >= number_of_servers)
		return;
	ctx = server_list[server].sasl;
	if (ctx)
	{
		sasl_timer_cancel(server);
		sasl_free_str(&ctx->username);
		sasl_free_str(&ctx->password);
		sasl_free_str(&ctx->authzid);
		sasl_free_str(&ctx->server_mechs);
		sasl_free_str(&ctx->client_nonce);
		sasl_free_str(&ctx->gs2_header);
		sasl_free_str(&ctx->client_first_bare);
		if (ctx->inbuf)
		{
			saslc_wipe(ctx->inbuf, ctx->inlen);
			new_free(&ctx->inbuf);
		}
		saslc_wipe(ctx, sizeof(*ctx));
		new_free(&ctx);
		server_list[server].sasl = (struct SaslCtx *) 0;
	}
	server_list[server].sasl_state = SASL_OFF;
}

char *
sasl_state_name(int state)
{
	switch (state)
	{
	case SASL_OFF:		return "off";
	case SASL_CAP_LS:	return "cap-ls";
	case SASL_CAP_REQ:	return "cap-req";
	case SASL_AUTH:		return "auth";
	case SASL_DATA:		return "data";
	case SASL_DONE:		return "done";
	case SASL_FAILED:	return "failed";
	}
	return "unknown";
}

/* Is a negotiation active (context present) on this server? */
static int
sasl_active(int server)
{
	return server_list && server >= 0 && server < number_of_servers &&
	       server_list[server].sasl &&
	       server_list[server].sasl_state >= SASL_CAP_LS &&
	       server_list[server].sasl_state <= SASL_DATA;
}

/* The normal registration, sent exactly once per connection. */
static void
sasl_register(int server)
{
	int	old = from_server;

	from_server = server;
	if (server_list[server].password)
		send_to_server("PASS %s", server_list[server].password);
	send_to_server("NICK %s", server_list[server].nickname ?
		server_list[server].nickname : nickname);
	send_to_server("USER %s %s %s :%s", username,
		(send_umode && *send_umode) ? send_umode : hostname,
		server_list[server].name, realname);
	from_server = old;
}

/*
 * The only exit of a negotiation.  Aborts a running exchange if asked to,
 * frees (wipes) the context and cancels the timer, records the outcome,
 * sends CAP END (if cap_end) and does the normal registration.  The
 * context must not be used afterwards.
 */
static void
sasl_conclude(int server, int outcome, int abort_first, int cap_end)
{
	int	state;

	if (!server_list[server].sasl)
		return;
	state = server_list[server].sasl_state;
	if (abort_first && (state == SASL_AUTH || state == SASL_DATA))
		sasl_send(server, "AUTHENTICATE *");
	sasl_free(server);
	server_list[server].sasl_state = outcome;
	if (cap_end)
		sasl_send(server, "CAP END");
	sasl_register(server);
}

static void
sasl_abort(int server, const char *why)
{
	char	buf[256];

	sasl_clean(buf, sizeof(buf), why);
	say("SASL: %s, aborting authentication", buf);
	sasl_conclude(server, SASL_FAILED, 1, 1);
}

static void
sasl_timeout_cb(char *command)
{
	int		server;
	unsigned long	id;

	if (!command || sscanf(command, "sasl %d %lu", &server, &id) != 2)
		return;
	if (!sasl_active(server) || server_list[server].sasl->id != id)
		return;
	say("SASL: negotiation timed out, continuing without SASL");
	sasl_conclude(server, SASL_FAILED, 1, 1);
}

/* ------------------------------------------------------------------ */
/* Configuration                                                      */
/* ------------------------------------------------------------------ */

/*
 * Parse SASL_MECHANISM (separators: comma, space, tab) into ids.  Returns
 * 0 on success; -1 (with a message if verbose) on unknown names, -PLUS
 * variants, too many entries.  An empty value means PLAIN.
 */
static int
sasl_parse_prefs(const char *s, int *prefs, int *nprefs, int verbose)
{
	const char	*e;
	size_t		len;
	const SaslMech	*m;
	int		i,
			dup;

	*nprefs = 0;
	if (!s)
		s = "";
	for (;;)
	{
		while (*s == ',' || *s == ' ' || *s == '\t')
			s++;
		if (!*s)
			break;
		for (e = s; *e && *e != ',' && *e != ' ' && *e != '\t'; e++)
			;
		len = (size_t) (e - s);
		m = sasl_mech_by_name(s, len);
		if (!m)
		{
			if (verbose)
			{
				if (len > 5 && !strncasecmp(e - 5, "-PLUS", 5))
					say("SASL: %.*s: channel binding is not supported, use a non -PLUS mechanism",
					    (int) (len > 40 ? 40 : len), s);
				else
					say("SASL: unknown mechanism '%.*s' in SASL_MECHANISM (known: SCRAM-SHA-512, SCRAM-SHA-256, SCRAM-SHA-1, PLAIN, EXTERNAL)",
					    (int) (len > 40 ? 40 : len), s);
			}
			return -1;
		}
		for (dup = 0, i = 0; i < *nprefs; i++)
			if (prefs[i] == m->id)
				dup = 1;
		if (!dup)
		{
			if (*nprefs >= SASL_MAX_MECHS)
			{
				if (verbose)
					say("SASL: too many mechanisms in SASL_MECHANISM");
				return -1;
			}
			prefs[(*nprefs)++] = m->id;
		}
		s = e;
	}
	if (!*nprefs)
		prefs[(*nprefs)++] = SASL_MECH_PLAIN;
	return 0;
}

static int
sasl_bad_field(const char *name, const char *value, int verbose)
{
	if (!value)
		return 0;
	if (strlen(value) > SASL_MAX_FIELD)
	{
		if (verbose)
			say("SASL: %s is too long (maximum %d characters)",
			    name, SASL_MAX_FIELD);
		return 1;
	}
	if (strchr(value, '\r') || strchr(value, '\n'))
	{
		if (verbose)
			say("SASL: %s must not contain CR or LF", name);
		return 1;
	}
	return 0;
}

/*
 * Decide whether SASL can be attempted: the mechanism list must be valid,
 * the fields sane and at least one listed mechanism must have its
 * credentials (non-empty SASL_PASSWORD for PLAIN/SCRAM, none for
 * EXTERNAL).  When verbose, say why not -- but only if the user
 * configured anything SASL related at all.
 */
static int
sasl_check_config(int *prefs, int *nprefs, int verbose)
{
	char	*mechstr = get_string_var(SASL_MECHANISM_VAR),
		*user = get_string_var(SASL_USERNAME_VAR),
		*pw = get_string_var(SASL_PASSWORD_VAR),
		*az = get_string_var(SASL_AUTHZID_VAR);
	int	configured,
		i;

	configured = (user && *user) || (pw && *pw) || (az && *az) ||
		     (mechstr && *mechstr && strcasecmp(mechstr, "PLAIN"));
	if (!configured)
		verbose = 0;
	if (sasl_parse_prefs(mechstr, prefs, nprefs, verbose))
		return 0;
	if (sasl_bad_field("SASL_USERNAME", user, verbose) ||
	    sasl_bad_field("SASL_PASSWORD", pw, verbose) ||
	    sasl_bad_field("SASL_AUTHZID", az, verbose))
		return 0;
	for (i = 0; i < *nprefs; i++)
	{
		const SaslMech	*m = sasl_mech_by_id(prefs[i]);

		if (!m->needs_pw || (pw && *pw))
			return 1;
	}
	if (verbose)
		say("SASL: SASL_PASSWORD is not set, not using SASL");
	return 0;
}

int
sasl_configured(void)
{
	int	prefs[SASL_MAX_MECHS],
		n;

	return sasl_check_config(prefs, &n, 0);
}

/* ------------------------------------------------------------------ */
/* Sending AUTHENTICATE payloads                                      */
/* ------------------------------------------------------------------ */

/*
 * Base64 encode data and send it as 400 byte AUTHENTICATE chunks; an
 * empty payload, or one that ends exactly on a chunk boundary, is
 * terminated with "AUTHENTICATE +".
 */
static void
sasl_send_payload(int server, const unsigned char *data, size_t len)
{
	char	line[16 + SASL_CHUNK + 1];
	char	*b64;
	size_t	blen,
		off,
		n;

	blen = SASLC_B64_LEN(len);
	if (!blen)
	{
		sasl_send(server, "AUTHENTICATE +");
		return;
	}
	b64 = new_malloc(blen + 1);
	saslc_b64_encode(data, len, b64);
	for (off = 0; off < blen; off += n)
	{
		n = blen - off;
		if (n > SASL_CHUNK)
			n = SASL_CHUNK;
		snprintf(line, sizeof(line), "AUTHENTICATE %.*s", (int) n,
			 b64 + off);
		sasl_send(server, line);
	}
	if (blen % SASL_CHUNK == 0)
		sasl_send(server, "AUTHENTICATE +");
	saslc_wipe(line, sizeof(line));
	saslc_wipe(b64, blen);
	new_free(&b64);
}

/* ------------------------------------------------------------------ */
/* Mechanisms                                                         */
/* ------------------------------------------------------------------ */

/* PLAIN: authzid NUL authcid NUL passwd */
static void
sasl_plain_first(int server, SaslCtx *ctx)
{
	size_t		azlen = ctx->authzid ? strlen(ctx->authzid) : 0,
			ulen = strlen(ctx->username),
			plen = strlen(ctx->password),
			len = azlen + 1 + ulen + 1 + plen;
	unsigned char	*buf = (unsigned char *) new_malloc(len);

	if (azlen)
		memcpy(buf, ctx->authzid, azlen);
	buf[azlen] = '\0';
	memcpy(buf + azlen + 1, ctx->username, ulen);
	buf[azlen + 1 + ulen] = '\0';
	memcpy(buf + azlen + 2 + ulen, ctx->password, plen);
	sasl_send_payload(server, buf, len);
	saslc_wipe(buf, len);
	new_free(&buf);
}

/* SCRAM client-first-message; 0 on success. */
static int
sasl_scram_client_first(int server, SaslCtx *ctx)
{
	char	nonce[2 * SASL_NONCE_BYTES + 1];
	char	*esc,
		*escaz,
		*msg;

	if (sasl_make_nonce(nonce))
	{
		say("SASL: cannot get random data for the SCRAM nonce");
		return -1;
	}
	malloc_strcpy(&ctx->client_nonce, nonce);
	esc = sasl_scram_escape(ctx->username);
	if (ctx->authzid)
	{
		escaz = sasl_scram_escape(ctx->authzid);
		ctx->gs2_header = sasl_asprintf("n,a=%s,", escaz);
		sasl_free_str(&escaz);
	}
	else
		ctx->gs2_header = sasl_asprintf("n,,");
	ctx->client_first_bare = sasl_asprintf("n=%s,r=%s", esc, nonce);
	msg = sasl_asprintf("%s%s", ctx->gs2_header, ctx->client_first_bare);
	sasl_send_payload(server, (unsigned char *) msg, strlen(msg));
	ctx->scram_stage = 1;
	sasl_free_str(&esc);
	sasl_free_str(&msg);
	return 0;
}

/* Is c a character allowed in a SCRAM nonce (printable, no comma)? */
#define SASL_NONCE_CHAR(c)	((unsigned char) (c) >= 0x21 && \
				 (unsigned char) (c) <= 0x7e && (c) != ',')

/*
 * Process the server-first-message and send the client-final-message.
 * data is the base64 text from the server.  Returns 0 on success, -1 after
 * having said why not.
 */
static int
sasl_scram_server_first(int server, SaslCtx *ctx, const char *data)
{
	unsigned char	salted[SASLC_MAX_DIGEST],
			ckey[SASLC_MAX_DIGEST],
			stored[SASLC_MAX_DIGEST],
			csig[SASLC_MAX_DIGEST],
			skey[SASLC_MAX_DIGEST],
			proof[SASLC_MAX_DIGEST];
	char		b64proof[SASLC_B64_LEN(SASLC_MAX_DIGEST) + 1],
			errbuf[300];
	unsigned char	*sf = NULL,
			*salt = NULL;
	char		*gs2b64 = NULL,
			*cfwp = NULL,
			*authmsg = NULL,
			*final = NULL;
	const char	*err = NULL,
			*p,
			*end,
			*snonce;
	size_t		sflen = 0,
			saltlen = 0,
			snlen,
			cnlen,
			dlen = ctx->scram_dlen,
			n,
			i;
	unsigned long	iter = 0;
	int		ret = -1;

	sf = sasl_b64_alloc(data, strlen(data), &sflen);
	if (!sf || !sflen || strlen((char *) sf) != sflen)
	{
		err = "invalid server-first-message (bad base64)";
		goto out;
	}
	p = (const char *) sf;
	if (p[0] == 'm' && p[1] == '=')
	{
		err = "the server requires an unsupported SCRAM extension (m=)";
		goto out;
	}
	if (p[0] == 'e' && p[1] == '=')
	{
		char	clean[200];

		sasl_clean(clean, sizeof(clean), p + 2);
		snprintf(errbuf, sizeof(errbuf), "server error: %s", clean);
		err = errbuf;
		goto out;
	}

	/* r=<nonce> */
	if (strncmp(p, "r=", 2) || !(end = strchr(p + 2, ',')))
	{
		err = "malformed server-first-message (r= missing)";
		goto out;
	}
	snonce = p + 2;
	snlen = (size_t) (end - snonce);
	cnlen = strlen(ctx->client_nonce);
	if (snlen <= cnlen || snlen > SASL_MAX_NONCE ||
	    memcmp(snonce, ctx->client_nonce, cnlen))
	{
		err = "the server nonce does not extend the client nonce";
		goto out;
	}
	for (i = 0; i < snlen; i++)
		if (!SASL_NONCE_CHAR(snonce[i]))
		{
			err = "invalid character in the server nonce";
			goto out;
		}

	/* s=<salt> */
	p = end + 1;
	if (strncmp(p, "s=", 2) || !(end = strchr(p + 2, ',')))
	{
		err = "malformed server-first-message (s= missing)";
		goto out;
	}
	salt = sasl_b64_alloc(p + 2, (size_t) (end - (p + 2)), &saltlen);
	if (!salt || !saltlen || saltlen > SASL_MAX_SALT)
	{
		err = "invalid salt in server-first-message";
		goto out;
	}

	/* i=<iteration count>, up to the next attribute or the end */
	p = end + 1;
	if (strncmp(p, "i=", 2))
	{
		err = "malformed server-first-message (i= missing)";
		goto out;
	}
	p += 2;
	end = strchr(p, ',');
	n = end ? (size_t) (end - p) : strlen(p);
	if (!n || n > 10)
	{
		err = "invalid iteration count";
		goto out;
	}
	for (i = 0; i < n; i++)
	{
		if (p[i] < '0' || p[i] > '9')
		{
			err = "invalid iteration count";
			goto out;
		}
		iter = iter * 10 + (unsigned long) (p[i] - '0');
	}
	if (iter < SASL_MIN_ITER || iter > SASL_MAX_ITER)
	{
		snprintf(errbuf, sizeof(errbuf),
			 "iteration count %lu is outside the accepted range %d..%d",
			 iter, SASL_MIN_ITER, SASL_MAX_ITER);
		err = errbuf;
		goto out;
	}

	/* optional extensions: ALPHA "=" value, ignored; "m=" is refused */
	p = end ? end : p + n;
	while (*p == ',')
	{
		p++;
		if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z')) ||
		    p[1] != '=' || *p == 'm')
		{
			err = "malformed or unsupported attribute in server-first-message";
			goto out;
		}
		end = strchr(p, ',');
		p = end ? end : p + strlen(p);
	}
	if (*p)
	{
		err = "malformed server-first-message";
		goto out;
	}

	/* RFC 5802 section 3 */
	saslc_pbkdf2(ctx->scram_hash, (unsigned char *) ctx->password,
		     strlen(ctx->password), salt, saltlen, iter, salted);
	saslc_hmac(ctx->scram_hash, salted, dlen,
		   (const unsigned char *) "Client Key", 10, ckey);
	saslc_hash(ctx->scram_hash, ckey, dlen, stored);
	gs2b64 = new_malloc(SASLC_B64_LEN(strlen(ctx->gs2_header)) + 1);
	saslc_b64_encode((unsigned char *) ctx->gs2_header,
			 strlen(ctx->gs2_header), gs2b64);
	cfwp = sasl_asprintf("c=%s,r=%.*s", gs2b64, (int) snlen, snonce);
	authmsg = sasl_asprintf("%s,%s,%s", ctx->client_first_bare,
				(char *) sf, cfwp);
	saslc_hmac(ctx->scram_hash, stored, dlen,
		   (unsigned char *) authmsg, strlen(authmsg), csig);
	for (i = 0; i < dlen; i++)
		proof[i] = ckey[i] ^ csig[i];
	saslc_hmac(ctx->scram_hash, salted, dlen,
		   (const unsigned char *) "Server Key", 10, skey);
	saslc_hmac(ctx->scram_hash, skey, dlen,
		   (unsigned char *) authmsg, strlen(authmsg), ctx->server_sig);
	saslc_b64_encode(proof, dlen, b64proof);
	final = sasl_asprintf("%s,p=%s", cfwp, b64proof);
	sasl_send_payload(server, (unsigned char *) final, strlen(final));
	ctx->scram_stage = 2;
	ret = 0;
out:
	saslc_wipe(salted, sizeof(salted));
	saslc_wipe(ckey, sizeof(ckey));
	saslc_wipe(stored, sizeof(stored));
	saslc_wipe(csig, sizeof(csig));
	saslc_wipe(skey, sizeof(skey));
	saslc_wipe(proof, sizeof(proof));
	saslc_wipe(b64proof, sizeof(b64proof));
	if (sf)
	{
		saslc_wipe(sf, sflen);
		new_free(&sf);
	}
	if (salt)
	{
		saslc_wipe(salt, saltlen);
		new_free(&salt);
	}
	sasl_free_str(&gs2b64);
	sasl_free_str(&cfwp);
	sasl_free_str(&authmsg);
	sasl_free_str(&final);
	if (err)
		say("SASL: %s", err);
	return ret;
}

/*
 * Process the server-final-message (v=<signature> or e=<error>) and answer
 * with the empty "AUTHENTICATE +".  Returns 0 on success, -1 after having
 * said why not.
 */
static int
sasl_scram_server_final(int server, SaslCtx *ctx, const char *data)
{
	unsigned char	*sf,
			*sig;
	size_t		sflen,
			siglen,
			n;
	const char	*p,
			*end;
	char		clean[200];

	sf = sasl_b64_alloc(data, strlen(data), &sflen);
	if (!sf || !sflen || strlen((char *) sf) != sflen)
	{
		if (sf)
			new_free(&sf);
		say("SASL: invalid server-final-message (bad base64)");
		return -1;
	}
	p = (const char *) sf;
	if (p[0] == 'e' && p[1] == '=')
	{
		sasl_clean(clean, sizeof(clean), p + 2);
		say("SASL: server error: %s", clean);
		new_free(&sf);
		return -1;
	}
	if (p[0] != 'v' || p[1] != '=')
	{
		say("SASL: malformed server-final-message");
		new_free(&sf);
		return -1;
	}
	p += 2;
	end = strchr(p, ',');
	n = end ? (size_t) (end - p) : strlen(p);
	sig = sasl_b64_alloc(p, n, &siglen);
	if (!sig || siglen != ctx->scram_dlen ||
	    !saslc_equal(sig, ctx->server_sig, siglen))
	{
		say("SASL: the server signature is wrong, the server did not prove that it knows the password");
		if (sig)
			new_free(&sig);
		new_free(&sf);
		return -1;
	}
	new_free(&sig);
	new_free(&sf);
	ctx->scram_stage = 3;
	sasl_send_payload(server, (unsigned char *) "", 0);
	return 0;
}

/* ------------------------------------------------------------------ */
/* AUTHENTICATE                                                       */
/* ------------------------------------------------------------------ */

/* A complete (reassembled, base64) challenge has arrived. */
static void
sasl_process(int server, const char *data)
{
	SaslCtx	*ctx = server_list[server].sasl;
	int	state = server_list[server].sasl_state;

	if (state == SASL_AUTH)
	{
		if (*data)
		{
			sasl_abort(server, "unexpected data from the server");
			return;
		}
		switch (ctx->mech)
		{
		case SASL_MECH_PLAIN:
			sasl_plain_first(server, ctx);
			break;
		case SASL_MECH_EXTERNAL:
			if (ctx->authzid)
				sasl_send_payload(server,
				    (unsigned char *) ctx->authzid,
				    strlen(ctx->authzid));
			else
				sasl_send_payload(server,
				    (unsigned char *) "", 0);
			break;
		default:
			if (sasl_scram_client_first(server, ctx))
			{
				sasl_conclude(server, SASL_FAILED, 1, 1);
				return;
			}
			break;
		}
		server_list[server].sasl_state = SASL_DATA;
		return;
	}
	/* SASL_DATA */
	if (!sasl_is_scram(ctx->mech))
	{
		sasl_abort(server, "unexpected challenge from the server");
		return;
	}
	if (ctx->scram_stage == 1)
	{
		if (sasl_scram_server_first(server, ctx, data))
			sasl_conclude(server, SASL_FAILED, 1, 1);
	}
	else if (ctx->scram_stage == 2)
	{
		if (sasl_scram_server_final(server, ctx, data))
			sasl_conclude(server, SASL_FAILED, 1, 1);
	}
	else
		sasl_abort(server, "unexpected challenge from the server");
}

int
sasl_handle_authenticate(int server, char **args)
{
	SaslCtx	*ctx;
	char	*arg = sasl_arg(args, 0),
		*data;
	size_t	len;
	int	complete;

	if (!sasl_active(server) ||
	    (server_list[server].sasl_state != SASL_AUTH &&
	     server_list[server].sasl_state != SASL_DATA))
		return 0;
	if (!arg || !*arg)
		return 1;
	ctx = server_list[server].sasl;
	len = strlen(arg);
	if (!strcmp(arg, "+"))
		complete = 1;
	else
	{
		if (len > SASL_CHUNK)
		{
			sasl_abort(server, "oversized AUTHENTICATE chunk from the server");
			return 1;
		}
		if (ctx->inlen + len > SASL_MAX_CHALLENGE)
		{
			sasl_abort(server, "server challenge is too long");
			return 1;
		}
		ctx->inbuf = ctx->inbuf ?
			new_realloc(ctx->inbuf, ctx->inlen + len + 1) :
			new_malloc(len + 1);
		memcpy(ctx->inbuf + ctx->inlen, arg, len + 1);
		ctx->inlen += len;
		complete = (len < SASL_CHUNK);
	}
	if (!complete)
		return 1;
	/* take the buffer out of the context: processing may free it */
	data = ctx->inbuf;
	len = ctx->inlen;
	ctx->inbuf = (char *) 0;
	ctx->inlen = 0;
	if (!data)
		data = sasl_asprintf("%s", "");
	sasl_process(server, data);
	saslc_wipe(data, len);
	new_free(&data);
	return 1;
}

/* ------------------------------------------------------------------ */
/* CAP                                                                */
/* ------------------------------------------------------------------ */

/*
 * Pick the first mechanism of the user's list that the server offers and
 * that may be used on this connection; -1 (after saying why) if none.
 */
static int
sasl_select_mech(int server, SaslCtx *ctx)
{
	int		i;
	const SaslMech	*m;

	for (i = 0; i < ctx->nmech_pref; i++)
	{
		m = sasl_mech_by_id(ctx->mech_pref[i]);
		if (ctx->server_mechs &&
		    !sasl_list_has(ctx->server_mechs, m->name))
		{
			say("SASL: the server does not offer %s", m->name);
			continue;
		}
		if (m->needs_pw && !(ctx->password && *ctx->password))
		{
			say("SASL: %s needs SASL_PASSWORD, which is not set",
			    m->name);
			continue;
		}
		if (m->needs_tls && !sasl_is_tls(server))
		{
			if (m->id == SASL_MECH_PLAIN)
				say("SASL: refusing PLAIN: the connection is not encrypted and the password would be sent in clear text (use TLS, or SCRAM-SHA-256)");
			else
				say("SASL: refusing %s: it needs a TLS connection",
				    m->name);
			continue;
		}
		return m->id;
	}
	say("SASL: no usable mechanism, continuing without SASL");
	return -1;
}

/* Look at the tokens of a CAP LS / NEW list for the sasl capability. */
static void
sasl_scan_caps(SaslCtx *ctx, const char *caps)
{
	const char	*t;
	size_t		len;

	if (!caps)
		return;
	while ((t = sasl_token(&caps, &len)) != NULL)
	{
		if (len == 4 && !strncmp(t, "sasl", 4))
		{
			ctx->cap_offered = 1;
			sasl_free_str(&ctx->server_mechs);
		}
		else if (len >= 5 && !strncmp(t, "sasl=", 5))
		{
			ctx->cap_offered = 1;
			sasl_free_str(&ctx->server_mechs);
			if (len > 5 && len - 5 <= SASL_MAX_MECHLIST)
				ctx->server_mechs = sasl_asprintf("%.*s",
				    (int) (len - 5), t + 5);
		}
	}
}

/* Does a CAP ACK/NAK/DEL list contain exactly "sasl" ("-sasl" if neg)? */
static int
sasl_caps_has(const char *caps, int neg)
{
	const char	*t;
	size_t		len;

	if (!caps)
		return 0;
	while ((t = sasl_token(&caps, &len)) != NULL)
		if (neg ? (len == 5 && !strncmp(t, "-sasl", 5)) :
			  (len == 4 && !strncmp(t, "sasl", 4)))
			return 1;
	return 0;
}

/* The CAP LS list is complete. */
static void
sasl_ls_done(int server, SaslCtx *ctx)
{
	if (!ctx->cap_offered)
	{
		say("SASL: the server does not offer the sasl capability, continuing without SASL");
		sasl_conclude(server, SASL_FAILED, 0, 1);
		return;
	}
	if ((ctx->mech = sasl_select_mech(server, ctx)) < 0)
	{
		sasl_conclude(server, SASL_FAILED, 0, 1);
		return;
	}
	sasl_send(server, "CAP REQ :sasl");
	server_list[server].sasl_state = SASL_CAP_REQ;
}

int
sasl_handle_cap(int server, char **args)
{
	SaslCtx	*ctx;
	char	*sub = sasl_arg(args, 1),
		*caps;
	int	state;

	if (!sub || !sasl_active(server))
		return 0;
	ctx = server_list[server].sasl;
	state = server_list[server].sasl_state;

	if (!strcasecmp(sub, "LS"))
	{
		int	more;

		if (state != SASL_CAP_LS)
			return 1;
		more = sasl_arg(args, 2) && !strcmp(args[2], "*");
		caps = more ? sasl_arg(args, 3) : sasl_arg(args, 2);
		if (++ctx->ls_lines > SASL_MAX_LS_LINES)
		{
			say("SASL: capability list too long, continuing without SASL");
			sasl_conclude(server, SASL_FAILED, 0, 1);
			return 1;
		}
		sasl_scan_caps(ctx, caps);
		if (!more)
			sasl_ls_done(server, ctx);
	}
	else if (!strcasecmp(sub, "ACK"))
	{
		const SaslMech	*m;

		if (state != SASL_CAP_REQ)
			return 1;
		caps = sasl_arg(args, 2);
		if (!sasl_caps_has(caps, 0))
		{
			say("SASL: the server did not enable the sasl capability, continuing without SASL");
			sasl_conclude(server, SASL_FAILED, 0, 1);
			return 1;
		}
		m = sasl_mech_by_id(ctx->mech);
		if (m->hash >= 0 && !sasl_is_tls(server))
			say("SASL: warning: this connection is not encrypted; %s does not reveal the password, but the rest of the session is not protected",
			    m->name);
		if (m->hash >= 0)
		{
			ctx->scram_hash = m->hash;
			ctx->scram_dlen = saslc_digest_len(m->hash);
		}
		say("SASL: authenticating with %s", m->name);
		{
			char	line[64];

			snprintf(line, sizeof(line), "AUTHENTICATE %s",
				 m->name);
			sasl_send(server, line);
		}
		server_list[server].sasl_state = SASL_AUTH;
	}
	else if (!strcasecmp(sub, "NAK"))
	{
		if (state != SASL_CAP_REQ)
			return 1;
		say("SASL: the server refused the sasl capability, continuing without SASL");
		sasl_conclude(server, SASL_FAILED, 0, 1);
	}
	else if (!strcasecmp(sub, "DEL"))
	{
		if (!sasl_caps_has(sasl_arg(args, 2), 0))
			return 1;
		if (state == SASL_CAP_LS)
		{
			ctx->cap_offered = 0;
			sasl_free_str(&ctx->server_mechs);
		}
		else
		{
			say("SASL: the server withdrew the sasl capability, continuing without SASL");
			sasl_conclude(server, SASL_FAILED, 1, 1);
		}
	}
	else if (!strcasecmp(sub, "NEW"))
	{
		if (state == SASL_CAP_LS)
			sasl_scan_caps(ctx, sasl_arg(args, 2));
	}
	return 1;
}

/* ------------------------------------------------------------------ */
/* Numerics                                                           */
/* ------------------------------------------------------------------ */

int
sasl_handle_numeric(int server, int numeric, char **args)
{
	SaslCtx		*ctx;
	char		*text = sasl_lastarg(args),
			clean[300];
	int		state;
	const char	*what;

	if (!sasl_active(server))
		return 0;
	ctx = server_list[server].sasl;
	state = server_list[server].sasl_state;

	if (numeric == 421)
	{
		char	*cmd = sasl_arg(args, 1);

		if (state != SASL_CAP_LS || !cmd || strcasecmp(cmd, "CAP"))
			return 0;
		say("SASL: the server does not support CAP, continuing without SASL");
		sasl_conclude(server, SASL_FAILED, 0, 0);
		return 1;
	}
	if (state != SASL_AUTH && state != SASL_DATA)
		return 0;
	sasl_clean(clean, sizeof(clean), text);

	switch (numeric)
	{
	case 900:		/* RPL_LOGGEDIN */
	case 901:		/* RPL_LOGGEDOUT */
		say("SASL: %s", *clean ? clean : "account status changed");
		return 1;
	case 903:		/* RPL_SASLSUCCESS */
		if (state != SASL_DATA ||
		    (sasl_is_scram(ctx->mech) && ctx->scram_stage != 3))
		{
			say("SASL: the server reported success before the exchange was complete, not trusting it");
			sasl_conclude(server, SASL_FAILED, 0, 1);
			return 1;
		}
		say("SASL: authentication successful");
		sasl_conclude(server, SASL_DONE, 0, 1);
		return 1;
	case 907:		/* ERR_SASLALREADY */
		say("SASL: already authenticated");
		sasl_conclude(server, SASL_DONE, 0, 1);
		return 1;
	case 908:		/* RPL_SASLMECHS: list of mechanisms */
	{
		const SaslMech	*m = sasl_mech_by_id(ctx->mech);
		char		*list = sasl_arg(args, 1);

		sasl_clean(clean, sizeof(clean), list);
		say("SASL: the server supports these mechanisms: %s", clean);
		if (m && list && !sasl_list_has(list, m->name))
		{
			say("SASL: %s is not among them", m->name);
			sasl_conclude(server, SASL_FAILED,
				      state == SASL_DATA, 1);
		}
		return 1;
	}
	case 902:		/* ERR_NICKLOCKED */
		what = "nickname is locked";
		break;
	case 904:		/* ERR_SASLFAIL */
		what = "authentication failed";
		break;
	case 905:		/* ERR_SASLTOOLONG */
		what = "the AUTHENTICATE message was too long";
		break;
	case 906:		/* ERR_SASLABORTED */
		what = "authentication was aborted";
		break;
	default:
		return 0;
	}
	say("SASL: %s (%d)%s%s", what, numeric, *clean ? ": " : "", clean);
	sasl_conclude(server, SASL_FAILED, 0, 1);
	return 1;
}

/* ------------------------------------------------------------------ */
/* Start                                                              */
/* ------------------------------------------------------------------ */

int
sasl_start(int server)
{
	SaslCtx	*ctx;
	int	prefs[SASL_MAX_MECHS],
		n,
		i;
	char	*user,
		*pw,
		*az;

	if (!server_list || server < 0 || server >= number_of_servers)
		return 0;
	sasl_free(server);
	if (!sasl_check_config(prefs, &n, 1))
		return 0;

	user = get_string_var(SASL_USERNAME_VAR);
	if (!user || !*user)
		user = server_list[server].nickname ?
			server_list[server].nickname : nickname;
	pw = get_string_var(SASL_PASSWORD_VAR);
	az = get_string_var(SASL_AUTHZID_VAR);

	ctx = (SaslCtx *) new_malloc(sizeof(SaslCtx));
	memset(ctx, 0, sizeof(SaslCtx));
	ctx->id = ++sasl_next_id;
	ctx->mech = -1;
	ctx->nmech_pref = n;
	for (i = 0; i < n; i++)
		ctx->mech_pref[i] = prefs[i];
	malloc_strcpy(&ctx->username, user);
	if (pw && *pw)
		malloc_strcpy(&ctx->password, pw);
	if (az && *az)
		malloc_strcpy(&ctx->authzid, az);

	server_list[server].sasl = (struct SaslCtx *) ctx;
	server_list[server].sasl_state = SASL_CAP_LS;
	sasl_timer_start(server, ctx);
	sasl_send(server, "CAP LS 302");
	return 1;
}

/****************************************************************************/
