#!/usr/bin/env python3
"""pqc-status-persist-test.py - verify (1) the new negotiated-TLS status
line and (2) SSL_PRIORITY_STRING persistence across restarts.

S1: local TLS server + /set SSL_PRIORITY_STRING NORMAL:+GROUP-X25519-MLKEM768
    -> client prints "SSL: connected to 127.0.0.1 with TLSv1.3 (group X25519-MLKEM768)"
S2: /set + /save to an rc file, restart with -l <same rc>, query the variable
    -> value survived the round trip.

Reuses the pty machinery from tools/tls-verify-test.py.
"""

import os
import re
import pty
import select
import signal
import socket
import ssl
import subprocess
import sys
import tempfile
import threading
import time

BINARY = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else
                         'source/scrollz')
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
    cert = os.path.join(tmpdir, 'cert.pem')
    key = os.path.join(tmpdir, 'key.pem')
    subprocess.run([
        'openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes',
        '-keyout', key, '-out', cert, '-days', '2',
        '-subj', '/CN=127.0.0.1',
        '-addext', 'subjectAltName=IP:127.0.0.1',
    ], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return cert, key


def tls_server(port, cert, key, results, ready):
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(cert, key)
    srv = socket.socket()
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(('127.0.0.1', port))
    srv.listen(1)
    srv.settimeout(10)
    ready.set()
    try:
        conn, _ = srv.accept()
    except socket.timeout:
        results['error'] = 'no connection'
        srv.close()
        return
    results['accepted'] = True
    conn.settimeout(10)
    try:
        t = ctx.wrap_socket(conn, server_side=True)
        results['handshake'] = True
        # keep open long enough for registration then close
        t.sendall(b":test.server 001 tester :Welcome\r\n")
        t.sendall(b":test.server 376 tester :End of /MOTD\r\n")
        end = time.time() + 3
        while time.time() < end:
            try:
                if not t.recv(4096):
                    break
            except (socket.timeout, OSError):
                break
        t.close()
    except Exception as e:
        results.setdefault('handshake', False)
        results['error'] = str(e)
    finally:
        srv.close()


def run_client(precmds, server_args=None, extra_args=None):
    argv = [BINARY, '-d', '-q', '-n', '-t']
    if extra_args:
        # session B needs -b (load rc at startup), which conflicts with -q
        argv = [BINARY, '-d', '-n', '-t']
    argv += (extra_args or [])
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


def scenario_s1(tmpdir):
    log("S1: status line shows negotiated group")
    port = free_port()
    cert, key = make_cert(tmpdir)
    results = {}
    ready = threading.Event()
    th = threading.Thread(target=tls_server,
                          args=(port, cert, key, results, ready),
                          daemon=True)
    th.start()
    ready.wait(5)
    text = strip_ansi(run_client(
        ['/set SSL_VERIFY_CERTIFICATE OFF',
         '/set SSL_PRIORITY_STRING NORMAL:+GROUP-X25519-MLKEM768'],
        '!127.0.0.1 %d' % port))
    th.join(20)
    m = re.search(r'SSL: connected to 127\.0\.0\.1 with (\S+) \(group (\S+)\)', text)
    if not m:
        fail('S1', 'status line not found. tail:\n' + text[-600:])
        return
    ver, grp = m.group(1), m.group(2)
    log("  negotiated: %s group=%s (server: %s)" %
        (ver, grp, results.get('handshake')))
    if results.get('handshake') is not True:
        fail('S1', 'server handshake failed: %s' % results.get('error'))
    if 'MLKEM' not in grp.upper().replace('-', ''):
        fail('S1', 'expected an ML-KEM hybrid group, got %r' % grp)
    if ver not in ('TLSv1.3', 'TLS1.3'):
        fail('S1', 'expected TLSv1.3, got %r' % ver)
    log("  S1 done")


def scenario_s2(tmpdir):
    log("S2: SSL_PRIORITY_STRING survives /save + restart")
    rc = os.path.join(tmpdir, 'testrc')
    val = 'NORMAL:+GROUP-X25519-MLKEM768'
    # session A: set and save
    run_client(['/set SSL_PRIORITY_STRING ' + val,
                '/save ' + rc, '/quit'])
    time.sleep(0.5)
    if not os.path.exists(rc):
        fail('S2', 'rc file %s was not created' % rc)
        return
    content = open(rc).read()
    if not re.search(r'^SET SSL_PRIORITY_STRING %s$' % re.escape(val),
                     content, re.M):
        fail('S2', 'saved rc lacks the SET line:\n' + content[:400])
        return
    log("  saved OK: %s" % [l for l in content.splitlines()
                            if 'SSL_PRIORITY' in l])
    # session B: restart loading the rc, query the variable
    text = strip_ansi(run_client(
        ['/set SSL_PRIORITY_STRING', '/quit'],
        extra_args=['-b', '-l', rc]))
    if ('Current value of SSL_PRIORITY_STRING is %s' % val) not in text:
        fail('S2', 'value not restored. tail:\n' + text[-600:])
        return
    log("  S2 done")


def main():
    tmpdir = tempfile.mkdtemp(prefix='pqc-test-')
    scenario_s1(tmpdir)
    scenario_s2(tmpdir)
    if FAILURES:
        log("\nRESULT: %d FAILURES" % len(FAILURES))
        sys.exit(1)
    log("\nRESULT: all PASS")


if __name__ == '__main__':
    main()