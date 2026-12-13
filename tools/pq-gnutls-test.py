#!/usr/bin/env python3
"""
pq-gnutls-test.py - PQ key-exchange verification for ScrollZ built
against a leancrypto-enabled GnuTLS (e.g. a private prefix installed
with GnuTLS --with-leancrypto; see tbrplan.md "GnuTLS PQ via
leancrypto").

Server-side design: the test TLS server is restricted to a PQ-only
group list (OpenSSL `Groups = X25519MLKEM768` via OPENSSL_CONF), so a
successful handshake *proves* the client negotiated the hybrid ML-KEM
group - a classical ECDHE fallback is impossible.

Scenarios (ScrollZ driven through a pty, same pattern as
tls-verify-test.py):

  P1  PQ-only server + ScrollZ default priority (SSL_PRIORITY_STRING
      unset)  -> handshake must SUCCEED with full registration, and the
      "SSL: connected ... (group ...)" status line must report an
      ML-KEM hybrid group.  Proves post-quantum KX is the
      out-of-the-box default on a leancrypto-enabled build.
      (Before the PQ-by-default change this scenario asserted the
      opposite - a failed handshake - because PQ was opt-in.)
  P2  PQ-only server + SSL_PRIORITY_STRING=NORMAL:+GROUP-X25519-MLKEM768
      -> handshake succeeds and full registration happens (NICK/USER/
         JOIN/QUIT).  Proves an explicit opt-in priority string still
         works and negotiates the PQ hybrid group.
  P3  unrestricted server + the same priority string
      -> handshake succeeds (control: the priority string parses
         cleanly and the classical path is unharmed).

P2 additionally asserts the client did NOT print "Error setting SSL
priority string" (ScrollZ falls back to the default priority on parse
errors, which would silently disable PQ).

Usage:
    python3 tools/pq-gnutls-test.py [path-to-scrollz]

Exit status: 0 if every scenario passes, 1 otherwise.
Requires: openssl CLI (test cert), a scrollz built with a
leancrypto-enabled GnuTLS.  Python 3 stdlib only.
"""

import json
import os
import pty
import re
import select
import signal
import socket
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_BINARY = os.path.normpath(os.path.join(HERE, '..', 'source', 'scrollz'))

FAILURES = []

# Inline TLS+IRC server, run as a subprocess so each scenario gets its
# own OpenSSL config (OPENSSL_CONF is process-wide in OpenSSL).
SERVER_SRC = r'''
import json, socket, ssl, sys, time
port = int(sys.argv[1]); cert = sys.argv[2]; key = sys.argv[3]
outpath = sys.argv[4]; hs_timeout = float(sys.argv[5]); reg_timeout = float(sys.argv[6])
res = {"handshake": False, "cipher": None, "lines": [], "error": None}
try:
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(cert, key)
    srv = socket.socket()
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("127.0.0.1", port)); srv.listen(1); srv.settimeout(hs_timeout)
    conn, _ = srv.accept()
    conn.settimeout(hs_timeout)
    t = ctx.wrap_socket(conn, server_side=True)
    res["handshake"] = True
    c = t.cipher(); res["cipher"] = c[0] if c else None
    t.sendall(b":test.server 001 tester :Welcome to the ScrollZ test server\r\n")
    t.sendall(b":test.server 376 tester :End of /MOTD command\r\n")
    buf = b""; end = time.time() + reg_timeout
    while time.time() < end and len(res["lines"]) < 4:
        try:
            d = t.recv(4096)
        except Exception:
            break
        if not d:
            break
        buf += d
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            res["lines"].append(line.decode("utf-8", "replace").strip())
    t.close()
except Exception as e:
    res["error"] = repr(e)
finally:
    with open(outpath, "w") as f:
        json.dump(res, f)
'''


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


