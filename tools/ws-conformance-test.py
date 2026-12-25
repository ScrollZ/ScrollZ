#!/usr/bin/env python3
"""
ws-conformance-test.py - RFC 6455 / IRCv3 websocket conformance checks for
the ScrollZ WebSocket client core (source/websocket.c).

Each scenario starts a one-shot fake server on 127.0.0.1, runs the small
C harness tools/ws-conformance-test.c against it and checks both what the
client printed and what the server observed on the wire.

  hs-ext         101 carrying Sec-WebSocket-Extensions     -> rejected
  hs-proto       101 selecting a subprotocol never offered -> rejected
  hs-path        custom request path is sent verbatim      -> accepted
  hs-badpath     path with a space                         -> rejected locally
  hs-timeout     server never answers the upgrade          -> times out
  rd-pipelined   first data frame sent together with the 101 -> delivered
  rd-utf8-ok     text frame with valid UTF-8               -> delivered
  rd-utf8-bad    text frame with invalid UTF-8             -> close 1007
  rd-ctl-frag    fragmented PING (FIN=0)                   -> close 1002
  rd-close-echo  close 1001                                -> echoed 1001
  rd-close-1     close frame with a 1-byte payload         -> close 1002
  rd-close-code  close with reserved status 1005           -> close 1002
  rd-partial     half a frame, then silence                -> read gives up
                 after ~1 s without closing the connection
  tx-latin1      text.ircv3.net: a Latin-1 line            -> sent as UTF-8

Usage: python3 tools/ws-conformance-test.py
Needs: gcc.  Exit status 0 when every scenario passes.
"""

import base64
import hashlib
import os
import socket
import struct
import subprocess
import sys
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HARNESS = "/tmp/ws-conformance-harness"
GUID = b"258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
BINARY, TEXT = "binary.ircv3.net", "text.ircv3.net"

failures = 0


def check(name, cond, detail=""):
    global failures
    print("%s: %s %s" % ("PASS" if cond else "FAIL", name,
                         "" if cond else "(%s)" % detail))
    if not cond:
        failures += 1


def frame(op, payload=b"", fin=True):
    """Server-to-client frame (unmasked)."""
    head = bytes([(0x80 if fin else 0) | op])
    n = len(payload)
    if n < 126:
        head += bytes([n])
    elif n < 65536:
        head += bytes([126]) + struct.pack(">H", n)
    else:
        head += bytes([127]) + struct.pack(">Q", n)
    return head + payload


def read_frames(conn, wait=3.0):
    """Collect (opcode, payload) from the client's masked frames until
    EOF / timeout."""
    conn.settimeout(wait)
    buf = b""
    try:
        while True:
            d = conn.recv(4096)
            if not d:
                break
            buf += d
    except (socket.timeout, ConnectionError):
        pass
    out = []
    while len(buf) >= 2:
        op, ln = buf[0] & 0x0F, buf[1] & 0x7F
        i = 2
        if ln == 126:
            ln = struct.unpack(">H", buf[2:4])[0]
            i = 4
        if buf[1] & 0x80:
            mask = buf[i:i + 4]
            i += 4
            body = bytes(b ^ mask[k & 3] for k, b in enumerate(buf[i:i + ln]))
        else:
            body = buf[i:i + ln]
        out.append((op, body))
        buf = buf[i + ln:]
    return out


class Server(threading.Thread):
    def __init__(self, handler, respond=True, hold=20):
        super().__init__(daemon=True)
        self.handler, self.respond, self.hold = handler, respond, hold
        self.sock = socket.socket()
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind(("127.0.0.1", 0))
        self.sock.listen(1)
        self.port = self.sock.getsockname()[1]
        self.request = b""
        self.frames = []
        self.hdrs = {}

    def run(self):
        conn, _ = self.sock.accept()
        conn.settimeout(20)
        buf = b""
        while b"\r\n\r\n" not in buf:
            d = conn.recv(4096)
            if not d:
                return
            buf += d
        self.request = buf
        for line in buf.split(b"\r\n")[1:]:
            if b":" in line:
                k, v = line.split(b":", 1)
                self.hdrs[k.strip().lower()] = v.strip()
        if self.respond:
            self.handler(self, conn)
        else:
            time.sleep(self.hold)
        conn.close()

    def accept_resp(self, proto=BINARY, extra=""):
        key = self.hdrs[b"sec-websocket-key"]
        acc = base64.b64encode(hashlib.sha1(key + GUID).digest()).decode()
        r = ("HTTP/1.1 101 Switching Protocols\r\n"
             "Upgrade: websocket\r\nConnection: Upgrade\r\n"
             "Sec-WebSocket-Accept: %s\r\n" % acc)
        if proto:
            r += "Sec-WebSocket-Protocol: %s\r\n" % proto
        return (r + extra + "\r\n").encode()


def run_harness(srv, *args, timeout=40):
    srv.start()
    t0 = time.time()
    p = subprocess.run([HARNESS, args[0], "127.0.0.1", str(srv.port)] +
                       list(args[1:]), capture_output=True, text=True,
                       timeout=timeout)
    return p.stdout.strip(), time.time() - t0


