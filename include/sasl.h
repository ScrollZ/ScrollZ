/*
 * sasl.h: IRCv3 SASL authentication (client side) for ScrollZ.
 *
 * Implements the client side of the IRCv3 "sasl" capability (SASL 3.1 and
 * 3.2, https://ircv3.net/specs/extensions/sasl-3.2) on top of IRCv3
 * capability negotiation ("CAP LS 302", "CAP REQ", "CAP END").  The
 * supported mechanisms are
 *
 *	PLAIN (RFC 4616)                     -- only over TLS
 *	EXTERNAL (RFC 4422)                  -- only over TLS
 *	SCRAM-SHA-1, SCRAM-SHA-256, SCRAM-SHA-512 (RFC 5802 / RFC 7677)
 *
 * Channel binding (the -PLUS variants) is not supported and SASLprep
 * (RFC 4013 / RFC 7613) is not implemented: credentials are passed on as
 * UTF-8 unchanged.
 *
 * The negotiation state lives in the per-server Server struct
 * (sasl_state / sasl).  server.c calls sasl_start() from its login code,
 * sasl_free() when a connection is closed, and the line dispatcher
 * irc2_parse_server() in parse.c hands CAP and AUTHENTICATE messages and
 * the numerics 900-908 (and 421 for CAP) to the functions below.  The
 * hash/HMAC/PBKDF2/base64 primitives are in saslcrypto.c.
 *
 * Distributed under the same BSD-style terms as the rest of ScrollZ.
 */

#ifndef __sasl_h_
#define __sasl_h_

#include "saslcrypto.h"

/**************************** PATCHED by Flier ******************************/

/*
 * SASL negotiation states (stored in Server.sasl_state).
 *
 * SASL_OFF      -- no SASL on this connection (or the server was reset).
 * SASL_CAP_LS   -- sent "CAP LS 302", collecting the capability list.
 * SASL_CAP_REQ  -- sent "CAP REQ :sasl", waiting for ACK/NAK.
 * SASL_AUTH     -- sent "AUTHENTICATE <mech>", waiting for the server's
 *                  first (usually empty, "+") challenge.
 * SASL_DATA     -- mid-exchange, a response has been sent and the next
 *                  server message (challenge or numeric) is awaited.
 * SASL_DONE     -- last attempt ended successfully (903) or was a no-op
 *                  (907); the context is already freed.
 * SASL_FAILED   -- last attempt failed or was skipped; normal
 *                  registration was done instead; context already freed.
 *
 * Only CAP_LS .. DATA are "active" states (a context exists).
 */
#define SASL_OFF	0
#define SASL_CAP_LS	1
#define SASL_CAP_REQ	2
#define SASL_AUTH	3
#define SASL_DATA	4
#define SASL_DONE	5
#define SASL_FAILED	6

/* Mechanism identifiers. */
#define SASL_MECH_PLAIN		0
#define SASL_MECH_SCRAM_SHA256	1
#define SASL_MECH_EXTERNAL	2
#define SASL_MECH_SCRAM_SHA1	3
#define SASL_MECH_SCRAM_SHA512	4

/* Limits. */
#define SASL_MAX_MECHS		8	/* entries in SASL_MECHANISM */
#define SASL_MAX_FIELD		1024	/* username/password/authzid length */
#define SASL_CHUNK		400	/* AUTHENTICATE payload chunk size */
#define SASL_MAX_CHALLENGE	8192	/* reassembled challenge (base64) */
#define SASL_MAX_NONCE		1024	/* server nonce (r=) length */
#define SASL_MAX_SALT		1024	/* decoded salt (s=) length */
#define SASL_MIN_ITER		4096	/* SCRAM iteration count (i=) range */
#define SASL_MAX_ITER		1000000
#define SASL_DEFAULT_TIMEOUT	30	/* seconds, SASL_TIMEOUT default */

/*
 * SaslCtx: per-connection SASL state.  Allocated by sasl_start() and
 * freed (and wiped) by sasl_free(), which is also called as soon as the
 * negotiation has finished one way or the other.
 */
typedef struct SaslCtx
{
	unsigned long id;		/* identifies the timeout timer */
	char	*username;		/* SASL_USERNAME or the nickname */
	char	*password;		/* copy of SASL_PASSWORD (may be NULL) */
	char	*authzid;		/* optional SASL_AUTHZID (may be NULL) */

	int	mech_pref[SASL_MAX_MECHS]; /* parsed SASL_MECHANISM list */
	int	nmech_pref;

	int	cap_offered;		/* "sasl" seen in CAP LS/NEW */
	char	*server_mechs;		/* value of "sasl=" (NULL if none) */
	int	ls_lines;		/* CAP LS continuation lines seen */
	int	mech;			/* chosen SASL_MECH_*, -1 if none */

	char	*inbuf;			/* incoming challenge being assembled */
	size_t	inlen;

	/* SCRAM state */
	int	scram_hash;		/* SASLC_* */
	size_t	scram_dlen;
	int	scram_stage;		/* 0 none, 1 client-first sent,
					 * 2 client-final sent,
					 * 3 server verified */
	char	*client_nonce;
	char	*gs2_header;		/* "n,," or "n,a=<authzid>," */
	char	*client_first_bare;	/* "n=<user>,r=<nonce>" */
	unsigned char server_sig[SASLC_MAX_DIGEST];
} SaslCtx;

/*
 * sasl_configured: quiet check whether any usable SASL mechanism has its
 * credentials (non-empty SASL_PASSWORD for PLAIN/SCRAM, nothing for
 * EXTERNAL).  Returns 1 if SASL should be attempted on connect.
 */
int	sasl_configured _((void));

/*
 * sasl_start: called from irc2_login_to_server() before the legacy
 * PASS/NICK/USER burst.  If SASL is configured it sends "CAP LS 302",
 * starts the SASL_TIMEOUT timer and returns 1: the caller must then NOT
 * register, sasl.c does that (PASS/NICK/USER, exactly once) when the
 * negotiation ends.  Returns 0 if SASL is not to be used (the reason is
 * shown if the user had configured something).
 */
int	sasl_start _((int));

/*
 * sasl_handle_cap: handles a "CAP" message from the server.  Returns 1 if
 * it was consumed.
 */
int	sasl_handle_cap _((int, char **));

/*
 * sasl_handle_authenticate: handles an "AUTHENTICATE" message from the
 * server.  Returns 1 if it was consumed, 0 if no SASL exchange is active.
 */
int	sasl_handle_authenticate _((int, char **));

/*
 * sasl_handle_numeric: handles the numerics 900-908, and 421 (unknown
 * command) while waiting for the CAP LS reply.  Returns 1 if consumed,
 * 0 if the caller should handle it normally.
 */
int	sasl_handle_numeric _((int, int, char **));

/*
 * sasl_free: wipe and release any SASL context attached to a server and
 * cancel its timeout timer.  Safe on a server that never did SASL.
 */
void	sasl_free _((int));

/*
 * sasl_state_name: human-readable state name.
 */
char	*sasl_state_name _((int));

/****************************************************************************/

#endif /* __sasl_h_ */