def make_cert(tmpdir):
    """Self-signed cert for 127.0.0.1 (CN + SAN IP), like fake-irc-server.py."""
    cert = os.path.join(tmpdir, 'cert.pem')
    key = os.path.join(tmpdir, 'key.pem')
    subprocess.run([
        'openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes',
        '-keyout', key, '-out', cert, '-days', '2',
        '-subj', '/CN=127.0.0.1',
        '-addext', 'subjectAltName=IP:127.0.0.1',
    ], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return cert, key


def make_pq_only_conf(tmpdir):
    """OpenSSL config restricting the server to the PQ hybrid group."""
    conf = os.path.join(tmpdir, 'pqonly.cnf')
    with open(conf, 'w') as f:
        f.write(
            "openssl_conf = openssl_init\n"
            "[openssl_init]\n"
            "ssl_conf = ssl_sect\n"
            "[ssl_sect]\n"
            "system_default = system_default_sect\n"
            "[system_default_sect]\n"
            "Groups = X25519MLKEM768\n"
        )
    return conf


def start_server(tmpdir, tag, cert, key, pq_only):
    """Start the TLS+IRC server subprocess; return (proc, result_path, env)."""
    outpath = os.path.join(tmpdir, tag + '.json')
    env = dict(os.environ)
    if pq_only:
        env['OPENSSL_CONF'] = make_pq_only_conf(tmpdir)
    script = os.path.join(tmpdir, tag + '-server.py')
    with open(script, 'w') as f:
        f.write(SERVER_SRC)
    port = free_port()
    proc = subprocess.Popen(
        [sys.executable, script, str(port), cert, key, outpath, '10', '8'],
        env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return proc, outpath, port


def wait_result(proc, outpath, timeout=30):
    """Wait for the server subprocess to finish and return its result dict."""
    end = time.time() + timeout
    while time.time() < end:
        if proc.poll() is not None and os.path.exists(outpath):
            with open(outpath) as f:
                return json.load(f)
        time.sleep(0.2)
    try:
        proc.kill()
    except Exception:
        pass
    return {"handshake": False, "cipher": None, "lines": [],
            "error": "server subprocess timed out"}


def run_client(binary, precmds, server_args):
    """Drive scrollz through a pty; return everything it printed."""
    argv = [binary, '-d', '-q', '-n', '-t']
    pid, fd = pty.fork()
    if pid == 0:
        env = dict(os.environ)
        env['TERM'] = 'xterm'
        try:
            os.execve(argv[0], argv, env)
        except Exception:
            os._exit(127)

    out = []

    def pump(timeout):
        end = time.time() + timeout
        while time.time() < end:
            r, _, _ = select.select([fd], [], [], 0.2)
            if r:
                try:
                    d = os.read(fd, 4096)
                except OSError:
                    return
                if not d:
                    return
                out.append(d)

    time.sleep(1.2)
    pump(0.3)
    for cmd in precmds:
        os.write(fd, (cmd + "\r").encode())
        time.sleep(0.5)
        pump(0.3)
    if server_args is not None:
        os.write(fd, ("/server %s\r" % server_args).encode())
        time.sleep(4.5)
        pump(1.5)
        os.write(fd, b"/join #pq\r")
        time.sleep(1.5)
        pump(1.0)
    os.write(fd, b"/quit\r")
    time.sleep(0.7)
    pump(0.5)
    try:
        os.kill(pid, signal.SIGTERM)
    except ProcessLookupError:
        pass
    try:
        os.waitpid(pid, 0)
    except ChildProcessError:
        pass
    return b''.join(out).decode('utf-8', 'replace')


def strip_ansi(text):
    return re.sub(r'\x1b\[[0-9;]*[A-Za-z]|\x1b\][^\x07]*\x07|\x1b[()][A-Za-z0-9]|\x1b[>=]', '', text)


def check_registration(scenario, res, text):
    lines = res.get('lines') or []
    joined = ' '.join(lines)
    for needed in ('NICK', 'USER', 'JOIN', 'QUIT'):
        if needed not in joined:
            fail(scenario, 'server never saw %s (lines: %r)' % (needed, lines))
    if 'Error setting SSL priority string' in text:
        fail(scenario, 'client reported a priority string parse error '
                       '(PQ would be silently disabled by the fallback)')


def scenario_p1(binary, tmpdir, cert, key):
    log("P1: PQ-only server + default priority -> must succeed (PQ by default)")
    proc, outpath, port = start_server(tmpdir, 'p1', cert, key, pq_only=True)
    text = strip_ansi(run_client(binary,
                                 ['/set SSL_VERIFY_CERTIFICATE OFF'],
                                 '!127.0.0.1 %d' % port))
    res = wait_result(proc, outpath)
    if res.get('handshake') is not True:
        fail('P1', 'PQ-only server rejected the default priority - PQ KX is '
                   'not offered out of the box: %r' % res)
        return
    m = re.search(r'SSL: connected to 127\.0\.0\.1 with \S+ \(group (\S+)\)', text)
    if not m or 'MLKEM' not in m.group(1).upper().replace('-', ''):
        fail('P1', 'default priority did not negotiate an ML-KEM hybrid '
                   'group (status line: %r)' % (m.group(1) if m else None))
    check_registration('P1', res, text)
    log("  P1 done (cipher: %s)" % res.get('cipher'))


def scenario_p2(binary, tmpdir, cert, key):
    log("P2: PQ-only server + +GROUP-X25519-MLKEM768 -> must succeed (PQ KX)")
    proc, outpath, port = start_server(tmpdir, 'p2', cert, key, pq_only=True)
    text = strip_ansi(run_client(binary,
                                 ['/set SSL_VERIFY_CERTIFICATE OFF',
                                  '/set SSL_PRIORITY_STRING NORMAL:+GROUP-X25519-MLKEM768'],
                                 '!127.0.0.1 %d' % port))
    res = wait_result(proc, outpath)
    if res.get('handshake') is not True:
        fail('P2', 'handshake against PQ-only server failed: %r' % res)
        return
    if res.get('cipher') not in ('TLS_AES_128_GCM_SHA256', 'TLS_AES_256_GCM_SHA384',
                                 'TLS_CHACHA20_POLY1305_SHA256'):
        fail('P2', 'unexpected negotiated cipher: %r' % res.get('cipher'))
    check_registration('P2', res, text)
    log("  P2 done (cipher: %s)" % res.get('cipher'))


def scenario_p3(binary, tmpdir, cert, key):
    log("P3: unrestricted server + same priority string -> control, must succeed")
    proc, outpath, port = start_server(tmpdir, 'p3', cert, key, pq_only=False)
    text = strip_ansi(run_client(binary,
                                 ['/set SSL_VERIFY_CERTIFICATE OFF',
                                  '/set SSL_PRIORITY_STRING NORMAL:+GROUP-X25519-MLKEM768'],
                                 '!127.0.0.1 %d' % port))
    res = wait_result(proc, outpath)
    if res.get('handshake') is not True:
        fail('P3', 'handshake against unrestricted server failed: %r' % res)
        return
    check_registration('P3', res, text)
    log("  P3 done (cipher: %s)" % res.get('cipher'))


def main():
    binary = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_BINARY
    if not os.access(binary, os.X_OK):
        print("error: %s is not executable (build it first)" % binary)
        sys.exit(2)
    log("binary: %s" % binary)
    with tempfile.TemporaryDirectory(prefix='sz-pq-gnutls-') as tmpdir:
        cert, key = make_cert(tmpdir)
        scenario_p1(binary, tmpdir, cert, key)
        scenario_p2(binary, tmpdir, cert, key)
        scenario_p3(binary, tmpdir, cert, key)
    if FAILURES:
        log("")
        log("RESULT: %d scenario check(s) FAILED:" % len(FAILURES))
        for scenario, msg in FAILURES:
            log("  [%s] %s" % (scenario, msg))
        sys.exit(1)
    log("")
    log("RESULT: all PQ scenarios PASS")
    sys.exit(0)


if __name__ == '__main__':
    main()