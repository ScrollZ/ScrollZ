#!/usr/bin/env python3
"""
ws-strict-test.py - verification for ScrollZ WebSocket
strictness and input sanitisation.

Drives the real client (source/scrollz) through a pty against a fake
WebSocket server, plus two parse-time injection scenarios:

  W1  fake server answers the upgrade with "HTTP/1.1 1010 Switching
     Protocols" (otherwise a fully valid 101 response with a correct
     Sec-WebSocket-Accept)
      -> client must reject with "not a 'HTTP/1.1 101' response",
         tear the connection down and never register (no NICK/USER)
  W2  regression: a normal "HTTP/1.1 101 Switching Protocols"
      handshake -> client registers (server observes NICK and USER
      in masked frames)
  W3  IRCSERVER environment entry containing a CR character
      -> build_server_list() rejects it at startup ("server list
      entry rejected (invalid characters)")
  W5  /server ws://host/path:port
      -> the path is sent as the HTTP request target and the client
         still registers
  W4  /server given via a -b ircrc file whose argument carries a
      literal CR ("/server 127.0.0.1:PORT<CR>")
      -> servercmd() must reject it.  Script loading suppresses
      say() output (window_display = 0 in the /load path), so the
      scenario observes the connection instead: a control run with
      the same clean name must connect, the CR run must not.

Usage:
    python3 tools/ws-strict-test.py [path-to-scrollz]

Exit status: 0 if every scenario passes, 1 otherwise.
Requires: a built source/scrollz.
"""

import base64
import hashlib
import importlib.util
import os
import pty
import re
import select
import signal
import socket
import sys
import tempfile
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_BINARY = os.path.normpath(os.path.join(HERE, '..', 'source', 'scrollz'))

GUID = b"258EAFA5-E914-47DA-95CA-C5AB0DC85B11"

FAILURES = []


def log(msg):
    print(msg, flush=True)


def fail(tag, msg):
    FAILURES.append('%s: %s' % (tag, msg))
    log('FAIL %s: %s' % (tag, msg))


def check(tag, cond, msg):
    if not cond:
        fail(tag, msg)
    return cond


def free_port():
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.bind(('127.0.0.1', 0))
    port = s.getsockname()[1]
    s.close()
    return port


def strip_ansi(text):
    return re.sub(r'\x1b\[[0-9;]*[A-Za-z]|\x1b\][^\x07]*\x07|\x1b[()][A-Za-z0-9]|\x1b[>=]', '', text)


