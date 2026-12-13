#!/usr/bin/env python3
"""
wss-gnutls-test.py — GnuTLS wss:// retry harness (tbrplan.md follow-up
to commit 1cb2882, which fixed the same retry gap on the classic TLS
read path in SSL_dgets()).

Regression coverage for the WebSocket/GnuTLS glue: on a GnuTLS build
gnutls_record_recv() routinely returns GNUTLS_E_AGAIN right after the
TLS handshake (the TLS 1.3 multi-record post-handshake flight: server
Finished / NewSessionTicket records) and also on partial TLS records.
GnuTLS signals these as negative error codes and never sets errno, so
the ws_gnutls_read()/ws_gnutls_write() adapters in server.c now map
GNUTLS_E_AGAIN / GNUTLS_E_INTERRUPTED onto errno == EINTR — the retry
convention websocket.c already implements — instead of letting the
WebSocket core tear the connection down.

Before the fix, the first post-handshake AGAIN was fatal and *every*
wss:// connection died during the HTTP 101 upgrade:

    WebSocket: handshake read failed: Operation now in progress

Scenarios (framing from tools/wss-test-server.py):

  S1 burst         everything in one flight right after the upgrade —
                   the natural TLS 1.3 condition that reproduces the
                   pre-fix failure deterministically
  S2 split-101     the HTTP 101 response split across two TLS records,
                   so the handshake read loop sees a short read between
                   the header records
  S3 byte-dribble  the first data frame sent one TLS record per byte,
                   forcing ws_read_line() to accumulate a partial frame
                   across many short TLS reads

The real client (source/scrollz) is driven through a pty; the pty
machinery, log()/fail()/FAILURES and strip_ansi() are reused from
tls-verify-test.py.

Note: the retry behaviour under test is GnuTLS-specific.  On an
OpenSSL-built binary the scenarios still pass but exercise the
(unchanged) OpenSSL transport, so the harness reports SKIP rather than
false confidence unless the binary links libgnutls.

Usage: python3 tools/wss-gnutls-test.py [path-to-scrollz]

Requires: openssl (for the test cert), a built source/scrollz.
"""

import importlib.util
import os
import subprocess
import sys
import threading

HERE = os.path.dirname(os.path.abspath(__file__))

# tls-verify-test.py has a dash in the name: load it by path.  It is
# import-safe (main() is behind __name__ == '__main__').
_spec = importlib.util.spec_from_file_location(
    "tlsv", os.path.join(HERE, "tls-verify-test.py"))
tv = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(tv)

log = tv.log
fail = tv.fail
FAILURES = tv.FAILURES

WSS_SERVER = os.path.join(HERE, "wss-test-server.py")


def is_gnutls_build(binary):
    """True/False if ldd can tell us, None if it cannot be determined."""
    try:
        r = subprocess.run(["ldd", binary], capture_output=True,
                           text=True, timeout=10)
    except (OSError, subprocess.TimeoutExpired):
        return None
    if r.returncode != 0:
        return None
    return "libgnutls" in r.stdout


def run_scenario(name, binary, mode):
    """One wss:// session against wss-test-server.py in the given mode."""
    port = tv.free_port()
    log("--- %s (wss-test-server.py --mode %s, port %d) ---" % (name, mode, port))

    proc = subprocess.Popen(
        [sys.executable, WSS_SERVER, str(port), "--mode", mode],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    lines = []
    ready = threading.Event()

    def reader():
        for ln in proc.stdout:
            lines.append(ln)
            if "listening" in ln:
                ready.set()

    th = threading.Thread(target=reader, daemon=True)
    th.start()
    if not ready.wait(10):
        fail(name, "test server never started listening")
        proc.kill()
        return

    # /set SSL_VERIFY_CERTIFICATE OFF first (self-signed test cert);
    # SHOW_END_OF_MSGS ON makes the client print the reassembled 376
    # line (it is suppressed by default).  Then run_client() sends
    # /server wss://..., /join #verify, /quit.
    out = tv.run_client(
        binary, {},
        ["/set SSL_VERIFY_CERTIFICATE OFF",
         "/set SHOW_END_OF_MSGS ON"],
        server_args="wss://127.0.0.1:%d" % port)

    try:
        rc = proc.wait(timeout=15)
    except subprocess.TimeoutExpired:
        proc.kill()
        rc = None
    th.join(3)
    server_out = "".join(lines)
    client_out = tv.strip_ansi(out)

    # --- server side: the full session must have completed ---
    if rc != 0:
        fail(name, "test server exited with %s (want 0); output:\n%s"
             % (rc, server_out))
    for needle, why in [
            ("negotiated binary.ircv3.net", "subprotocol not negotiated"),
            ("close frame received", "client sent no WS close frame"),
            ("PONG OK", "client did not answer the WS-level ping"),
            ("masked OK", "client data frames were not masked"),
            ("JOIN #verify", "JOIN line never reached the server"),
            ("QUIT", "QUIT line never reached the server"),
    ]:
        if needle not in server_out:
            fail(name, "%s; server output:\n%s" % (why, server_out))

    # --- client side: connected, MOTD received, no fatal read errors ---
    if ("WebSocket: connected to 127.0.0.1:%d" % port) not in client_out:
        fail(name, "client never completed the WebSocket handshake; "
                   "client output tail:\n%s" % client_out[-1500:])
    if "WebSocket test" not in client_out:
        fail(name, "MOTD line (first post-upgrade data) never reached "
                   "the client; client output tail:\n%s"
             % client_out[-1500:])
    # the fragmented message (two WS frames) must be reassembled into
    # one line and parsed as numeric 376 — proves the frame layer kept
    # stream sync across the split records
    if "End ofMOTD" not in client_out:
        fail(name, "fragmented 376 line not reassembled/displayed; "
                   "client output tail:\n%s" % client_out[-1500:])
    for bad in ["handshake read failed", "read error",
                "not connected to a server", "Connection closed from",
                "server rejected the upgrade",
                "handshake request write failed"]:
        if bad in client_out:
            fail(name, "client reported fatal error %r; client output "
                       "tail:\n%s" % (bad, client_out[-1500:]))


def main():
    binary = sys.argv[1] if len(sys.argv) > 1 else tv.DEFAULT_BINARY
    if not os.access(binary, os.X_OK):
        print("error: %s is not executable (build it first: cd source && make)"
              % binary)
        sys.exit(2)

    gnutls = is_gnutls_build(binary)
    if gnutls is False:
        log("binary %s does not link libgnutls — the wss:// retry gap is "
            "GnuTLS-specific; nothing to verify here (SKIP)." % binary)
        sys.exit(0)

    log("binary: %s%s" % (binary, "" if gnutls else
                          " (ldd unavailable — assuming GnuTLS build)"))
    run_scenario("S1-burst", binary, "burst")
    run_scenario("S2-split-101", binary, "split-101")
    run_scenario("S3-byte-dribble", binary, "byte-dribble")

    if FAILURES:
        log("")
        log("RESULT: %d scenario check(s) FAILED:" % len(FAILURES))
        for scenario, msg in FAILURES:
            log("  [%s] %s" % (scenario, msg))
        sys.exit(1)
    log("")
    log("RESULT: all wss:// GnuTLS retry scenarios PASS")
    sys.exit(0)


if __name__ == "__main__":
    main()