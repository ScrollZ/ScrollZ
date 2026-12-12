#!/usr/bin/env python3
"""
pq-tls-test.py - Chunk 8a verification of hybrid post-quantum key exchange
on the OpenSSL backend (tbrplan.md, security audit finding S9).

ScrollZ sets no group list and no cipher list on its SSL contexts, so
OpenSSL's defaults apply.  This harness proves what those defaults
negotiate, using tools/pq-tls-probe.c driven in both roles:

  S1  TLS 1.3 peer
      -> X25519MLKEM768 (hybrid ML-KEM-768 + X25519, RFC 9794) is
         negotiated BY DEFAULT by OpenSSL >= 3.5, and reported by both
         endpoints.  The client side runs ScrollZ's exact
         login_to_server() OpenSSL setup, so this is what the real
         client negotiates.  If this ever regresses, the fallback per
         the plan is an explicit SSL_CTX_set1_groups_list() policy
         (PQ group first) - see tbrplan.md Chunk 8a.

  S2  TLS 1.2 peer
      -> a classical ECDHE group (no ML-KEM) is negotiated without
         errors: post-quantum key exchange is TLS 1.3-only in TLS, and
         ScrollZ keeps minimum TLS 1.2, so TLS 1.2 sessions simply do
         not use PQ.

Usage:
    python3 tools/pq-tls-test.py

Exit status: 0 if every scenario passes, 1 otherwise.
Requires: openssl (for the test cert), gcc, libssl-dev.
"""

import os
import re
import socket
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
PROBE_SRC = os.path.join(HERE, 'pq-tls-probe.c')
PROBE_BIN = '/tmp/scrollz-pq-tls-probe'
CERT = '/tmp/scrollz-pq-tls-cert.pem'
KEY = '/tmp/scrollz-pq-tls-key.pem'

# X25519MLKEM768: hybrid ML-KEM-768 + X25519 (RFC 9794), the OpenSSL
# >= 3.5 default for TLS 1.3.
EXPECTED_PQ_GROUP = 'X25519MLKEM768'

FAILURES = []


def log(msg):
    print(msg, flush=True)


def fail(scenario, msg):
    FAILURES.append((scenario, msg))
    log("  FAIL [%s]: %s" % (scenario, msg))


def free_port():
    s = socket.socket()
    s.bind(('127.0.0.1', 0))
    port = s.getsockname()[1]
    s.close()
    return port


def ensure_cert():
    """Self-signed cert for 127.0.0.1, generated once via openssl CLI
    (same approach as fake-irc-server.py / wss-test-server.py)."""
    if os.path.exists(CERT) and os.path.exists(KEY):
        return CERT, KEY
    subprocess.run(
        ["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
         "-keyout", KEY, "-out", CERT, "-days", "2",
         "-subj", "/CN=127.0.0.1",
         "-addext", "subjectAltName=IP:127.0.0.1"],
        check=True, capture_output=True)
    return CERT, KEY


def build_probe():
    """Compile the probe; exits on failure."""
    cmd = ["gcc", "-std=gnu17", "-Wall", "-Wextra", "-o", PROBE_BIN,
           PROBE_SRC, "-lssl", "-lcrypto"]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        log("build failed: %s" % r.stderr)
        sys.exit(1)
    return PROBE_BIN


def parse_probe_output(text):
    """KEY=value lines -> dict.  First occurrence wins."""
    out = {}
    for line in text.splitlines():
        m = re.match(r'^([A-Z][A-Z0-9_-]*)=(.*)$', line.strip())
        if m and m.group(1) not in out:
            out[m.group(1)] = m.group(2)
    return out


