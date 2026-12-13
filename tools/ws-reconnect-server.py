#!/usr/bin/env python3
"""
ws-reconnect-server.py — WebSocket test server for verifying ScrollZ
auto-reconnect (Phase 2d of doc/websocket-plan.md).

Unlike ws-test-server.py (single connection, then exit), this server
keeps listening across connections so the client's AUTO_RECONNECT
retry is deterministic:

  Connection #1: handshake, send MOTD lines, then — as soon as the
      client sends its first data line (e.g. the NICK from /nick) —
      echo it and send a CLOSE frame (status 1000). This simulates
      the server dropping the connection while staying reachable.
  Connection #2: handshake AGAIN (proves re-handshake after
      reconnect), send a different MOTD, then a PING, and run until
      the client closes.

Usage: ws-reconnect-server.py [port]   (default 9007, binds 127.0.0.1)
Exit code 0 when two handshakes happened and the second connection
ended with a clean close frame.
"""

import base64
import hashlib
import socket
import struct
import sys
import time

GUID = b"258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
OP_CONT, OP_TEXT, OP_BIN, OP_CLOSE, OP_PING, OP_PONG = 0x0, 0x1, 0x2, 0x8, 0x9, 0xA

LINES1 = [
    ":test.server 001 wsrecon :Reconnect test (first connection)",
    ":test.server 375 wsrecon :- reconnect test MOTD #1",
]
LINES2 = [
    ":test.server 001 wsrecon :Reconnect test (second connection)",
    ":test.server 375 wsrecon :- reconnect test MOTD #2",
]


def log(msg):
    print("server: %s" % msg, flush=True)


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


def do_handshake(conn, num):
    headers, leftover = read_http_request(conn)
    key = headers.get(b"sec-websocket-key")
    if not key:
        conn.sendall(b"HTTP/1.1 400 Bad Request\r\n\r\n")
        raise ValueError("missing Sec-WebSocket-Key")
    accept = base64.b64encode(hashlib.sha1(key + GUID).digest())
    protos = headers.get(b"sec-websocket-protocol", b"")
    chosen = b"binary.ircv3.net" if b"binary.ircv3.net" in protos else \
             (b"text.ircv3.net" if b"text.ircv3.net" in protos else None)
    log("handshake #%d key=%s protocols=%s" %
        (num, key.decode(), protos.decode()))
    resp = (b"HTTP/1.1 101 Switching Protocols\r\n"
            b"Upgrade: websocket\r\n"
            b"Connection: Upgrade\r\n"
            b"Sec-WebSocket-Accept: " + accept + b"\r\n")
    if chosen:
        resp += b"Sec-WebSocket-Protocol: " + chosen + b"\r\n"
    conn.sendall(resp + b"\r\n")
    return chosen == b"binary.ircv3.net", leftover


def encode_frame(opcode, payload, fin=True):
    b0 = (0x80 if fin else 0x00) | opcode
    n = len(payload)
    if n < 126:
        return struct.pack("!BB", b0, n) + payload
    if n < 65536:
        return struct.pack("!BBH", b0, 126, n) + payload
    return struct.pack("!BBQ", b0, 127, n) + payload


def decode_one(buf):
    """Try to decode one client frame from buf.

    Returns (opcode, payload, fin, rest) or None if more data needed.
    """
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
    if not masked:
        log("ERROR unmasked client frame (opcode %d)" % opcode)
    if len(buf) < off + (4 if masked else 0) + plen:
        return None
    mask = buf[off:off + 4] if masked else None
    payload = buf[off + (4 if masked else 0):off + (4 if masked else 0) + plen]
    if mask:
        payload = bytes(c ^ mask[i & 3] for i, c in enumerate(payload))
    return opcode, payload, fin, buf[off + (4 if masked else 0) + plen:]


def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 9007
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("127.0.0.1", port))
    srv.listen(4)
    log("listening on 127.0.0.1:%d" % port)

    results = []
    while len(results) < 2:
        conn, addr = srv.accept()
        num = len(results) + 1
        log("connection #%d from %s" % (num, addr))
        use_binary, leftover = do_handshake(conn, num)
        for line in (LINES1 if num == 1 else LINES2):
            conn.sendall(encode_frame(OP_BIN if use_binary else OP_TEXT,
                                      line.encode()))
        if num == 2:
            conn.sendall(encode_frame(OP_PING, b"reconnect"))
        # seed the frame buffer with anything already on the wire
        conn.settimeout(0.2)
        try:
            extra = conn.recv(65536)
        except socket.timeout:
            extra = b""
        except OSError:
            extra = b""
        conn.settimeout(None)
        results.append(handle_connection(
            conn, num, use_binary,
            drop_after_first_line=(num == 1), leftover=extra + leftover))

    srv.close()
    ok = (len(results) == 2 and results[0] == "dropped" and results[1] == "closed")
    log("RESULT: handshakes=%d, conn1=%s, conn2=%s -> %s" %
        (len(results), results[0], results[1], "PASS" if ok else "FAIL"))
    return 0 if ok else 1


def handle_connection(conn, num, use_binary, drop_after_first_line, leftover):
    """Process frames on one connection (seeded with handshake leftovers).

    Returns "closed" on a client close frame, "dropped" otherwise.
    """
    data_op = OP_BIN if use_binary else OP_TEXT
    buf = leftover
    got_line = False
    while True:
        while True:
            frame = decode_one(buf)
            if frame is None:
                break
            opcode, payload, fin, buf = frame
            if opcode == OP_CLOSE:
                status = payload[:2].hex() if len(payload) >= 2 else "none"
                log("connection #%d: client close frame (status %s)" % (num, status))
                try:
                    conn.sendall(encode_frame(OP_CLOSE,
                                              payload[:2] if len(payload) >= 2
                                              else b"\x03\xe8"))
                except OSError:
                    pass
                conn.close()
                return "closed"
            if opcode == OP_PING:
                conn.sendall(encode_frame(OP_PONG, payload))
                continue
            if opcode == OP_PONG:
                log("connection #%d: PONG" % num)
                continue
            if opcode in (OP_TEXT, OP_BIN):
                line = payload.decode("utf-8", "replace")
                log("connection #%d: got line: %s" % (num, line[:70]))
                conn.sendall(encode_frame(data_op, (":" + line).encode()))
                got_line = True
                continue
            log("connection #%d: ERROR opcode %d" % (num, opcode))
            conn.close()
            return "dropped"
        if drop_after_first_line and got_line:
            log("connection #%d: sending CLOSE (simulated server drop)" % num)
            try:
                conn.sendall(encode_frame(OP_CLOSE, b"\x03\xe8"))
            except OSError:
                pass
            conn.close()
            return "dropped"
        try:
            chunk = conn.recv(65536)
        except OSError:
            chunk = b""
        if not chunk:
            log("connection #%d: TCP closed without close frame" % num)
            conn.close()
            return "dropped"
        buf += chunk


if __name__ == "__main__":
    sys.exit(main())