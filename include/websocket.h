/*
 * websocket.h — WebSocket (RFC 6455) client support for ScrollZ,
 * implementing the IRCv3 websocket specification:
 * https://ircv3.net/specs/extensions/websocket
 *
 * For wss:// the TLS upgrade happens before ws_client_handshake()
 * runs; afterwards all socket I/O is routed through the optional TLS
 * transport hooks (see ws_set_ssl()) instead of raw read()/write()
 * on the fd.
 */

#ifndef _websocket_h_
#define _websocket_h_

#include <stddef.h>
#include <sys/types.h>

/* RFC 6455 handshake GUID */
#define WS_GUID "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"

/* IRCv3 subprotocols (client requests both, most preferred first) */
#define WS_SUBPROTO_BINARY "binary.ircv3.net"
#define WS_SUBPROTO_TEXT   "text.ircv3.net"

/*
 * Maximum IRC line we accept/emit. The IRCv3 spec reduces the normal
 * 512-byte line limit by two bytes (510) because the server re-adds
 * CRLF; we allow generous headroom for IRCv3 message tags but still
 * impose a hard cap as a DoS measure (spec security considerations).
 */
#define WS_MAX_MESSAGE 4096

/* Cap on the HTTP handshake response we are willing to buffer */
#define WS_MAX_HEADER 8192

/* Seconds we wait for the server's answer to the upgrade request (and
   for each further chunk of it) before giving up */
#define WS_HANDSHAKE_TIMEOUT 15

/* Longest request path (including the leading '/') we send */
#define WS_MAX_PATH 256

enum ws_state {
    WS_STATE_NEW = 0,
    WS_STATE_HANDSHAKE,
    WS_STATE_OPEN,
    WS_STATE_CLOSING,
    WS_STATE_CLOSED
};

enum ws_opcode {
    WS_OP_CONT  = 0x0,
    WS_OP_TEXT  = 0x1,
    WS_OP_BIN   = 0x2,
    WS_OP_CLOSE = 0x8,
    WS_OP_PING  = 0x9,
    WS_OP_PONG  = 0xA
};

typedef struct WebSocket {
    int  fd;
    int  state;
    int  use_binary;            /* 1 => binary.ircv3.net negotiated */

    /* raw bytes read from the socket, not yet decoded as frames */
    unsigned char *rxbuf;
    size_t rxlen, rxoff, rxcap;

    /* reassembly of one fragmented message */
    unsigned char *msgbuf;
    size_t msglen, msgcap;
    int    msg_open;
    int    msg_opcode;          /* WS_OP_TEXT or WS_OP_BIN of that message */

    /* FIFO of complete IRC lines (NUL-terminated) ready to be read */
    char **lines;
    int    nlines, lines_cap, line_head;

    int closed_sent;
    int closed_recv;

    /*
     * Optional TLS transport (wss://), attached via ws_set_ssl().
     * When the hooks are set, every read/write on this connection
     * goes through them instead of raw read()/write() on fd.
     */
    void *ssl_handle;
    ssize_t (*ssl_read)(void *handle, void *buf, size_t len);
    ssize_t (*ssl_write)(void *handle, const void *buf, size_t len);
    int (*ssl_pending)(void *handle);
} WebSocket;

WebSocket *ws_new(int fd);
void       ws_free(WebSocket *ws);

/*
 * Perform the client side of the RFC 6455 handshake on ws->fd (which
 * must already be a connected TCP socket; for wss:// the TLS upgrade
 * must have happened before calling this, with the TLS transport
 * attached via ws_set_ssl() so the handshake I/O goes through it).
 * path is the request target ("/" when NULL or empty, see
 * ws_path_valid()).  Requests both IRCv3 subprotocols, preferring
 * binary.  The server's answer must pass every RFC 6455 section 4.1
 * check (status, Upgrade, Connection, Sec-WebSocket-Accept, no
 * extension we did not offer, no subprotocol we did not offer) and
 * arrive within WS_HANDSHAKE_TIMEOUT seconds.  Returns 0 on success,
 * -1 on error (message reported via say()).
 */
int ws_client_handshake(WebSocket *ws, const char *host, int port,
                        const char *path);

/*
 * Is path acceptable as a request target: starts with '/', at most
 * WS_MAX_PATH bytes, only RFC 3986 path/query characters (no controls,
 * blanks or non-ASCII) and no ':' (the client's server entries use ':'
 * as field separator).
 */
int ws_path_valid(const char *path);

/*
 * ws_set_ssl -- attach (or, by passing NULL hooks, detach) a TLS
 * transport: from then on all WebSocket I/O for this connection goes
 * through the hooks instead of raw read()/write() on fd.  handle is
 * opaque (gnutls_session_t* or SSL*); pending_fn reports whether
 * decrypted data already sits in the TLS layer's buffers, which
 * select() on fd would not reveal.  The caller owns the TLS session
 * and must detach or destroy the WebSocket before tearing it down.
 */
void ws_set_ssl(WebSocket *ws, void *handle,
                ssize_t (*read_fn)(void *, void *, size_t),
                ssize_t (*write_fn)(void *, const void *, size_t),
                int (*pending_fn)(void *));

/*
 * Return the next complete IRC line (one WebSocket message) in buf,
 * NUL-terminated, without trailing CRLF. Truncates if the line does
 * not fit in buflen. Returns line length on success, 0 on clean EOF
 * (close frame received or socket closed) and -1 when no complete line
 * could be read: either the wait for the rest of a partial frame timed
 * out after one second (the connection stays open, call again) or a
 * protocol/read error occurred (ws->state is WS_STATE_CLOSED then).
 */
ssize_t ws_read_line(WebSocket *ws, char *buf, size_t buflen);

/*
 * Send one IRC line as a single masked WebSocket frame (opcode per the
 * negotiated subprotocol). Trailing CR/LF are stripped if present (the
 * spec forbids them inside messages). On text.ircv3.net, which requires
 * UTF-8, a line that is not valid UTF-8 is sent as its ISO-8859-1
 * transcoding.  Returns 0 on success, -1 on error.
 */
int ws_send_line(WebSocket *ws, const char *line);

/*
 * Send a close frame (status 1000) on a best-effort, never-blocking
 * basis (a dead or slow peer can never stall the client) and mark the
 * connection closed. Does NOT close the fd (caller owns it); use
 * ws_close_fd() if you also want the fd closed. Returns 0.
 */
int ws_close(WebSocket *ws);

void ws_close_fd(WebSocket *ws);

#endif /* _websocket_h_ */