def load_frame_reader():
    """Reuse the frame decoder/masking helpers from ws-test-server.py."""
    path = os.path.join(HERE, 'ws-test-server.py')
    spec = importlib.util.spec_from_file_location('ws_test_server', path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def run_client(binary, precmds, server_args=None, env_extra=None,
               argv_extra=None, post_wait=5.0):
    argv = [binary, '-d', '-q', '-n', '-t']
    if argv_extra:
        argv = [binary] + argv_extra
    pid, fd = pty.fork()
    if pid == 0:
        env = dict(os.environ)
        env['TERM'] = 'xterm'
        if env_extra:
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
        time.sleep(0.4)
        pump(0.3)
    if server_args:
        os.write(fd, ("/server %s\r" % server_args).encode())
    time.sleep(post_wait)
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


class FakeWsServer(threading.Thread):
    """Minimal WebSocket endpoint for the strictness tests.

    status: the status line to answer the upgrade with (W1 uses a
      bogus '1010' code; the rest of the response stays valid).
    wait_eof: after the response, just wait for the client to close
      (W1: the client must tear the connection down after rejecting).
    Otherwise (W2): send one IRC line as a binary frame, then collect
      client frames for a while and record the NICK/USER lines.
    """

    def __init__(self, status=b"HTTP/1.1 101 Switching Protocols",
                 wait_eof=False):
        super().__init__(daemon=True)
        self.status = status
        self.wait_eof = wait_eof
        self.port = None
        self.connections = 0
        self.request = b''
        self.eof = None            # None: not checked; True/False: result
        self.extra_after = b''     # anything the client sent after the response
        self.server_lines = []     # IRC lines seen from the client (W2)
        self.error = None

    def run(self):
        try:
            self._run()
        except Exception as e:
            import traceback
            self.error = '%s\n%s' % (e, traceback.format_exc())

    def _run(self):
        srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        srv.bind(('127.0.0.1', 0))
        srv.listen(1)
        self.port = srv.getsockname()[1]
        conn, _ = srv.accept()
        self.connections += 1
        try:
            data = b''
            while b'\r\n\r\n' not in data:
                chunk = conn.recv(4096)
                if not chunk:
                    return
                data += chunk
                if len(data) > 65536:
                    return
            self.request = data
            headers = {}
            for line in data.split(b'\r\n')[1:]:
                if b':' in line:
                    k, _, v = line.partition(b':')
                    headers[k.strip().lower()] = v.strip()
            key = headers.get(b'sec-websocket-key', b'')
            accept = base64.b64encode(hashlib.sha1(key + GUID).digest())
            resp = (self.status + b'\r\n'
                    b'Upgrade: websocket\r\n'
                    b'Connection: Upgrade\r\n'
                    b'Sec-WebSocket-Accept: ' + accept + b'\r\n'
                    b'Sec-WebSocket-Protocol: binary.ircv3.net\r\n'
                    b'\r\n')
            conn.sendall(resp)

            if self.wait_eof:
                conn.settimeout(6)
                try:
                    extra = conn.recv(4096)
                    self.extra_after = extra
                    self.eof = (extra == b'')
                except socket.timeout:
                    self.eof = False
            else:
                wss = load_frame_reader()
                conn.sendall(wss.encode_frame(wss.OP_BIN,
                                               b':test.server 001 wsstrict :WebSocket strictness test'))
                reader = wss.FrameReader()
                conn.settimeout(6)
                end = time.time() + 6
                while time.time() < end:
                    try:
                        chunk = conn.recv(65536)
                    except socket.timeout:
                        break
                    except OSError:
                        break
                    if not chunk:
                        break
                    reader.feed(chunk)
                    while True:
                        frame = reader.next_frame()
                        if frame is None:
                            break
                        opcode, payload, fin = frame
                        if opcode in (wss.OP_TEXT, wss.OP_BIN) and fin:
                            self.server_lines.append(payload.decode('utf-8', 'replace'))
        finally:
            try:
                conn.close()
            except OSError:
                pass
            try:
                srv.close()
            except OSError:
                pass


def wait_server(srv, timeout=10):
    srv.join(timeout)
    return not srv.is_alive()


def scenario_w1(binary):
    log('W1: server replies "HTTP/1.1 1010 ..." -> must be rejected')
    n_before = len(FAILURES)
    srv = FakeWsServer(status=b'HTTP/1.1 1010 Switching Protocols',
                       wait_eof=True)
    srv.start()
    deadline = time.time() + 5
    while srv.port is None and time.time() < deadline:
        time.sleep(0.05)
    if srv.port is None:
        fail('W1', 'fake server did not start')
        return
    out = strip_ansi(run_client(binary, [],
                                server_args='ws://127.0.0.1:%d' % srv.port,
                                post_wait=5.0))
    wait_server(srv)
    if not check('W1', srv.error is None, 'server error: %s' % srv.error):
        return
    check('W1', b'GET / HTTP/1.1' in srv.request,
          'server did not see a WebSocket GET request: %r' % srv.request[:120])
    check('W1', "not a 'HTTP/1.1 101' response" in out,
          'client did not report the strict status-line rejection')
    check('W1', srv.eof is True,
          'client did not tear the connection down after the rejection '
          '(eof=%s, extra=%r)' % (srv.eof, srv.extra_after[:120]))
    log('W1: %s' % ('PASS' if len(FAILURES) == n_before else 'FAIL'))


def scenario_w2(binary):
    log('W2: normal 101 handshake -> client registers (regression)')
    srv = FakeWsServer()
    srv.start()
    deadline = time.time() + 5
    while srv.port is None and time.time() < deadline:
        time.sleep(0.05)
    if srv.port is None:
        fail('W2', 'fake server did not start')
        return
    n_before = len(FAILURES)
    out = strip_ansi(run_client(binary, [],
                                server_args='ws://127.0.0.1:%d' % srv.port,
                                post_wait=6.0))
    wait_server(srv)
    if not check('W2', srv.error is None, 'server error: %s' % srv.error):
        return
    check('W2', srv.connections == 1,
          'expected exactly one connection, got %d' % srv.connections)
    check('W2', any(l.startswith('NICK ') for l in srv.server_lines),
          'server never saw a NICK (lines: %r)' % srv.server_lines)
    check('W2', any(l.startswith('USER ') for l in srv.server_lines),
          'server never saw a USER (lines: %r)' % srv.server_lines)
    check('W2', 'WebSocket strictness test' in out,
          'client did not display the server MOTD line')
    check('W2', "not a 'HTTP/1.1 101' response" not in out,
          'client falsely rejected a valid 101 response')
    log('W2: %s' % ('PASS' if len(FAILURES) == n_before else 'FAIL'))


def scenario_w5(binary):
    log('W5: /server ws://host/path:port -> path used as the request target')
    srv = FakeWsServer()
    srv.start()
    deadline = time.time() + 5
    while srv.port is None and time.time() < deadline:
        time.sleep(0.05)
    if srv.port is None:
        fail('W5', 'fake server did not start')
        return
    n_before = len(FAILURES)
    out = strip_ansi(run_client(
        binary, [],
        server_args='ws://127.0.0.1/webirc/websocket/:%d' % srv.port,
        post_wait=6.0))
    wait_server(srv)
    if not check('W5', srv.error is None, 'server error: %s' % srv.error):
        return
    check('W5', srv.request.startswith(b'GET /webirc/websocket/ HTTP/1.1\r\n'),
          'unexpected request line: %r' % srv.request[:80])
    check('W5', any(l.startswith('NICK ') for l in srv.server_lines),
          'client did not register (lines: %r)' % srv.server_lines)
    log('W5: %s' % ('PASS' if len(FAILURES) == n_before else 'FAIL'))


def scenario_w3(binary):
    log('W3: IRCSERVER entry with a CR -> rejected at startup')
    tmpdir = tempfile.mkdtemp(prefix='szws10b-')
    env = {'IRCSERVER': 'evil\rserver'}
    out = strip_ansi(run_client(binary, [], env_extra=env, post_wait=3.0))
    check('W3', 'server list entry rejected (invalid characters)' in out,
          'build_server_list did not reject the CR-containing entry')
    check('W3', 'evil\rserver' not in out,
          'the CR-containing server name was echoed back to the terminal')
    log('W3: %s' % ('PASS' if not FAILURES or not FAILURES[-1].startswith('W3')
                    else 'FAIL'))


class PlainListener(threading.Thread):
    """Accepts a single plain TCP connection and records it.

    Used by W4: script-loaded /server output is suppressed, so the
    observable signal for 'the CR-containing name was rejected' is
    that no connection is ever made.
    """

    def __init__(self, wait=10):
        super().__init__(daemon=True)
        self.wait = wait
        self.port = None
        self.accepted = False
        self.data = b''

    def run(self):
        try:
            srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
            srv.bind(('127.0.0.1', 0))
            srv.listen(1)
            srv.settimeout(self.wait)
            self.port = srv.getsockname()[1]
            try:
                conn, _ = srv.accept()
            except (socket.timeout, OSError):
                return
            self.accepted = True
            conn.settimeout(2)
            try:
                self.data = conn.recv(8192)
            except OSError:
                pass
            conn.close()
        except Exception:
            pass
        finally:
            try:
                srv.close()
            except Exception:
                pass


def wait_port(listener, timeout=5):
    deadline = time.time() + timeout
    while listener.port is None and time.time() < deadline:
        time.sleep(0.05)
    return listener.port is not None


def scenario_w4(binary):
    log('W4: /server with a literal CR via -b ircrc -> rejected')
    tmpdir = tempfile.mkdtemp(prefix='szws10b-')

    # Control: the identical rc mechanism with a clean name must
    # produce a connection (proves the rc /server line executes at
    # all; its say() output is suppressed during script loading).
    ctl = PlainListener()
    ctl.start()
    if not wait_port(ctl):
        fail('W4', 'control listener did not start')
        return
    rcfile = os.path.join(tmpdir, 'rc-ctl')
    with open(rcfile, 'wb') as f:
        f.write(b'/server 127.0.0.1:%d\n' % ctl.port)
    run_client(binary, [],
               argv_extra=['-d', '-b', '-n', '-t', '-l', rcfile],
               post_wait=5.0)
    ctl.join(3)
    if not check('W4', ctl.accepted, 'control run: rc-loaded /server '
                 'never connected (rc mechanism not working?)'):
        return

    # Attack: a literal CR trailing the server name must make
    # servercmd() reject the entry -> no connection at all.
    n_before = len(FAILURES)
    bad = PlainListener()
    bad.start()
    if not wait_port(bad):
        fail('W4', 'attack listener did not start')
        return
    rcfile = os.path.join(tmpdir, 'rc-bad')
    with open(rcfile, 'wb') as f:
        f.write(b'/server 127.0.0.1:%d\r\n' % bad.port)
    run_client(binary, [],
               argv_extra=['-d', '-b', '-n', '-t', '-l', rcfile],
               post_wait=5.0)
    check('W4', not bad.accepted, 'the CR-containing server name was '
          'accepted for a connection (no servercmd rejection)')
    log('W4: %s' % ('PASS' if len(FAILURES) == n_before else 'FAIL'))


def main():
    binary = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_BINARY
    if not os.access(binary, os.X_OK):
        print('binary not executable: %s' % binary, file=sys.stderr)
        return 2
    scenario_w1(binary)
    scenario_w2(binary)
    scenario_w5(binary)
    scenario_w3(binary)
    scenario_w4(binary)
    if FAILURES:
        print('\n%d FAILURE(S):' % len(FAILURES))
        for f in FAILURES:
            print('  - %s' % f)
        return 1
    print('\nAll WebSocket strictness/sanitisation scenarios passed.')
    return 0


if __name__ == '__main__':
    sys.exit(main())