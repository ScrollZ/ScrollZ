#!/usr/bin/env python3
"""
tls-cert-check-test.py - Chunk 7b verification matrix for ScrollZ's
RFC 6125-style certificate name verification (OpenSSL backend).

Chunk 7a made certificate verification fail closed; Chunk 7b makes the
peer NAME check trustworthy.  The old OpenSSL path matched the server
name against the certificate CN with wild_match(), ScrollZ's pattern/
regex matcher (security audit item S2: a CN of "*" matched every
server, and metacharacters in a peer-controlled CN steered the match).
It is replaced by X509_check_host()/X509_check_ip() (SAN-aware, CN only
as fallback, RFC 6125-strict wildcards via NO_PARTIAL_WILDCARDS), and
the GnuTLS mismatch message no longer prints the issuer DN.

This matrix drives the real client (source/scrollz) through a pty, like
tools/tls-verify-test.py, against a test TLS server whose leaf cert is
issued by a test CA that the client trusts via /set SSL_CA_FILE.

Hostname control: glibc removed HOSTALIASES support, so a test-only
LD_PRELOAD shim (tools/tls-hostmap-shim.c, activated with
SZTEST_HOSTMAP=1) maps every non-numeric hostname to 127.0.0.1.  That
lets each scenario connect under a name like "san-ok.test" while the
server listens on loopback.  IP literals and "localhost" pass through
to the real resolver.

Scenarios (all with SSL_VERIFY_CERTIFICATE=ON and the test CA trusted;
"accept" = full registration observed, "reject" = client reports the
mismatch and the server never sees a registration):

  1  san-over-cn        SAN=DNS:san-ok.test + CN=wrong.test, connect
                        san-ok.test        -> accept (SAN wins over CN)
  2  san-mismatch       SAN=DNS:san-bad.test, connect san-ok.test
                        -> reject "does not match"
  3  wildcard-match     SAN=DNS:*.wild.test, connect sub.wild.test
                        -> accept
  4  wildcard-other     SAN=DNS:*.wild.test, connect other.test
                        -> reject (different domain)
  5  wildcard-partial   SAN=DNS:*.wild.test, connect deep.sub.wild.test
                        -> reject (a wildcard matches one label only)
  6  cn-only-match      CN=cnok.test, no SAN, connect cnok.test
                        -> accept (CN fallback, legacy certs)
  7  cn-only-mismatch   CN=cnbad.test, connect cnok.test -> reject
  8  no-name            no CN and no SAN, connect anything.test
                        -> reject (clean fail-closed, no uninitialized CN)
  9  ip-san-match       SAN=IP:127.0.0.1, connect 127.0.0.1 -> accept
 10  ip-san-mismatch    SAN=IP:10.9.8.7, connect 127.0.0.1 -> reject
 11  lone-star-cn       CN=* only (the S2 attack), connect star.test
                        -> reject (old wild_match() matched everything)

Usage:
    python3 tools/tls-cert-check-test.py [path-to-scrollz]

Exit status: 0 if every scenario passes, 1 otherwise.
Requires: openssl, cc (to build the shim), a built source/scrollz.
"""

import os
import pty
import re
import select
import signal
import socket
import ssl
import subprocess
import sys
import tempfile
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_BINARY = os.path.normpath(os.path.join(HERE, '..', 'source', 'scrollz'))
SHIM_SRC = os.path.join(HERE, 'tls-hostmap-shim.c')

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


def build_shim(tmpdir):
    """Compile tools/tls-hostmap-shim.c; return the .so path."""
    so = os.path.join(tmpdir, 'tls-hostmap-shim.so')
    r = subprocess.run(['gcc', '-shared', '-fPIC', '-o', so, SHIM_SRC, '-ldl'],
                       capture_output=True, text=True)
    if r.returncode != 0:
        raise RuntimeError("shim build failed: %s" % r.stderr.strip())
    return so


def run(cmd):
    return subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL,
                          stderr=subprocess.DEVNULL)


def make_ca(tmpdir):
    """Self-signed test CA the client will trust via SSL_CA_FILE."""
    run(['openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes',
         '-keyout', os.path.join(tmpdir, 'ca.key'),
         '-out', os.path.join(tmpdir, 'ca.pem'), '-days', '2',
         '-subj', '/CN=ScrollZ Test CA',
         '-addext', 'basicConstraints=critical,CA:TRUE'])
    return os.path.join(tmpdir, 'ca.pem')