def close_code(frames):
    for op, body in frames:
        if op == 8 and len(body) >= 2:
            return struct.unpack(">H", body[:2])[0]
    return None


# ---- handshake scenarios -------------------------------------------------

def h_ext(s, c):
    c.sendall(s.accept_resp(
        extra="Sec-WebSocket-Extensions: permessage-deflate\r\n"))


def h_proto(s, c):
    c.sendall(s.accept_resp(proto="chat.example"))


def h_ok(s, c):
    c.sendall(s.accept_resp())


def t_hs():
    out, _ = run_harness(Server(h_ext), "hs")
    check("hs-ext", "rc=-1" in out, out)
    out, _ = run_harness(Server(h_proto), "hs")
    check("hs-proto", "rc=-1" in out, out)

    s = Server(h_ok)
    out, _ = run_harness(s, "hs", "/webirc/websocket/")
    check("hs-path", "rc=0" in out and
          s.request.startswith(b"GET /webirc/websocket/ HTTP/1.1\r\n"),
          "%s / %r" % (out, s.request[:60]))

    s = Server(h_ok)
    s.start()           # the client must refuse before sending anything
    p = subprocess.run([HARNESS, "hs", "127.0.0.1", str(s.port), "/a b"],
                       capture_output=True, text=True, timeout=20)
    check("hs-badpath", "rc=-1" in p.stdout and s.request == b"", p.stdout)

    out, dt = run_harness(Server(None, respond=False), "hs")
    check("hs-timeout", "rc=-1" in out and 10 < dt < 25,
          "%s after %.1fs" % (out, dt))


# ---- read-path scenarios --------------------------------------------------

def scenario(name, handler, expect_out, expect_close=None):
    s = Server(handler)
    out, _ = run_harness(s, "read")
    ok = expect_out in out
    if expect_close is not None:
        ok = ok and close_code(s.frames) == expect_close
    check(name, ok, "%s frames=%r" % (out, s.frames))


def h_pipelined(s, c):
    c.sendall(s.accept_resp() + frame(2, b":srv NOTICE * :pipelined"))
    s.frames = read_frames(c, 2)


def h_utf8_ok(s, c):
    c.sendall(s.accept_resp(proto=TEXT) + frame(1, "café".encode()))
    s.frames = read_frames(c, 2)


def h_utf8_bad(s, c):
    c.sendall(s.accept_resp(proto=TEXT) + frame(1, b"bad \xc3\x28 utf8"))
    s.frames = read_frames(c, 3)


def h_ctl_frag(s, c):
    c.sendall(s.accept_resp() + frame(9, b"x", fin=False))
    s.frames = read_frames(c, 3)


def h_close_echo(s, c):
    c.sendall(s.accept_resp() + frame(8, struct.pack(">H", 1001) + b"bye"))
    s.frames = read_frames(c, 3)


def h_close_1(s, c):
    c.sendall(s.accept_resp() + frame(8, b"\x03"))
    s.frames = read_frames(c, 3)


def h_close_code(s, c):
    c.sendall(s.accept_resp() + frame(8, struct.pack(">H", 1005)))
    s.frames = read_frames(c, 3)


def h_partial(s, c):
    c.sendall(s.accept_resp() + frame(2, b"x" * 50)[:20])
    s.frames = read_frames(c, 3)


def t_read():
    scenario("rd-pipelined", h_pipelined,
             "r=24 state=2 line=:srv NOTICE * :pipelined")
    scenario("rd-utf8-ok", h_utf8_ok, "r=5 state=2 line=café")
    scenario("rd-utf8-bad", h_utf8_bad, "r=-1 state=4", 1007)
    scenario("rd-ctl-frag", h_ctl_frag, "r=-1 state=4", 1002)
    scenario("rd-close-echo", h_close_echo, "r=0", 1001)
    scenario("rd-close-1", h_close_1, "r=-1", 1002)
    scenario("rd-close-code", h_close_code, "r=0", 1002)

    s = Server(h_partial)
    out, dt = run_harness(s, "read")
    check("rd-partial", "r=-1 state=2" in out and 0.8 < dt < 4,
          "%s after %.1fs" % (out, dt))


def t_send():
    def h(s, c):
        c.sendall(s.accept_resp(proto=TEXT))
        s.frames = read_frames(c, 1.5)
        c.sendall(frame(8, struct.pack(">H", 1000)))

    s = Server(h)
    out, _ = run_harness(s, "send")
    texts = [b for op, b in s.frames if op == 1]
    check("tx-latin1", texts == ["PRIVMSG #c :café".encode()],
          "%s %r" % (out, s.frames))


def main():
    r = subprocess.run(["gcc", "-std=gnu17", "-Wall", "-I" + ROOT + "/include",
                        "-DHAVE_CONFIG_H", "-o", HARNESS,
                        ROOT + "/tools/ws-conformance-test.c",
                        ROOT + "/source/websocket.c",
                        ROOT + "/source/sha-1.c"],
                       capture_output=True, text=True)
    if r.returncode:
        print(r.stderr)
        return 1
    t_hs()
    t_read()
    t_send()
    print("\n%s" % ("all WebSocket conformance scenarios passed" if not failures
                    else "%d scenario(s) FAILED" % failures))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
