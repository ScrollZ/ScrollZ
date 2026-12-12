#!/usr/bin/env python3
"""Minimal fake IRC server for ScrollZ regression testing (no WebSocket).

Speaks just enough plain IRC for a client to connect, register and
join a channel -- used to verify that the plain-TCP and the classic
SSL (OpenSSL `!host` prefix) connection paths still work after the
WebSocket integration (Phase 2-5 of doc/websocket-plan.md).

Usage:
  python3 fake-irc-server.py [port]            plain TCP, default 9003
  python3 fake-irc-server.py [port] --tls      TLS, default 9445

The server waits for NICK and USER, sends a welcome burst (001/002/376),
then echoes JOINs and expects a final QUIT.  It exits 0 only if NICK,
USER, JOIN and QUIT were all received as raw unframed lines (in TLS
mode, inside the TLS session) -- i.e. no WebSocket framing leaked into
the classic paths.  Any other line is logged but tolerated.

Python 3 stdlib only; the TLS cert is a self-signed 127.0.0.1 cert
generated once via the openssl CLI (same approach as
tools/wss-test-server.py).
"""

import os
import socket
import ssl
import subprocess
import sys
import time

CERT = "/tmp/scrollz-fake-irc-cert.pem"
KEY = "/tmp/scrollz-fake-irc-key.pem"
TIMEOUT = 30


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


def recv_line(conn):
    """One LF- or CRLF-terminated line, or None on EOF/timeout.

    ScrollZ terminates its plain/SSL server lines with a bare LF
    (strmcat(lbuf, "\n") in send_to_server()); real servers use CRLF,
    so accept both and strip any CR.
    """
    buf = b""
    while not buf.endswith(b"\n"):
        d = conn.recv(1)
        if not d:
            return None
        buf += d
        if len(buf) > 4096:  # garbage/frames: bail out as unparseable
            return buf.decode("utf-8", "replace")
    return buf.decode("utf-8", "replace").rstrip("\r\n")


def serve(conn, tls):
    """Run the registration flow; return True if all four commands seen."""
    seen = {"NICK": False, "USER": False, "JOIN": False, "QUIT": False}
    nick = "testnick"
    conn.settimeout(TIMEOUT)

    # wait for NICK + USER
    deadline = time.time() + TIMEOUT
    while time.time() < deadline and not (seen["NICK"] and seen["USER"]):
        line = recv_line(conn)
        if line is None:
            print("server: EOF while waiting for registration", flush=True)
            return False
        print("server: <- %r" % line, flush=True)
        cmd = line.split(" ", 1)[0].upper() if line else ""
        if cmd == "NICK" and len(line.split(" ", 1)) > 1:
            nick = line.split(" ", 1)[1].strip()
            seen["NICK"] = True
        elif cmd == "USER":
            seen["USER"] = True

    # welcome burst
    burst = (":test.server 001 %s :Welcome to the fake IRC network\r\n"
             ":test.server 002 %s :Your host is test.server\r\n"
             ":test.server 376 %s :End of MOTD\r\n" % (nick, nick, nick))
    conn.sendall(burst.encode())
    print("server: welcome burst sent for nick %s" % nick, flush=True)

    # command phase until QUIT/EOF/timeout
    deadline = time.time() + TIMEOUT
    while time.time() < deadline:
        line = recv_line(conn)
        if line is None:
            break
        print("server: <- %r" % line, flush=True)
        parts = line.split(" ", 1)
        cmd = parts[0].upper() if parts else ""
        if cmd == "JOIN":
            seen["JOIN"] = True
            chan = parts[1].split(" ")[0] if len(parts) > 1 else "#?"
            conn.sendall((":%s!u@h JOIN %s\r\n"
                          ":test.server 366 %s %s :End of /NAMES list\r\n"
                          % (nick, chan, nick, chan)).encode())
        elif cmd == "QUIT":
            seen["QUIT"] = True
            break

    print("server: saw NICK=%s USER=%s JOIN=%s QUIT=%s"
          % (seen["NICK"], seen["USER"], seen["JOIN"], seen["QUIT"]),
          flush=True)
    return all(seen.values())


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("-")]
    tls = "--tls" in sys.argv[1:]
    port = int(args[0]) if args else (9445 if tls else 9003)

    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("127.0.0.1", port))
    srv.listen(1)
    print("server: listening on 127.0.0.1:%d (%s)"
          % (port, "TLS" if tls else "plain TCP"), flush=True)

    plain, addr = srv.accept()
    print("server: connection from %s" % (addr,), flush=True)
    conn = plain
    if tls:
        cert, key = ensure_cert()
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.load_cert_chain(cert, key)
        try:
            conn = ctx.wrap_socket(plain, server_side=True)
        except ssl.SSLError as e:
            print("server: TLS handshake failed: %s" % e, flush=True)
            plain.close()
            srv.close()
            return 1
    try:
        ok = serve(conn, tls)
    finally:
        try:
            conn.close()
        except OSError:
            pass
        srv.close()

    print("server: %s" % ("PASS" if ok else "FAIL"), flush=True)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())