def make_leaf(tmpdir, serial, subj, san):
    """Leaf signed by the test CA.  san: None or e.g. 'DNS:foo' / 'IP:1.2.3.4'."""
    base = os.path.join(tmpdir, 'leaf%d' % serial)
    run(['openssl', 'req', '-new', '-newkey', 'rsa:2048', '-nodes',
         '-keyout', base + '.key', '-out', base + '.csr', '-subj', subj])
    ext = base + '.ext'
    with open(ext, 'w') as f:
        if san:
            f.write('subjectAltName=%s\n' % san)
        f.write('basicConstraints=CA:FALSE\n')
    run(['openssl', 'x509', '-req', '-in', base + '.csr',
         '-CA', os.path.join(tmpdir, 'ca.pem'),
         '-CAkey', os.path.join(tmpdir, 'ca.key'),
         '-set_serial', str(serial), '-days', '2', '-sha256',
         '-extfile', ext, '-out', base + '.pem'])
    return base + '.pem', base + '.key'


def tls_server(port, cert, key, hs_timeout=10, reg_timeout=9):
    """One-shot TLS server in a thread; fill the results dict (as in
    tools/tls-verify-test.py)."""
    results = {}
    ready = threading.Event()

    def server_thread():
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        try:
            ctx.load_cert_chain(cert, key)
        except Exception as e:
            results['ctx_error'] = str(e)
            ready.set()
            return
        srv = socket.socket()
        srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        srv.bind(('127.0.0.1', port))
        srv.listen(1)
        srv.settimeout(hs_timeout)
        ready.set()
        try:
            conn, _ = srv.accept()
        except socket.timeout:
            results['accepted'] = False
            srv.close()
            return
        results['accepted'] = True
        conn.settimeout(hs_timeout)
        try:
            t = ctx.wrap_socket(conn, server_side=True)
            results['handshake'] = True
            t.sendall(b":test.server 001 tester :Welcome to the ScrollZ test server\r\n")
            t.sendall(b":test.server 376 tester :End of /MOTD command\r\n")
            buf = b''
            lines = []
            end = time.time() + reg_timeout
            while time.time() < end:
                try:
                    d = t.recv(4096)
                except (socket.timeout, OSError):
                    break
                if not d:
                    break
                buf += d
                while b'\n' in buf:
                    line, buf = buf.split(b'\n', 1)
                    lines.append(line.decode('utf-8', 'replace').strip())
                if len(lines) >= 4:
                    time.sleep(0.5)
                    break
            results['lines'] = lines
            try:
                t.close()
            except OSError:
                pass
        except Exception as e:
            if 'handshake' not in results:
                results['handshake'] = False
            results['error'] = str(e)
        finally:
            srv.close()

    th = threading.Thread(target=server_thread, daemon=True)
    th.start()
    ready.wait(5)
    return results, th


def run_client(binary, env_extra, precmds, server_args=None):
    """Drive scrollz through a pty; return everything it printed
    (same pattern as tools/tls-verify-test.py)."""
    argv = [binary, '-d', '-q', '-n', '-t']
    pid, fd = pty.fork()
    if pid == 0:
        env = dict(os.environ)
        env['TERM'] = 'xterm'
        env.update(env_extra)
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
        os.write(fd, b"/join #certcheck\r")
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


def squash(text):
    """Whitespace-free form: pty/screen wrapping may split the message
    across lines, so compare with all whitespace removed."""
    return re.sub(r'\s+', '', text)


