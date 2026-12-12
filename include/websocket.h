/*
 * websocket.h — WebSocket (RFC 6455) client support for ScrollZ,
 * implementing the IRCv3 websocket specification:
 * https://ircv3.net/specs/extensions/websocket
 *
 * Phase 1: standalone core (handshake, framing, masking, control
 * frames). Integration with server.c/newio.c happens in Phase 2.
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

    /* FIFO of complete IRC lines (NUL-terminated) ready to be read */
    char **lines;
    int    nlines, lines_cap, line_head;

    int closed_sent;
    int closed_recv;
} WebSocket;

WebSocket *ws_new(int fd);
void       ws_free(WebSocket *ws);

/*
 * Perform the client side of the RFC 6455 handshake on ws->fd (which
 * must already be a connected TCP socket; for wss:// the TLS upgrade
 * must have happened before calling this). Requests both IRCv3
 * subprotocols, preferring binary. Returns 0 on success, -1 on error
 * (message reported via say()).
 */
int ws_client_handshake(WebSocket *ws, const char *host, int port);

/*
 * Return the next complete IRC line (one WebSocket message) in buf,
 * NUL-terminated, without trailing CRLF. Truncates if the line does
 * not fit in buflen. Returns line length on success, 0 on clean EOF
 * (close frame received or socket closed), -1 on protocol/read error.
 * Blocks until data is available (same contract as dgets(), minus the
 * timeout support, which Phase 2 will add).
 */
ssize_t ws_read_line(WebSocket *ws, char *buf, size_t buflen);

/*
 * Send one IRC line as a single masked WebSocket frame (opcode per the
 * negotiated subprotocol). Trailing CR/LF are stripped if present (the
 * spec forbids them inside messages). Returns 0 on success, -1 on error.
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
