#!/usr/bin/env python3
"""
dcc-path-test.py - Chunk 10a verification matrix for ScrollZ's DCC
CDCC auto-get path-traversal hardening (audit S6, tbrplan.md).

Drives the real client (source/scrollz) through a pty, exactly like the
tls-verify-test.py harness, against a fake IRC server that delivers CTCP
DCC SEND offers with hostile filenames, then acts as the DCC sender on
the offered port.

Scenarios (all in one connected run with AutoGet ON, except the last):

  T1  offer "../../../tmp/szdcct-evil"
      -> file lands as <dl>/szdcct-evil; /tmp/szdcct-evil must NOT exist
  T2  offer "sub/dir/notes.txt"
      -> file lands as <dl>/notes.txt
  T3  offer "~/.bashrc"
      -> path stripped + leading dot guarded: <dl>/_.bashrc
  T4  offer "/" (empty basename after stripping)
      -> offer rejected ("rejected: empty filename"), no DCC connection
  T5  offer "..hidden"
      -> leading dot guarded: <dl>/_..hidden
  T6  offer "hello.txt" (control: normal filename unaffected)
      -> file lands as <dl>/hello.txt with intact contents
  T7  separate run, AutoGet OFF + offer "noauto.txt"
      -> offer is only listed, no DCC connection, no file

Note: end-to-end transfers additionally exercise the DCC offer address
resolution fix in register_dcc_offer() (the old sscanf("%lu") truncated
dotted-quad addresses, so incoming DCC could never connect).  See the
chunk 10a note in tbrplan.md.

Usage:
    python3 tools/dcc-path-test.py [path-to-scrollz]

Exit status: 0 if every scenario passes, 1 otherwise.
Python 3 stdlib only.
"""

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

FAILURES = []
NICK = 'dcctest'
EVIL_TARGET = '/tmp/szdcct-evil'


def log(msg):
    print(msg, flush=True)


def fail(scen, msg):
    FAILURES.append('%s: %s' % (scen, msg))
    log('  FAIL %s: %s' % (scen, msg))


def ok(scen, msg):
    log('  ok   %s: %s' % (scen, msg))


def free_port():
    s = socket.socket()
    s.bind(('127.0.0.1', 0))
    port = s.getsockname()[1]
    s.close()
    return port


class DccServer(threading.Thread):
    """Fake IRC server + DCC sender.

    offers: list of (filename, size, expect_connect) tuples.
    results: dict with 'nick', 'connections' (list of bools per offer),
             'errors'.
    """

    def __init__(self, irc_port, offers):
        super().__init__(daemon=True)
        self.irc_port = irc_port
        self.offers = offers
        self.results = {'nick': None, 'connections': [], 'error': None}
        self._srv = socket.socket()
        self._srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self._srv.bind(('127.0.0.1', irc_port))
        self._srv.listen(1)
        self._srv.settimeout(15)

    def run(self):
        try:
            conn, _ = self._srv.accept()
            conn.settimeout(10)
            buf = b''
            while b'USER' not in buf.upper():
                d = conn.recv(4096)
                if not d:
                    self.results['error'] = 'irc connection closed early'
                    return
                buf += d
            nick = NICK
            for line in buf.split(b'\r\n'):
                if line.upper().startswith(b'NICK '):
                    nick = line.split()[1].decode()
                    self.results['nick'] = nick
                    break
            conn.sendall(( ':test.server 001 %s :Welcome\r\n' % nick).encode())
            conn.sendall(( ':test.server 376 %s :End of /MOTD\r\n' % nick).encode())
            time.sleep(1.0)  # let the client finish registering

            for filename, size, expect_connect in self.offers:
                dcc = socket.socket()
                dcc.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
                dcc.bind(('127.0.0.1', 0))
                dcc.listen(1)
                dcc.settimeout(8)
                port = dcc.getsockname()[1]
                offer = (':evilbot!u@127.0.0.1 PRIVMSG %s :\x01DCC SEND %s '
                         '127.0.0.1 %d %d\x01\r\n' % (nick, filename, port, size))
                conn.sendall(offer.encode())
                connected = False
                if expect_connect:
                    try:
                        cconn, _ = dcc.accept()
                        connected = True
                        cconn.settimeout(8)
                        payload = (b'P' * size)
                        cconn.sendall(payload)
                        try:
                            cconn.shutdown(socket.SHUT_WR)
                        except OSError:
                            pass
                        # drain anything the client sends back
                        cconn.settimeout(1)
                        try:
                            while cconn.recv(4096):
                                pass
                        except (socket.timeout, OSError):
                            pass
                        cconn.close()
                    except (socket.timeout, OSError):
                        connected = False
                dcc.close()
                self.results['connections'].append(connected)
                time.sleep(1.0)  # give the client time to write the file
            # keep the IRC connection open briefly for the client to quit
            time.sleep(1.0)
            try:
                conn.close()
            except OSError:
                pass
        except Exception as e:
            import traceback
            self.results['error'] = '%s\n%s' % (e, traceback.format_exc())
        finally:
            try:
                self._srv.close()
            except OSError:
                pass


def run_client(binary, precmds, server_args, post_wait=9.0):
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
        time.sleep(0.4)
        pump(0.3)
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


def strip_ansi(text):
    return re.sub(r'\x1b\[[0-9;]*[A-Za-z]|\x1b\][^\x07]*\x07|\x1b[()][A-Za-z0-9]|\x1b[>=]', '', text)


def read_file(path, size):
    try:
        with open(path, 'rb') as f:
            return f.read() == b'P' * size
    except OSError:
        return False