# (name, leaf subject, SAN, connect-as name, expect_accept)
SCENARIOS = [
    ("san-over-cn",       "/O=ScrollZ Test/CN=wrong.test", "DNS:san-ok.test",  "san-ok.test",        True),
    ("san-mismatch",      "/O=ScrollZ Test",               "DNS:san-bad.test", "san-ok.test",        False),
    ("wildcard-match",    "/O=ScrollZ Test",               "DNS:*.wild.test",  "sub.wild.test",      True),
    ("wildcard-other",    "/O=ScrollZ Test",               "DNS:*.wild.test",  "other.test",         False),
    ("wildcard-partial",  "/O=ScrollZ Test",               "DNS:*.wild.test",  "deep.sub.wild.test", False),
    ("cn-only-match",     "/O=ScrollZ Test/CN=cnok.test",  None,               "cnok.test",          True),
    ("cn-only-mismatch",  "/O=ScrollZ Test/CN=cnbad.test", None,               "cnok.test",          False),
    ("no-name",           "/O=ScrollZ Test",               None,               "anything.test",      False),
    ("ip-san-match",      "/O=ScrollZ Test",               "IP:127.0.0.1",     "127.0.0.1",          True),
    ("ip-san-mismatch",   "/O=ScrollZ Test",               "IP:10.9.8.7",      "127.0.0.1",          False),
    ("lone-star-cn",      "/O=ScrollZ Test/CN=*",          None,               "star.test",          False),
]


def scenario(binary, tmpdir, shim, ca, name, subj, san, connect_as, expect_accept):
    log("%s: connect as %s (cert: %s%s) -> expect %s" % (
        name, connect_as, subj,
        (" + " + san) if san else "",
        "accept" if expect_accept else "reject"))
    port = free_port()
    cert, key = make_leaf(tmpdir, scenario.serial, subj, san)
    scenario.serial += 1
    # Rejected clients never register: a short window is proof enough
    # (registration lines would arrive within a second of the handshake).
    results, th = tls_server(port, cert, key,
                             reg_timeout=9 if expect_accept else 3)
    if 'ctx_error' in results:
        fail(name, 'server ctx error: %s' % results['ctx_error'])
        return
    text = strip_ansi(run_client(
        binary,
        {'LD_PRELOAD': shim, 'SZTEST_HOSTMAP': '1'},
        ['/set SSL_VERIFY_CERTIFICATE ON', '/set SSL_CA_FILE %s' % ca],
        '!%s %d' % (connect_as, port)))
    th.join(20)

    sq = squash(text)
    lines = results.get('lines') or []
    if expect_accept:
        joined = ' '.join(lines)
        for needed in ('NICK', 'USER', 'JOIN', 'QUIT'):
            if needed not in joined:
                fail(name, 'server never saw %s (lines: %r)' % (needed, lines))
        if 'doesnotmatch' in sq:
            fail(name, 'accepted connection still printed a mismatch')
        if 'Connectionclosedfrom' in sq:
            fail(name, 'accepted connection was closed by the client')
        if results.get('handshake') is not True:
            fail(name, 'server did not complete the TLS handshake: %s'
                 % results.get('error'))
    else:
        if 'doesnotmatch' not in sq:
            fail(name, 'expected a "... does not match" rejection in client output')
        if 'Connectionclosedfrom' not in sq:
            fail(name, 'expected "Connection closed from ..." in client output')
        if results.get('handshake') is not True:
            fail(name, 'rejection must happen at the cert stage, after a '
                       'successful handshake: %s' % results.get('error'))
        if lines:
            fail(name, 'rejected connection still registered: %r' % lines)
    log("  %s done" % name)


scenario.serial = 100


def main():
    binary = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_BINARY
    if not os.access(binary, os.X_OK):
        print("error: %s is not executable (build it first: cd source && make)" % binary)
        sys.exit(2)
    log("binary: %s" % binary)
    try:
        with tempfile.TemporaryDirectory(prefix='sz-tls-cert-') as tmpdir:
            shim = build_shim(tmpdir)
            ca = make_ca(tmpdir)
            for (name, subj, san, connect_as, expect_accept) in SCENARIOS:
                scenario(binary, tmpdir, shim, ca, name, subj, san,
                         connect_as, expect_accept)
    except RuntimeError as e:
        print("error: %s" % e)
        sys.exit(2)
    if FAILURES:
        log("")
        log("RESULT: %d scenario check(s) FAILED:" % len(FAILURES))
        for name, msg in FAILURES:
            log("  [%s] %s" % (name, msg))
        sys.exit(1)
    log("")
    log("RESULT: all Chunk 7b scenarios PASS")
    sys.exit(0)


if __name__ == '__main__':
    main()