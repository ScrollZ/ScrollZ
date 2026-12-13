#!/usr/bin/env python3
"""
wss-test-server.py — TLS (wss://) variant of ws-test-server.py for the
ScrollZ WebSocket client (Phase 4 of doc/websocket-plan.md).

Wraps the same RFC 6455 / IRCv3 websocket logic in a TLS session so
the client's wss:// transport (TLS upgrade + ws_set_ssl() hooks) can
be exercised end to end.  The HTTP upgrade, framing checks, fragmented
message and PING logic are imported from ws-test-server.py to avoid
drift; only the listening socket differs.

A self-signed certificate for 127.0.0.1 is generated on the fly with
the openssl CLI (cached in /tmp) — no Python packages required.

Usage: wss-test-server.py [port] [--mode burst|split-101|byte-dribble]

  burst         (default) send everything in single writes right after
                the upgrade — the natural TLS 1.3 multi-record flight
                that makes gnutls_record_recv() return GNUTLS_E_AGAIN
  split-101     split the HTTP 101 response across two TLS records
  byte-dribble  send the first data frame one TLS record per byte
                (deterministic partial-record accumulation)

The default 9443 port and the no-mode invocation are unchanged.
"""

import argparse
import importlib.util
import os
import socket
import ssl
import subprocess
import sys

_here = os.path.dirname(os.path.abspath(__file__))
_spec = importlib.util.spec_from_file_location(
    "wstest", os.path.join(_here, "ws-test-server.py"))
wstest = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(wstest)  # __name__ != "__main__": nothing runs

encode_frame = wstest.encode_frame
FrameReader = wstest.FrameReader
do_handshake = wstest.do_handshake
INITIAL_LINES = wstest.INITIAL_LINES
FRAG_PART1 = wstest.FRAG_PART1
FRAG_PART2 = wstest.FRAG_PART2
FRAG_JOIN = wstest.FRAG_JOIN
PING_PAYLOAD = wstest.PING_PAYLOAD
safe_sendall = wstest.safe_sendall
OP_CONT, OP_TEXT, OP_BIN, OP_CLOSE, OP_PING, OP_PONG = (
    wstest.OP_CONT, wstest.OP_TEXT, wstest.OP_BIN,
    wstest.OP_CLOSE, wstest.OP_PING, wstest.OP_PONG)

CERT = "/tmp/scrollz-wss-test-cert.pem"
KEY = "/tmp/scrollz-wss-test-key.pem"


def ensure_cert():
    """Self-signed cert for 127.0.0.1, generated once via openssl CLI."""
    if os.path.exists(CERT) and os.path.exists(KEY):
        return CERT, KEY
    subprocess.run(
        ["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
         "-keyout", KEY, "-out", CERT, "-days", "2",
         "-subj", "/CN=127.0.0.1",
         "-addext", "subjectAltName=IP:127.0.0.1"],
        check=True, capture_output=True)
    return CERT, KEY


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[1])
    ap.add_argument("port", nargs="?", type=int, default=9443)
    ap.add_argument("--mode", choices=["burst", "split-101", "byte-dribble"],
                    default="burst")
    args = ap.parse_args()
    port = args.port
    cert, key = ensure_cert()
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(cert, key)

    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("127.0.0.1", port))
    srv.listen(1)
    print("server: listening on 127.0.0.1:%d (TLS)" % port, flush=True)
    plain, addr = srv.accept()
    print("server: connection from %s" % (addr,), flush=True)
    try:
        conn = ctx.wrap_socket(plain, server_side=True)
    except ssl.SSLError as e:
        print("server: TLS handshake failed: %s" % e, flush=True)
        plain.close()
        srv.close()
        return 1
    print("server: TLS %s negotiated" % conn.version(), flush=True)

    # If the client dies mid-upgrade (e.g. the pre-fix wss:// retry
    # bug, where the first post-handshake GNUTLS_E_AGAIN was fatal),
    # the sends below hit a broken pipe: report it cleanly instead of
    # a traceback so harness runs stay deterministic.
    try:
        use_binary, leftover = do_handshake(
            conn, split101=(args.mode == "split-101"))
        data_op = OP_BIN if use_binary else OP_TEXT
        print("server: mode %s" % args.mode, flush=True)

        # three plain lines, one per frame
        frames = [encode_frame(data_op, line.encode())
                  for line in INITIAL_LINES]
        if args.mode == "byte-dribble":
            # one TLS record per byte for the first frame: the client's
            # ws_read_line() must accumulate a partial frame across many
            # short TLS reads without losing or tearing it
            for i in range(len(frames[0])):
                conn.send(frames[0][i:i + 1])
            frames = frames[1:]
        for f in frames:
            conn.sendall(f)
        # one fragmented message (tests reassembly)
        conn.sendall(encode_frame(data_op, FRAG_PART1.encode(), fin=False))
        conn.sendall(encode_frame(OP_CONT, FRAG_PART2.encode(), fin=True))
        # a WS-level ping (client must auto-pong)
        conn.sendall(encode_frame(OP_PING, PING_PAYLOAD))
    except (BrokenPipeError, ConnectionResetError):
        print("server: client vanished during upgrade/burst send",
              flush=True)
        conn.close()
        srv.close()
        return 1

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
            print("server: connection closed by client (no close frame)",
                  flush=True)
            break
        reader.feed(chunk)
        while True:
            frame = reader.next_frame()
            if frame is None:
                break
            opcode, payload, fin = frame
            if opcode == OP_CLOSE:
                print("server: close frame received (status %s)" %
                      (payload[:2].hex() if len(payload) >= 2 else "none"),
                      flush=True)
                safe_sendall(conn, encode_frame(
                    OP_CLOSE, payload[:2] if len(payload) >= 2
                    else b"\x03\xe8"))
                conn.close()
                print("server: PONG %s, masked %s, echoed %d lines" %
                      ("OK" if pong_seen else "MISSING",
                       "OK" if reader.masked_seen else "MISSING",
                       echo_count), flush=True)
                srv.close()
                return 0 if (pong_seen and reader.masked_seen) else 1
            if opcode == OP_PING:
                safe_sendall(conn, encode_frame(OP_PONG, payload))
                continue
            if opcode == OP_PONG:
                if payload == PING_PAYLOAD:
                    pong_seen = True
                    print("server: PONG OK", flush=True)
                continue
            if opcode in (OP_TEXT, OP_BIN):
                if frag_open:
                    print("server: ERROR data frame during fragmented "
                          "message", flush=True)
                    return 1
                frag_buf, frag_open = payload, not fin
                if fin:
                    line = payload.decode("utf-8", "replace")
                    echo_count += 1
                    print("server: got line (%d bytes): %s" %
                          (len(line), line[:60]), flush=True)
                    safe_sendall(conn, encode_frame(
                        data_op, (":" + line).encode()))
                continue
            if opcode == OP_CONT:
                if not frag_open:
                    print("server: ERROR continuation without start",
                          flush=True)
                    return 1
                frag_buf += payload
                frag_open = not fin
                if fin:
                    line = frag_buf.decode("utf-8", "replace")
                    if line != FRAG_JOIN:
                        print("server: ERROR fragmented line mismatch: %r"
                              % line, flush=True)
                        return 1
                    print("server: fragmented message reassembled OK",
                          flush=True)
                    echo_count += 1
                    safe_sendall(conn, encode_frame(
                        data_op, (":" + line).encode()))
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