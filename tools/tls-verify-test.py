#!/usr/bin/env python3
"""
tls-verify-test.py - Chunk 7a verification matrix for ScrollZ's fail-closed
TLS certificate verification (OpenSSL backend).

Drives the real client (source/scrollz) through a pty, exactly like the
Phase 5 WebSocket regressions, and checks the five Chunk 7a scenarios:

  S1  SSL_VERIFY_CERTIFICATE=ON  + self-signed cert server
      -> connection rejected with the verification reason
         ("self signed certificate encountered")
  S2  SSL_VERIFY_CERTIFICATE=OFF + self-signed cert server
      -> warning ("Certificate for ... is not valid: ...") but the
         connection proceeds and full registration happens
         (server sees NICK/USER/JOIN/QUIT)
  S3  SSL_VERIFY_CERTIFICATE=ON  + server presenting NO certificate
      -> rejected with "presented no certificate - rejecting".
      The server is an AECDH-only (anonymous) TLS endpoint; ScrollZ sets
      no cipher list, so the client is given an OpenSSL system-default
      config enabling AECDH (CipherString = AECDH:@SECLEVEL=0) - without
      it the handshake itself would fail before reaching the cert check.
      The server confirms the handshake completed, proving the rejection
      happens at the certificate stage, not the handshake.
  S4a /set SSL_CA_FILE <nonexistent>
      -> clear error at set time ("SSL_CA_FILE: cannot open ...")
  S4b /set SSL_CA_FILE <file that opens but is not a valid CA bundle>
      + connect with SSL_VERIFY_CERTIFICATE=ON
      -> "SSL: cannot load CA file ..." and the connection is rejected
         (the server never sees a TLS ClientHello)

Usage:
    python3 tools/tls-verify-test.py [path-to-scrollz]

Exit status: 0 if every scenario passes, 1 otherwise.
Requires: openssl (for the test cert), a built source/scrollz.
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


def make_anon_conf(tmpdir):
    """OpenSSL system-default config enabling AECDH (anonymous) ciphers.

    ScrollZ sets no cipher list, so the system default applies; this is
    the only way to make the handshake succeed against an AECDH-only
    server, letting the test reach the certificate-check stage.
    """
    conf = os.path.join(tmpdir, 'anon.cnf')
    with open(conf, 'w') as f:
        f.write(
            "openssl_conf = openssl_init\n"
            "[openssl_init]\n"
            "ssl_conf = ssl_sect\n"
            "[ssl_sect]\n"
            "system_default = system_default_sect\n"
            "[system_default_sect]\n"
            "CipherString = AECDH:@SECLEVEL=0\n"
        )
    return conf


def make_garbage_ca(tmpdir):
    """A file that fopen() accepts but is not a loadable CA bundle."""
    path = os.path.join(tmpdir, 'garbage.pem')
    with open(path, 'w') as f:
        f.write("this is not a certificate\n")
    return path


def tls_server(port, cert=None, key=None, ciphers=None,
               hs_timeout=10, reg_timeout=9):
    """Run a one-shot TLS server in a thread; fill the results dict.

    results['accepted'], results['handshake'], results['cipher'],
    results['lines'] (raw lines seen after the welcome), results['error'].
    """
    results = {}
    ready = threading.Event()

    def run():
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        try:
            if ciphers:
                ctx.set_ciphers(ciphers)
            else:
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
            ciph = t.cipher()
            results['cipher'] = ciph[0] if ciph else None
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
                    # NICK/USER/JOIN seen; keep briefly for QUIT
                    time.sleep(0.5)
                    break
            results['lines'] = lines
            try:
                t.close()
            except OSError:
                pass
        except Exception as e:
            # A post-handshake failure (e.g. EPIPE when the client was
            # rejected right after the handshake) must not clobber the
            # handshake status; only record it as an error.
            if 'handshake' not in results:
                results['handshake'] = False
            results['error'] = str(e)
        finally:
            srv.close()

    th = threading.Thread(target=run, daemon=True)
    th.start()
    ready.wait(5)
    return results, th


def run_client(binary, env_extra, precmds, server_args=None):
    """Drive scrollz through a pty; return everything it printed.

    If server_args is None, no /server command is sent (for set-time-only
    checks).
    """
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
        os.write(fd, b"/join #verify\r")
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


def wait_server(th, results, timeout=20):
    th.join(timeout)
    return results


def scenario_s1(binary, tmpdir):
    log("S1: verify ON + self-signed cert -> must be rejected")
    port = free_port()
    cert, key = make_cert(tmpdir)
    results, th = tls_server(port, cert, key)
    if 'ctx_error' in results:
        fail('S1', 'server ctx error: %s' % results['ctx_error'])
        return
    text = strip_ansi(run_client(
        binary, {},
        ['/set SSL_VERIFY_CERTIFICATE ON'],
        '!127.0.0.1 %d' % port))
    results = wait_server(th, results)
    if 'self signed certificate encountered' not in text:
        fail('S1', 'expected "self signed certificate encountered" in client output')
    if 'Connection closed from 127.0.0.1' not in text:
        fail('S1', 'expected "Connection closed from 127.0.0.1" in client output')
    if results.get('handshake') is not True:
        fail('S1', 'server did not complete the TLS handshake: %s' % results.get('error'))
    if results.get('lines'):
        fail('S1', 'rejected client still registered: %r' % results['lines'])
    log("  S1 done")


def scenario_s2(binary, tmpdir):
    log("S2: verify OFF + self-signed cert -> warning, then full registration")
    port = free_port()
    cert, key = make_cert(tmpdir)
    results, th = tls_server(port, cert, key)
    if 'ctx_error' in results:
        fail('S2', 'server ctx error: %s' % results['ctx_error'])
        return
    text = strip_ansi(run_client(
        binary, {},
        ['/set SSL_VERIFY_CERTIFICATE OFF'],
        '!127.0.0.1 %d' % port))
    results = wait_server(th, results)
    if 'is not valid' not in text or 'self signed certificate encountered' not in text:
        fail('S2', 'expected "Certificate for ... is not valid: self signed '
                   'certificate encountered" warning in client output')
    lines = results.get('lines') or []
    joined = ' '.join(lines)
    for needed in ('NICK', 'USER', 'JOIN', 'QUIT'):
        if needed not in joined:
            fail('S2', 'server never saw %s (lines: %r)' % (needed, lines))
    if results.get('handshake') is not True:
        fail('S2', 'server did not complete the TLS handshake: %s' % results.get('error'))
    log("  S2 done")


def scenario_s3(binary, tmpdir):
    log("S3: verify ON + server with NO certificate -> must be rejected")
    port = free_port()
    conf = make_anon_conf(tmpdir)
    results, th = tls_server(port, ciphers='AECDH:@SECLEVEL=0')
    if 'ctx_error' in results:
        fail('S3', 'server ctx error: %s' % results['ctx_error'])
        return
    text = strip_ansi(run_client(
        binary, {'OPENSSL_CONF': conf},
        ['/set SSL_VERIFY_CERTIFICATE ON'],
        '!127.0.0.1 %d' % port))
    results = wait_server(th, results)
    if 'presented no certificate - rejecting' not in text:
        fail('S3', 'expected "presented no certificate - rejecting" in client output')
    if results.get('handshake') is not True:
        fail('S3', 'anonymous server did not complete the handshake '
                   '(handshake itself must succeed, then the cert check '
                   'must reject): %s' % results.get('error'))
    if results.get('cipher') != 'AECDH-AES256-SHA':
        fail('S3', 'unexpected negotiated cipher: %r' % results.get('cipher'))
    if results.get('lines'):
        fail('S3', 'rejected anonymous connection still registered: %r' % results['lines'])
    log("  S3 done")


def scenario_s4a(binary, tmpdir):
    log("S4a: /set SSL_CA_FILE <nonexistent> -> clear error at set time")
    missing = os.path.join(tmpdir, 'definitely-not-here.pem')
    text = strip_ansi(run_client(binary, {},
                                 ['/set SSL_CA_FILE %s' % missing]))
    if ('SSL_CA_FILE: cannot open' not in text
            or missing not in text):
        fail('S4a', 'expected "SSL_CA_FILE: cannot open %s" in client output' % missing)
    log("  S4a done")


def scenario_s4b(binary, tmpdir):
    log("S4b: SSL_CA_FILE set to an unloadable file + verify ON -> rejected at connect")
    port = free_port()
    cert, key = make_cert(tmpdir)
    garbage = make_garbage_ca(tmpdir)
    # Client gives up before sending a ClientHello -> short handshake timeout.
    results, th = tls_server(port, cert, key, hs_timeout=5, reg_timeout=1)
    if 'ctx_error' in results:
        fail('S4b', 'server ctx error: %s' % results['ctx_error'])
        return
    text = strip_ansi(run_client(
        binary, {},
        ['/set SSL_VERIFY_CERTIFICATE ON', '/set SSL_CA_FILE %s' % garbage],
        '!127.0.0.1 %d' % port))
    results = wait_server(th, results)
    if 'cannot load CA file' not in text:
        fail('S4b', 'expected "SSL: cannot load CA file ..." in client output')
    if 'SSL_VERIFY_CERTIFICATE is ON' not in text:
        fail('S4b', 'expected "rejecting ... SSL_VERIFY_CERTIFICATE is ON" in client output')
    if results.get('accepted') is not True:
        fail('S4b', 'server never accepted the TCP connection')
    if results.get('handshake'):
        fail('S4b', 'client reached the TLS handshake despite the unloadable '
                    'CA file (must fail closed before ClientHello)')
    log("  S4b done")


def main():
    binary = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_BINARY
    if not os.access(binary, os.X_OK):
        print("error: %s is not executable (build it first: cd source && make)" % binary)
        sys.exit(2)
    log("binary: %s" % binary)
    with tempfile.TemporaryDirectory(prefix='sz-tls-verify-') as tmpdir:
        scenario_s1(binary, tmpdir)
        scenario_s2(binary, tmpdir)
        scenario_s3(binary, tmpdir)
        scenario_s4a(binary, tmpdir)
        scenario_s4b(binary, tmpdir)
    if FAILURES:
        log("")
        log("RESULT: %d scenario check(s) FAILED:" % len(FAILURES))
        for scenario, msg in FAILURES:
            log("  [%s] %s" % (scenario, msg))
        sys.exit(1)
    log("")
    log("RESULT: all Chunk 7a scenarios PASS")
    sys.exit(0)


if __name__ == '__main__':
    main()