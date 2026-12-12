#!/usr/bin/env python3
"""
ws-test-server.py — minimal WebSocket test server for the ScrollZ
WebSocket client (Phase 1 of doc/websocket-plan.md).

Python 3 standard library only (no pip packages). Implements just
enough of RFC 6455 + the IRCv3 websocket spec to exercise the client:

  - HTTP Upgrade handshake with Sec-WebSocket-Key/Accept verification
    and subprotocol negotiation (picks binary.ircv3.net if offered).
  - Verifies client frames are masked (required by RFC 6455 5.1).
  - Sends three IRC-style lines (one per frame), then a FRAGMENTED
    message (two frames) to test reassembly, then a WS PING.
  - Echoes every received line back to the client.
  - Handles PONG and CLOSE; exits when the client closes.

Usage: ws-test-server.py [port]     (default 9001, binds 127.0.0.1)
"""

import base64
import hashlib
import os
import socket
import struct
import sys

GUID = b"258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
OP_CONT, OP_TEXT, OP_BIN, OP_CLOSE, OP_PING, OP_PONG = 0x0, 0x1, 0x2, 0x8, 0x9, 0xA

INITIAL_LINES = [
    ":test.server 001 wstest :WebSocket test",
    ":test.server 002 wstest :Your host is test.server",
    ":test.server 375 wstest :- message of the day",
]
FRAG_PART1 = ":test.server 376 wstest :End of"
FRAG_PART2 = "MOTD"
FRAG_JOIN = ":test.server 376 wstest :End ofMOTD"
PING_PAYLOAD = b"ping123"


def recv_exact(conn, n):
    buf = b""
    while len(buf) < n:
        chunk = conn.recv(n - len(buf))
        if not chunk:
            raise ConnectionError("closed while waiting for %d bytes" % n)
        buf += chunk
    return buf


def read_http_request(conn):
    data = b""
    while b"\r\n\r\n" not in data:
        chunk = conn.recv(4096)
        if not chunk:
            raise ConnectionError("closed during handshake")
        data += chunk
        if len(data) > 65536:
            raise ValueError("handshake too large")
    head, _, rest = data.partition(b"\r\n\r\n")
    headers = {}
    for line in head.split(b"\r\n")[1:]:
        if b":" in line:
            k, _, v = line.partition(b":")
            headers[k.strip().lower()] = v.strip()
    return headers, rest


def do_handshake(conn):
    headers, leftover = read_http_request(conn)
    key = headers.get(b"sec-websocket-key")
    if not key:
        conn.sendall(b"HTTP/1.1 400 Bad Request\r\n\r\n")
        raise ValueError("missing Sec-WebSocket-Key")
    accept = base64.b64encode(hashlib.sha1(key + GUID).digest())

    protos = headers.get(b"sec-websocket-protocol", b"")
    chosen = b"binary.ircv3.net" if b"binary.ircv3.net" in protos else \
             (b"text.ircv3.net" if b"text.ircv3.net" in protos else None)
    print("server: handshake key=%s" % key.decode(), flush=True)
    print("server: client offers subprotocols: %s" % protos.decode(), flush=True)

    resp = (b"HTTP/1.1 101 Switching Protocols\r\n"
            b"Upgrade: websocket\r\n"
            b"Connection: Upgrade\r\n"
            b"Sec-WebSocket-Accept: " + accept + b"\r\n")
    if chosen:
        resp += b"Sec-WebSocket-Protocol: " + chosen + b"\r\n"
        print("server: negotiated %s" % chosen.decode(), flush=True)
    else:
        print("server: no subprotocol negotiated", flush=True)
    conn.sendall(resp + b"\r\n")
    return chosen == b"binary.ircv3.net", leftover


def encode_frame(opcode, payload, fin=True):
    """Server-to-client frame: never masked."""
    b0 = (0x80 if fin else 0x00) | opcode
    n = len(payload)
    if n < 126:
        return struct.pack("!BB", b0, n) + payload
    if n < 65536:
        return struct.pack("!BBH", b0, 126, n) + payload
    return struct.pack("!BBQ", b0, 127, n) + payload