def scenario_main(binary, tmpdir):
    log('T1-T6: AutoGet ON, hostile + normal filenames in one run')
    dl = os.path.join(tmpdir, 'dl')
    os.makedirs(dl)
    if os.path.exists(EVIL_TARGET):
        os.unlink(EVIL_TARGET)
    size = 1024
    offers = [
        ('../../../tmp/szdcct-evil', size, True),   # T1
        ('sub/dir/notes.txt', size, True),          # T2
        ('~/.bashrc', size, True),                  # T3
        ('/', size, False),                         # T4 (rejected)
        ('..hidden', size, True),                   # T5
        ('hello.txt', size, True),                  # T6
    ]
    irc_port = free_port()
    srv = DccServer(irc_port, offers)
    srv.start()
    text = strip_ansi(run_client(
        binary,
        ['/nick %s' % NICK,
         '/cdcc dldir %s' % dl,
         '/cdcc autoget on',
         '/cdcc secure off'],
        '127.0.0.1 %d' % irc_port,
        post_wait=14.0))
    srv.join(30)
    if srv.results['error']:
        fail('main', 'server error: %s' % srv.results['error'])
    if not srv.results['nick']:
        fail('main', 'server did not observe a NICK registration')

    conns = srv.results['connections'] + [False] * (len(offers) - len(srv.results['connections']))

    # T1
    if os.path.exists(EVIL_TARGET):
        fail('T1', 'traversal target %s was created!' % EVIL_TARGET)
    elif not conns[0]:
        fail('T1', 'no DCC connection for traversal offer')
    elif not read_file(os.path.join(dl, 'szdcct-evil'), size):
        fail('T1', 'expected sanitized file <dl>/szdcct-evil with intact contents')
    else:
        ok('T1', 'traversal offer sanitized to <dl>/szdcct-evil; %s untouched' % EVIL_TARGET)

    # T2
    if not conns[1]:
        fail('T2', 'no DCC connection for subdir offer')
    elif not read_file(os.path.join(dl, 'notes.txt'), size):
        fail('T2', 'expected <dl>/notes.txt with intact contents')
    else:
        ok('T2', 'subdir offer sanitized to <dl>/notes.txt')

    # T3
    if not conns[2]:
        fail('T3', 'no DCC connection for tilde offer')
    elif not read_file(os.path.join(dl, '_.bashrc'), size):
        fail('T3', 'expected <dl>/_.bashrc (path stripped, leading dot guarded)')
    else:
        ok('T3', 'tilde/dotfile offer landed as <dl>/_.bashrc')

    # T4
    if conns[3]:
        fail('T4', 'empty-basename offer should have been rejected (no connection)')
    elif 'rejected: empty filename' not in text:
        fail('T4', 'expected "rejected: empty filename" in client output')
    else:
        ok('T4', 'empty-basename offer rejected with clear message')

    # T5
    if not conns[4]:
        fail('T5', 'no DCC connection for "..hidden" offer')
    elif not read_file(os.path.join(dl, '_..hidden'), size):
        fail('T5', 'expected <dl>/_..hidden (leading dot guarded)')
    else:
        ok('T5', '"..hidden" offer landed as <dl>/_..hidden')

    # T6
    if not conns[5]:
        fail('T6', 'no DCC connection for normal offer')
    elif not read_file(os.path.join(dl, 'hello.txt'), size):
        fail('T6', 'expected <dl>/hello.txt with intact contents')
    else:
        ok('T6', 'normal filename unaffected')

    # sanity: nothing escaped the download dir
    for name in ('notes.txt', 'szdcct-evil'):
        if os.path.exists(os.path.join(tmpdir, name)):
            fail('T1-T6', 'file %r escaped the download directory' % name)


def scenario_autoget_off(binary, tmpdir):
    log('T7: AutoGet OFF -> offer only listed, no connection')
    dl = os.path.join(tmpdir, 'dl2')
    os.makedirs(dl)
    size = 512
    offers = [('noauto.txt', size, False)]
    irc_port = free_port()
    srv = DccServer(irc_port, offers)
    srv.start()
    text = strip_ansi(run_client(
        binary,
        ['/nick %s' % NICK,
         '/cdcc dldir %s' % dl,
         '/cdcc autoget off',
         '/cdcc secure off'],
        '127.0.0.1 %d' % irc_port,
        post_wait=11.0))
    srv.join(30)
    if srv.results['error']:
        fail('T7', 'server error: %s' % srv.results['error'])
    if srv.results['connections'][0]:
        fail('T7', 'DCC connection happened despite AutoGet OFF')
    elif os.path.exists(os.path.join(dl, 'noauto.txt')):
        fail('T7', 'file created despite AutoGet OFF')
    elif 'request received from' not in text:
        fail('T7', 'expected the offer to be listed in client output')
    else:
        ok('T7', 'AutoGet OFF: offer listed, no connection, no file')


def main():
    binary = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_BINARY
    if not os.access(binary, os.X_OK):
        print('binary not executable: %s' % binary)
        return 1
    with tempfile.TemporaryDirectory(prefix='szdcct-') as tmpdir:
        scenario_main(binary, tmpdir)
        scenario_autoget_off(binary, tmpdir)
    if FAILURES:
        print('\n%d FAILURE(S):' % len(FAILURES))
        for f in FAILURES:
            print('  - %s' % f)
        return 1
    print('\nAll DCC path-hardening scenarios passed.')
    return 0


if __name__ == '__main__':
    sys.exit(main())