def run_scenario(name, min_ver, max_ver, expect):
    """Run one client/server scenario.

    expect keys: version, group (exact match on both sides),
    group_is_pq, group_not_pq, cipher_has_ecdhe.
    """
    cert, key = ensure_cert()
    port = free_port()
    before = len(FAILURES)

    log("  %s:" % name)
    server = None
    try:
        server = subprocess.Popen(
            [PROBE_BIN, 'server', str(port), cert, key, min_ver, max_ver],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        # Wait for the server to be listening.
        deadline = time.time() + 10
        ready = False
        while time.time() < deadline:
            line = server.stdout.readline()
            if not line:
                break
            if line.startswith('READY'):
                ready = True
                break
        if not ready:
            fail(name, "server did not become ready")
            return
        client = subprocess.run(
            [PROBE_BIN, 'client', str(port)],
            capture_output=True, text=True, timeout=30)
        server_out, server_err = server.communicate(timeout=30)
    except subprocess.TimeoutExpired:
        fail(name, "timeout waiting for probe")
        if server:
            server.kill()
        return
    finally:
        if server and server.poll() is None:
            server.kill()

    c = parse_probe_output(client.stdout)
    s = parse_probe_output(server_out)

    log("    client: version=%s cipher=%s group=%s"
        % (c.get('VERSION'), c.get('CIPHER'), c.get('GROUP')))
    log("    server: version=%s cipher=%s group=%s"
        % (s.get('VERSION'), s.get('CIPHER'), s.get('GROUP')))
    if client.returncode != 0:
        fail(name, "client handshake failed: %s"
             % (client.stderr.strip() or c.get('RESULT')))
        return
    if server.returncode != 0:
        fail(name, "server handshake failed: %s"
             % (server_err.strip() or s.get('RESULT')))
        return

    version = c.get('VERSION', '')
    group = c.get('GROUP', '')
    cipher = c.get('CIPHER', '')

    if version != expect['version']:
        fail(name, "client negotiated %s, expected %s"
             % (version, expect['version']))
    if 'group' in expect and group != expect['group']:
        fail(name, "client negotiated group %s, expected %s"
             % (group, expect['group']))
    if expect.get('group_is_pq') and 'MLKEM' not in group:
        fail(name, "no post-quantum group negotiated (got %s); OpenSSL "
             "default changed - add an explicit SSL_CTX_set1_groups_list() "
             "policy (PQ group first) per tbrplan.md Chunk 8a" % group)
    if expect.get('group_not_pq') and 'MLKEM' in group:
        fail(name, "post-quantum group %s negotiated on TLS 1.2 - "
             "unexpected" % group)
    if expect.get('cipher_has_ecdhe') and 'ECDHE' not in cipher:
        fail(name, "cipher %s has no ECDHE key exchange" % cipher)
    # Server must agree on the group (independent endpoint confirmation).
    if 'group' in expect and s.get('GROUP') != expect['group']:
        fail(name, "server reports group %s, expected %s"
             % (s.get('GROUP'), expect['group']))
    if len(FAILURES) == before:
        log("    PASS")


def main():
    log("pq-tls-test.py - hybrid ML-KEM key exchange verification "
        "(Chunk 8a)")
    build_probe()

    # S1: TLS 1.3 peer -> hybrid ML-KEM group by default.
    run_scenario('S1 TLS 1.3 -> %s' % EXPECTED_PQ_GROUP,
                 '1.3', '1.3',
                 {'version': 'TLSv1.3', 'group': EXPECTED_PQ_GROUP,
                  'group_is_pq': True})

    # S2: TLS 1.2 peer -> classical ECDHE, no PQ, no errors.
    run_scenario('S2 TLS 1.2 -> classical ECDHE (no PQ)',
                 '1.2', '1.2',
                 {'version': 'TLSv1.2', 'group_not_pq': True,
                  'cipher_has_ecdhe': True})

    if FAILURES:
        log("")
        log("RESULT: FAIL (%d)" % len(FAILURES))
        for scen, msg in FAILURES:
            log("  [%s] %s" % (scen, msg))
        return 1
    log("")
    log("RESULT: PASS - OpenSSL negotiates %s by default on TLS 1.3; "
        "TLS 1.2 stays classical ECDHE" % EXPECTED_PQ_GROUP)
    return 0


if __name__ == '__main__':
    sys.exit(main())