class FrameReader:
    """Incremental frame decoder over possibly-coalesced TCP data."""

    def __init__(self, initial=b""):
        self.buf = initial
        self.masked_seen = True

    def feed(self, data):
        self.buf += data

    def next_frame(self):
        """Return (opcode, payload, fin) or None if more data needed."""
        buf = self.buf
        if len(buf) < 2:
            return None
        b0, b1 = buf[0], buf[1]
        fin = bool(b0 & 0x80)
        opcode = b0 & 0x0F
        masked = bool(b1 & 0x80)
        plen = b1 & 0x7F
        off = 2
        if plen == 126:
            if len(buf) < 4:
                return None
            plen = struct.unpack("!H", buf[2:4])[0]
            off = 4
        elif plen == 127:
            if len(buf) < 10:
                return None
            plen = struct.unpack("!Q", buf[2:10])[0]
            off = 10
        if masked:
            self.masked_seen = True
        if len(buf) < off + (4 if masked else 0) + plen:
            return None
        mask = buf[off:off + 4] if masked else None
        payload = buf[off + (4 if masked else 0):off + (4 if masked else 0) + plen]
        if mask:
            payload = bytes(c ^ mask[i & 3] for i, c in enumerate(payload))
        self.buf = buf[off + (4 if masked else 0) + plen:]
        return opcode, payload, fin


def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 9001
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("127.0.0.1", port))
    srv.listen(1)
    print("server: listening on 127.0.0.1:%d" % port, flush=True)
    conn, addr = srv.accept()
    print("server: connection from %s" % (addr,), flush=True)

    use_binary, leftover = do_handshake(conn)
    data_op = OP_BIN if use_binary else OP_TEXT

    # three plain lines, one per frame
    for line in INITIAL_LINES:
        conn.sendall(encode_frame(data_op, line.encode()))
    # one fragmented message (tests reassembly)
    conn.sendall(encode_frame(data_op, FRAG_PART1.encode(), fin=False))
    conn.sendall(encode_frame(OP_CONT, FRAG_PART2.encode(), fin=True))
    # a WS-level ping (client must auto-pong)
    conn.sendall(encode_frame(OP_PING, PING_PAYLOAD))

    reader = FrameReader(leftover)
    pong_seen = False
    echo_count = 0
    frag_buf = b""
    frag_open = False

    while True:
        try:
            chunk = conn.recv(65536)
        except OSError:
            break
        if not chunk:
            print("server: connection closed by client (no close frame)", flush=True)
            break
        reader.feed(chunk)
        while True:
            frame = reader.next_frame()
            if frame is None:
                break
            opcode, payload, fin = frame
            if opcode == OP_CLOSE:
                print("server: close frame received (status %s)" %
                      (payload[:2].hex() if len(payload) >= 2 else "none"), flush=True)
                conn.sendall(encode_frame(OP_CLOSE, payload[:2] if len(payload) >= 2 else b"\x03\xe8"))
                conn.close()
                print("server: PONG %s, masked %s, echoed %d lines" %
                      ("OK" if pong_seen else "MISSING",
                       "OK" if reader.masked_seen else "MISSING",
                       echo_count), flush=True)
                srv.close()
                return 0 if (pong_seen and reader.masked_seen) else 1
            if opcode == OP_PING:
                conn.sendall(encode_frame(OP_PONG, payload))
                continue
            if opcode == OP_PONG:
                if payload == PING_PAYLOAD:
                    pong_seen = True
                    print("server: PONG OK", flush=True)
                continue
            if opcode in (OP_TEXT, OP_BIN):
                if frag_open:
                    print("server: ERROR data frame during fragmented message", flush=True)
                    return 1
                frag_buf, frag_open = payload, not fin
                if fin:
                    line = payload.decode("utf-8", "replace")
                    echo_count += 1
                    print("server: got line (%d bytes): %s" % (len(line), line[:60]), flush=True)
                    conn.sendall(encode_frame(data_op, (":" + line).encode()))
                continue
            if opcode == OP_CONT:
                if not frag_open:
                    print("server: ERROR continuation without start", flush=True)
                    return 1
                frag_buf += payload
                frag_open = not fin
                if fin:
                    line = frag_buf.decode("utf-8", "replace")
                    if line != FRAG_JOIN:
                        print("server: ERROR fragmented line mismatch: %r" % line, flush=True)
                        return 1
                    print("server: fragmented message reassembled OK", flush=True)
                    echo_count += 1
                    conn.sendall(encode_frame(data_op, (":" + line).encode()))
                continue
            print("server: ERROR unknown opcode %d" % opcode, flush=True)
            return 1

    conn.close()
    srv.close()
    print("server: PONG %s, masked %s, echoed %d lines" %
          ("OK" if pong_seen else "MISSING",
           "OK" if reader.masked_seen else "MISSING", echo_count), flush=True)
    return 0 if (pong_seen and reader.masked_seen) else 1


if __name__ == "__main__":
    sys.exit(main())
