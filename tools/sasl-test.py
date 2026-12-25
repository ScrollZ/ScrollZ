#!/usr/bin/env python3
"""
sasl-test.py - end-to-end tests for ScrollZ's IRCv3 SASL client
(source/sasl.c, source/saslcrypto.c).

Drives the real client (source/scrollz) through a pty against a minimal fake
IRC server bound to 127.0.0.1 that speaks CAP / AUTHENTICATE, including a
Python implementation of the server side of SCRAM (hashlib/hmac).  The
SASL_* variables come from an rc file (-b -l), so no secret is typed into the
client's terminal.

Scenario groups (select by name, e.g. "c" or "d"):

  p   known-answer tests of the primitives (tools/sasl-crypto-test.c;
      RFC 5802 / RFC 7677 vectors, SHA/HMAC/PBKDF2/base64)
  a   server without CAP support (421)       -> registers, no hang
  b   silent server                          -> SASL_TIMEOUT fallback;
      timer cancelled after success
  c   SCRAM-SHA-256/-1/-512 end to end; wrong password (904); bad server
      signature (client sends AUTHENTICATE *); nonce not extending the client
      nonce; bad iteration counts; e= errors; extensions; '=' and ',' in the
      username; default username; authzid
  d   AUTHENTICATE chunking (exact multiples of 400 with trailing '+',
      uneven), oversized chunk, unbounded challenge, stray AUTHENTICATE
  e   PLAIN/EXTERNAL refused over plaintext (password never on the wire);
      over TLS (needs --tls-binary, otherwise skipped)
  f   902/904/905/906/907/908/901, premature 903, NAK, look-alike caps,
      multi-line LS, DEL, malformed input: exactly one CAP END / registration
  g   PASS is sent (before NICK/USER) on every path
  h   configuration errors, preference list, /SET masks SASL_PASSWORD

Usage:
    python3 tools/sasl-test.py [--binary source/scrollz] [--tls-binary PATH]
                               [group ...]

The default tree is configured without TLS; --tls-binary must be a ScrollZ
built with OpenSSL or GnuTLS (e.g. ./configure --with-openssl in a copy).
Exit status: 0 if every scenario passes, 1 otherwise.
"""

import argparse
import base64
import fcntl
import hashlib
import hmac
import os
import pty
import re
import select
import signal
import socket
import ssl
import struct
import subprocess
import sys
import tempfile
import termios
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..'))
DEFAULT_BINARY = os.path.join(ROOT, 'source', 'scrollz')

FAILURES = []
CURRENT = ['']
SKIPPED = []

# Made-up test credentials.
USER = 'alice'
PW = 'correct horse battery staple'
SERVERPW = 'srv-pass-0042'


def log(msg):
    print(msg, flush=True)


def fail(msg):
    FAILURES.append('%s: %s' % (CURRENT[0], msg))
    log('  FAIL %s: %s' % (CURRENT[0], msg))


def check(cond, msg):
    if not cond:
        fail(msg)
    return cond


def strip_ansi(text):
    return re.sub(r'\x1b\[[0-9;?]*[A-Za-z]|\x1b\][^\x07]*\x07|\x1b[()][A-Za-z0-9]|\x1b[>=]',
                  '', text)


def squash(text):
    return re.sub(r'[\s\x00-\x1f]+', '', strip_ansi(text))


def contains(text, needle):
    """Whitespace-insensitive search (the terminal wraps long lines)."""
    return squash(needle) in squash(text)


# ----------------------------------------------------------------------
# Fake IRC server
# ----------------------------------------------------------------------

class Conn:
    def __init__(self, sock):
        self.sock = sock
        self.buf = b''
        self.lines = []
        self.unread = []
        self.auth_chunks = []
        self.raw = b''
        self.eof = False

    def _fill(self, timeout):
        if self.eof:
            return False
        self.sock.settimeout(timeout)
        try:
            d = self.sock.recv(4096)
        except (socket.timeout, ssl.SSLError, OSError):
            return False
        if not d:
            self.eof = True
            return False
        self.raw += d
        self.buf += d
        while b'\n' in self.buf:
            line, self.buf = self.buf.split(b'\n', 1)
            line = line.rstrip(b'\r').decode('utf-8', 'replace')
            self.lines.append(line)
            self.unread.append(line)
        return True

    def readline(self, timeout=8.0):
        end = time.time() + timeout
        while not self.unread:
            left = end - time.time()
            if left <= 0 or not self._fill(left):
                if not self.unread:
                    return None
        return self.unread.pop(0)

    def expect(self, prefix, timeout=8.0):
        end = time.time() + timeout
        while True:
            left = end - time.time()
            if left <= 0:
                return None
            line = self.readline(left)
            if line is None:
                return None
            if line.startswith(prefix):
                return line

    def send(self, line):
        self.sock.sendall(line.encode('utf-8') + b'\r\n')

    def count(self, pattern):
        return sum(1 for l in self.lines if re.match(pattern, l))

    def settle(self, timeout=12.0, quiet=1.0):
        """Wait for NICK and USER, then watch a little longer for repeats."""
        end = time.time() + timeout
        while time.time() < end:
            if self.count(r'NICK ') and self.count(r'USER '):
                break
            if self.readline(0.3) is None and self.eof:
                break
        end = time.time() + quiet
        while time.time() < end:
            self.readline(0.2)
        if self.count(r'NICK '):
            try:
                self.send(':test.server 001 jbc :Welcome')
            except OSError:
                pass


class FakeServer(threading.Thread):
    def __init__(self, handler, tls=None):
        threading.Thread.__init__(self, daemon=True)
        self.handler = handler
        self.tls = tls
        self.srv = socket.socket()
        self.srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.srv.bind(('127.0.0.1', 0))
        self.srv.listen(1)
        self.port = self.srv.getsockname()[1]
        self.conn = None
        self.error = None
        self.done = threading.Event()

    def run(self):
        try:
            self.srv.settimeout(30)
            sock, _ = self.srv.accept()
            if self.tls:
                ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
                ctx.minimum_version = ssl.TLSVersion.TLSv1_2
                ctx.load_cert_chain(*self.tls)
                sock = ctx.wrap_socket(sock, server_side=True)
            self.conn = Conn(sock)
            self.handler(self.conn)
        except Exception as e:
            self.error = '%s: %s' % (type(e).__name__, e)
        finally:
            self.done.set()
            try:
                if self.conn:
                    self.conn.sock.close()
            except OSError:
                pass
            self.srv.close()


# ----------------------------------------------------------------------
# AUTHENTICATE framing and SCRAM, server side
# ----------------------------------------------------------------------

def send_auth(c, data):
    b = base64.b64encode(data).decode()
    if not b:
        c.send('AUTHENTICATE +')
        return
    for i in range(0, len(b), 400):
        c.send('AUTHENTICATE ' + b[i:i + 400])
    if len(b) % 400 == 0:
        c.send('AUTHENTICATE +')


class Aborted(Exception):
    pass


def recv_auth(c, timeout=8.0):
    acc = ''
    while True:
        line = c.expect('AUTHENTICATE ', timeout)
        if line is None:
            raise AssertionError('no AUTHENTICATE from the client')
        arg = line[len('AUTHENTICATE '):]
        if arg == '*':
            raise Aborted()
        if arg == '+':
            break
        c.auth_chunks.append(len(arg))
        if len(arg) > 400:
            raise AssertionError('client sent a %d byte chunk' % len(arg))
        acc += arg
        if len(arg) < 400:
            break
    return base64.b64decode(acc, validate=True)


SCRAM = {'SCRAM-SHA-1': 'sha1', 'SCRAM-SHA-256': 'sha256',
         'SCRAM-SHA-512': 'sha512'}


def scram_unescape(s):
    return s.replace('=2C', ',').replace('=3D', '=')


def scram_server(c, mech, user, password, mode='ok', iters=4096, sf_len=None,
                 ext='', expect_user=None):
    """Server side of a SCRAM exchange after AUTHENTICATE <mech>.
    mode: ok, wrong_pw, bad_sig, bad_nonce, server_error, final_error."""
    h = SCRAM[mech]
    out = {'aborted': False, 'result': None}
    c.send('AUTHENTICATE +')
    try:
        cf = recv_auth(c).decode('utf-8')
    except Aborted:
        out['aborted'] = True
        return out
    out['cf'] = cf
    m = re.match(r'^(n,(a=[^,]*)?,)(n=([^,]*),r=([^,\s]+))$', cf)
    assert m, 'bad client-first-message %r' % cf
    gs2, bare, cuser, cnonce = m.group(1), m.group(3), m.group(4), m.group(5)
    out['gs2'] = gs2
    out['user'] = scram_unescape(cuser)
    if expect_user is not None:
        assert out['user'] == expect_user, \
            'username %r != %r' % (out['user'], expect_user)
    salt = os.urandom(16)
    snonce = cnonce + 'srvnonce' + 'Z' * 8
    if mode == 'bad_nonce':
        snonce = 'x' * 20 + cnonce[5:] + 'tail'

    def build(sn):
        return 'r=%s,s=%s,i=%d' % (sn, base64.b64encode(salt).decode(), iters)
    sf = build(snonce)
    if sf_len is not None:
        snonce += 'Q' * (sf_len - len(sf))
        sf = build(snonce)
        assert len(sf) == sf_len
    sf += ext
    if mode == 'server_error':
        sf = 'e=unsupported-channel-binding-type'
    send_auth(c, sf.encode())
    try:
        cfin = recv_auth(c).decode('utf-8')
    except Aborted:
        out['aborted'] = True
        return out
    m = re.match(r'^c=([^,]*),r=([^,]*),p=(.*)$', cfin)
    assert m, 'bad client-final-message %r' % cfin
    assert base64.b64decode(m.group(1)) == gs2.encode(), 'bad c='
    assert m.group(2) == snonce, 'bad nonce in client-final'
    proof = base64.b64decode(m.group(3), validate=True)
    auth_msg = '%s,%s,%s' % (bare, sf, cfin[:cfin.rindex(',p=')])
    salted = hashlib.pbkdf2_hmac(h, password.encode(), salt, iters)
    ckey = hmac.new(salted, b'Client Key', h).digest()
    csig = hmac.new(hashlib.new(h, ckey).digest(), auth_msg.encode(), h).digest()
    out['proof_ok'] = (proof == bytes(a ^ b for a, b in zip(ckey, csig)))
    skey = hmac.new(salted, b'Server Key', h).digest()
    ssig = hmac.new(skey, auth_msg.encode(), h).digest()
    if mode == 'wrong_pw' or not out['proof_ok']:
        c.send(':test.server 904 * :SASL authentication failed')
        out['result'] = '904'
        return out
    if mode == 'bad_sig':
        ssig = bytes(b ^ 1 for b in ssig)
    if mode == 'final_error':
        send_auth(c, b'e=other-error')
    else:
        send_auth(c, b'v=' + base64.b64encode(ssig))
    fin = c.expect('AUTHENTICATE ', 3.0)
    out['final'] = fin
    if fin == 'AUTHENTICATE *':
        out['aborted'] = True
        c.send(':test.server 906 * :SASL authentication aborted')
        out['result'] = '906'
        return out
    if fin != 'AUTHENTICATE +':
        out['result'] = 'no-final-plus'
        return out
    c.send(':test.server 900 * alice!a@host alice :You are now logged in as alice')
    c.send(':test.server 903 * :SASL authentication successful')
    out['result'] = '903'
    return out


def negotiate(c, caps='sasl=SCRAM-SHA-256,PLAIN'):
    """Answer CAP LS 302 / CAP REQ :sasl; return the AUTHENTICATE <mech>."""
    l = c.expect('CAP LS')
    assert l == 'CAP LS 302', 'first line was %r' % l
    c.send(':test.server CAP * LS :multi-prefix %s away-notify' % caps)
    l = c.expect('CAP REQ')
    assert l == 'CAP REQ :sasl', 'CAP REQ line was %r' % l
    c.send(':test.server CAP * ACK :sasl')
    l = c.expect('AUTHENTICATE ')
    assert l is not None, 'no AUTHENTICATE <mech>'
    return l[len('AUTHENTICATE '):]


# ----------------------------------------------------------------------
# Client runner
# ----------------------------------------------------------------------

class Result:
    pass


def run_scenario(binary, tmpdir, name, handler, rc_lines,
                 server_arg='127.0.0.1:%(port)d', tls=None, max_wait=25.0,
                 no_server=False, extra_cmds=()):
    CURRENT[0] = name
    srv = FakeServer(handler, tls=tls)
    srv.start()
    rc = os.path.join(tmpdir, 'rc-%s' % re.sub(r'\W', '_', name))
    with open(rc, 'w') as f:
        f.write('\n'.join(rc_lines) + '\n')
    argv = [binary, '-d', '-n', '-t', '-b', '-l', rc]
    pid, fd = pty.fork()
    if pid == 0:
        env = dict(os.environ)
        env['TERM'] = 'xterm'
        try:
            os.execve(argv[0], argv, env)
        except Exception:
            os._exit(127)
    try:
        fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack('HHHH', 50, 250, 0, 0))
    except OSError:
        pass
    out = []

    def pump(timeout):
        end = time.time() + timeout
        while time.time() < end:
            r, _, _ = select.select([fd], [], [], 0.1)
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
    t0 = time.time()
    if not no_server:
        os.write(fd, ('/server %s\r' % (server_arg % {'port': srv.port})).encode())
        while time.time() - t0 < max_wait and not srv.done.is_set():
            pump(0.2)
    for cmd in extra_cmds:
        os.write(fd, (cmd + '\r').encode())
        pump(0.6)
    r = Result()
    r.elapsed = time.time() - t0
    pump(0.6)
    os.write(fd, b'/quit\r')
    pump(0.6)
    try:
        os.kill(pid, signal.SIGTERM)
    except ProcessLookupError:
        pass
    try:
        os.waitpid(pid, 0)
    except ChildProcessError:
        pass
    srv.done.wait(3)
    r.text = strip_ansi(b''.join(out).decode('utf-8', 'replace'))
    r.conn = srv.conn
    r.lines = srv.conn.lines if srv.conn else []
    r.raw = srv.conn.raw if srv.conn else b''
    if srv.error:
        fail('fake server: %s' % srv.error)
    if srv.conn is None and not no_server:
        fail('client never connected')
    return r


def rc_basic(user=USER, password=PW, mech='SCRAM-SHA-256', timeout=None,
             authzid=None):
    rc = []
    if mech is not None:
        rc.append('set sasl_mechanism %s' % mech)
    if user:
        rc.append('set sasl_username %s' % user)
    if password:
        rc.append('set sasl_password %s' % password)
    if authzid:
        rc.append('set sasl_authzid %s' % authzid)
    if timeout:
        rc.append('set sasl_timeout %d' % timeout)
    return rc


def first_index(lines, prefix):
    for i, l in enumerate(lines):
        if l.startswith(prefix):
            return i
    return -1


def check_registered_once(r, cap_end=1, pw=None):
    c = r.conn
    if c is None:
        return
    check(c.count(r'NICK ') == 1, 'NICK sent %d times' % c.count(r'NICK '))
    check(c.count(r'USER ') == 1, 'USER sent %d times' % c.count(r'USER '))
    check(c.count(r'CAP END$') == cap_end,
          'CAP END sent %d times, want %d' % (c.count(r'CAP END$'), cap_end))
    npass = c.count(r'PASS ')
    if pw is None:
        check(npass == 0, 'unexpected PASS (%d)' % npass)
    else:
        check(npass == 1 and ('PASS %s' % pw) in c.lines,
              'PASS sent %d times' % npass)
        if npass == 1:
            check(first_index(c.lines, 'PASS ') < first_index(c.lines, 'NICK ')
                  < first_index(c.lines, 'USER '), 'PASS must precede NICK/USER')
    if cap_end and c.count(r'CAP END$') and c.count(r'NICK '):
        check(c.lines.index('CAP END') < first_index(c.lines, 'NICK '),
              'CAP END must precede NICK')


def no_secret_on_wire(r, secrets):
    for s in secrets:
        check(s.encode() not in r.raw, 'secret %r on the wire' % s[:4])
        check(base64.b64encode(s.encode()) not in r.raw,
              'base64 of a secret on the wire')


# ----------------------------------------------------------------------
# Scenarios
# ----------------------------------------------------------------------

def scen_a(ctx):
    def h(c):
        assert c.expect('CAP LS') == 'CAP LS 302'
        c.send(':test.server 421 * CAP :Unknown command')
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'a-421', h, rc_basic())
    check_registered_once(r, cap_end=0)
    check(r.elapsed < 10, 'took %.1fs (hang?)' % r.elapsed)
    check(contains(r.text, 'does not support CAP'), 'no explanation shown')
    no_secret_on_wire(r, [PW])


def scen_b(ctx):
    def h(c):
        c.expect('CAP LS')
        c.settle(timeout=14.0)
    r = run_scenario(ctx.binary, ctx.tmp, 'b1-silent', h, rc_basic(timeout=3))
    check_registered_once(r)
    check(2.5 < r.elapsed < 9, 'fallback after %.1fs, want about 3s' % r.elapsed)
    check(contains(r.text, 'timed out'), 'no timeout message')

    def h2(c):
        c.expect('CAP LS')
        c.send(':test.server CAP * LS :sasl=SCRAM-SHA-256')
        c.expect('CAP REQ')
        c.settle(timeout=14.0)
    r = run_scenario(ctx.binary, ctx.tmp, 'b2-silent-after-req', h2,
                     rc_basic(timeout=3))
    check_registered_once(r)
    check(contains(r.text, 'timed out'), 'no timeout message')

    def h3(c):
        res = scram_server(c, negotiate(c), USER, PW)
        assert res['result'] == '903', res
        c.settle(quiet=4.5)
    r = run_scenario(ctx.binary, ctx.tmp, 'b3-timer-cancelled', h3,
                     rc_basic(timeout=2))
    check_registered_once(r)
    check(not contains(r.text, 'timed out'), 'timer fired after success')


def scram_case(ctx, name, mech, mode='ok', want='903', abort=False, rc=None,
               **kw):
    box = {}

    def h(c):
        m = negotiate(c, caps='sasl=%s,PLAIN' % mech)
        assert m == mech, 'client asked for %r' % m
        box['res'] = scram_server(c, mech, USER, PW if mode != 'wrong_pw'
                                  else 'other password', mode=mode, **kw)
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, name, h, rc or rc_basic(mech=mech))
    res = box.get('res') or {}
    if abort:
        check(res.get('aborted'), 'client did not send AUTHENTICATE *')
        auth = [l for l in r.lines if l.startswith('AUTHENTICATE')]
        check(auth and auth[-1] == 'AUTHENTICATE *', 'last AUTHENTICATE %r' % auth[-1:])
        check(not contains(r.text, 'authentication successful'),
              'reported success')
    else:
        check(res.get('result') == want, 'result %r, want %r' % (res.get('result'), want))
    check_registered_once(r)
    no_secret_on_wire(r, [PW])
    return r, res


def scen_c(ctx):
    for mech in ('SCRAM-SHA-256', 'SCRAM-SHA-1', 'SCRAM-SHA-512'):
        r, res = scram_case(ctx, 'c1-%s' % mech, mech, expect_user=USER)
        check(res.get('proof_ok'), 'server could not verify the proof')
        check(res.get('final') == 'AUTHENTICATE +', 'no final AUTHENTICATE +')
        check(contains(r.text, 'authentication successful'), 'no success message')
        check(contains(r.text, 'is not encrypted'), 'no plaintext warning')
    r, res = scram_case(ctx, 'c2-wrong-password', 'SCRAM-SHA-256',
                        mode='wrong_pw', want='904')
    check(contains(r.text, 'authentication failed (904)'), 'no 904 message')
    check('AUTHENTICATE *' not in r.lines, 'client aborted after 904')
    r, res = scram_case(ctx, 'c3-bad-server-signature', 'SCRAM-SHA-256',
                        mode='bad_sig', abort=True)
    check(contains(r.text, 'server signature is wrong'), 'no message')
    r, res = scram_case(ctx, 'c4-bad-nonce', 'SCRAM-SHA-256', mode='bad_nonce',
                        abort=True)
    check(contains(r.text, 'does not extend the client nonce'), 'no message')
    for iters in (1, 4095, 1000001, 99999999):
        r, res = scram_case(ctx, 'c5-iterations-%d' % iters, 'SCRAM-SHA-256',
                            iters=iters, abort=True)
        check(contains(r.text, 'outside the accepted range'), 'no range message')
    scram_case(ctx, 'c5-iterations-4096', 'SCRAM-SHA-256', iters=4096)
    r, res = scram_case(ctx, 'c6-server-first-error', 'SCRAM-SHA-256',
                        mode='server_error', abort=True)
    check(contains(r.text, 'server error: unsupported-channel-binding-type'),
          'no server error message')
    r, res = scram_case(ctx, 'c7-server-final-error', 'SCRAM-SHA-256',
                        mode='final_error', abort=True)
    check(contains(r.text, 'server error: other-error'), 'no server error')
    scram_case(ctx, 'c8-extension-ignored', 'SCRAM-SHA-256', ext=',x=whatever,y=1')
    scram_case(ctx, 'c9-m-extension-refused', 'SCRAM-SHA-256', ext=',m=boom',
               abort=True)

    # '=' and ',' in the username are escaped
    user = 'a=b,c=3D,d'
    box = {}

    def h(c):
        box['res'] = scram_server(c, negotiate(c), user, PW, expect_user=user)
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'c10-escape-username', h,
                     rc_basic(user=user))
    res = box.get('res') or {}
    check(res.get('result') == '903', 'result %r' % res.get('result'))
    check('n=a=3Db=2Cc=3D3D=2Cd,' in (res.get('cf') or ''),
          'username not escaped: %r' % res.get('cf'))

    # username defaults to the nickname
    box = {}

    def h2(c):
        negotiate(c)
        c.send('AUTHENTICATE +')
        box['cf'] = recv_auth(c).decode()
        c.send(':test.server 904 * :SASL authentication failed')
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'c11-default-username', h2,
                     rc_basic(user=None))
    m = re.match(r'n,,n=([^,]*),r=', box.get('cf', ''))
    nick = [l for l in r.lines if l.startswith('NICK ')]
    check(m and nick and nick[0] == 'NICK ' + m.group(1),
          'username %r is not the nickname %r' % (m and m.group(1), nick))

    # authzid goes into the gs2 header, escaped
    box = {}

    def h3(c):
        box['res'] = scram_server(c, negotiate(c), USER, PW)
        c.settle()
    run_scenario(ctx.binary, ctx.tmp, 'c12-authzid', h3,
                 rc_basic(authzid='bob,x=y'))
    res = box.get('res') or {}
    check(res.get('gs2') == 'n,a=bob=2Cx=3Dy,', 'gs2 header %r' % res.get('gs2'))
    check(res.get('result') == '903', 'result %r' % res.get('result'))


def scen_d(ctx):
    # client-first is 56 + len(user) bytes; 300/600/900 bytes give exactly
    # 400/800/1200 base64 characters -> full chunks plus "AUTHENTICATE +"
    for total in (300, 600, 900):
        user = 'u' * (total - 56)
        box = {}

        def h(c, user=user):
            box['res'] = scram_server(c, negotiate(c), user, PW, expect_user=user)
            c.settle()
        r = run_scenario(ctx.binary, ctx.tmp, 'd1-client-first-%d' % (total // 3 * 4),
                         h, rc_basic(user=user))
        check((box.get('res') or {}).get('result') == '903',
              'result %r' % box.get('res'))
        full = total // 3 * 4 // 400
        auth = [l for l in r.lines if l.startswith('AUTHENTICATE')]
        check(all(len(l) == 13 + 400 for l in auth[1:1 + full]) and
              auth[1 + full] == 'AUTHENTICATE +',
              'framing wrong: %r' % [len(l) for l in auth[:6]])
        check(max(r.conn.auth_chunks) <= 400, 'chunk > 400')
        check_registered_once(r)
        no_secret_on_wire(r, [PW])
    user = 'v' * 500
    box = {}

    def h2(c):
        box['res'] = scram_server(c, negotiate(c), user, PW, expect_user=user)
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'd2-client-first-uneven', h2,
                     rc_basic(user=user))
    check((box.get('res') or {}).get('result') == '903', 'uneven exchange failed')
    check(r.conn.auth_chunks[0] == 400 and r.conn.auth_chunks[1] < 400,
          'chunks %r' % r.conn.auth_chunks)

    # server-first reassembly: exactly 400, 800 and uneven (936) characters
    for sf_len in (300, 600, 702):
        box = {}

        def h3(c, sf_len=sf_len):
            box['res'] = scram_server(c, negotiate(c), USER, PW, sf_len=sf_len)
            c.settle()
        r = run_scenario(ctx.binary, ctx.tmp, 'd3-server-first-%d' % sf_len,
                         h3, rc_basic())
        check((box.get('res') or {}).get('result') == '903',
              'server-first of %d bytes: %r' % (sf_len, box.get('res')))
        check_registered_once(r)

    def h4(c):
        negotiate(c)
        c.send('AUTHENTICATE +')
        c.expect('AUTHENTICATE ')
        c.send('AUTHENTICATE ' + 'A' * 404)
        assert c.expect('AUTHENTICATE ', 3.0) == 'AUTHENTICATE *'
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'd4-oversized-chunk', h4, rc_basic())
    check_registered_once(r)
    check(contains(r.text, 'oversized AUTHENTICATE chunk'), 'no message')

    def h5(c):
        negotiate(c)
        c.send('AUTHENTICATE +')
        c.expect('AUTHENTICATE ')
        for _ in range(30):
            c.send('AUTHENTICATE ' + 'A' * 400)
        assert c.expect('AUTHENTICATE *', 5.0) == 'AUTHENTICATE *'
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'd5-unbounded-challenge', h5, rc_basic())
    check_registered_once(r)
    check(contains(r.text, 'challenge is too long'), 'no message')

    def h6(c):
        c.expect('CAP LS')
        c.send('AUTHENTICATE +')
        c.send(':test.server CAP * LS :sasl=SCRAM-SHA-256')
        c.expect('CAP REQ')
        c.send('AUTHENTICATE +')
        c.send(':test.server CAP * ACK :sasl')
        c.expect('AUTHENTICATE SCRAM-SHA-256')
        c.send('AUTHENTICATE +')
        c.expect('AUTHENTICATE ')
        c.send(':test.server 904 * :nope')
        c.send('AUTHENTICATE +')
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'd6-stray-authenticate', h6, rc_basic())
    check_registered_once(r)
    check('AUTHENTICATE *' not in r.lines, 'reacted to a stray AUTHENTICATE')


def make_cert(tmpdir):
    cert = os.path.join(tmpdir, 'cert.pem')
    key = os.path.join(tmpdir, 'key.pem')
    subprocess.run(['openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes',
                    '-keyout', key, '-out', cert, '-days', '2',
                    '-subj', '/CN=127.0.0.1',
                    '-addext', 'subjectAltName=IP:127.0.0.1'],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return cert, key


def scen_e(ctx):
    def h(c):
        c.expect('CAP LS')
        c.send(':test.server CAP * LS :sasl=PLAIN,EXTERNAL')
        assert c.expect('CAP REQ', 1.5) is None, 'sasl requested'
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'e1-plain-refused', h,
                     rc_basic(mech='PLAIN'))
    check_registered_once(r)
    check(contains(r.text, 'refusing PLAIN'), 'no refusal message')
    check(not any(l.startswith('AUTHENTICATE') for l in r.lines), 'AUTHENTICATE sent')
    no_secret_on_wire(r, [PW, 'correct horse'])

    def h2(c):
        c.expect('CAP LS')
        c.send(':test.server CAP * LS :sasl')
        c.expect('CAP REQ', 1.5)
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'e2-plain-default-refused', h2,
                     rc_basic(mech=None))
    check_registered_once(r)
    check(contains(r.text, 'refusing PLAIN'), 'no refusal message')
    no_secret_on_wire(r, [PW])

    box = {}

    def h3(c):
        mech = negotiate(c, caps='sasl=PLAIN,SCRAM-SHA-256')
        assert mech == 'SCRAM-SHA-256', mech
        box['res'] = scram_server(c, mech, USER, PW)
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'e3-plain-then-scram', h3,
                     rc_basic(mech='PLAIN,SCRAM-SHA-256'))
    check((box.get('res') or {}).get('result') == '903', 'SCRAM fallback failed')
    no_secret_on_wire(r, [PW])

    def h4(c):
        c.expect('CAP LS')
        c.send(':test.server CAP * LS :sasl=EXTERNAL')
        c.expect('CAP REQ', 1.5)
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'e4-external-refused', h4,
                     rc_basic(mech='EXTERNAL', password=None))
    check_registered_once(r)
    check(contains(r.text, 'refusing EXTERNAL'), 'no refusal message')

    # ---- TLS ----
    if not ctx.tls_binary:
        SKIPPED.append('e5-e7 (PLAIN/EXTERNAL over TLS): no TLS-capable binary '
                       '(use --tls-binary)')
        return
    cert, key = make_cert(ctx.tmp)
    tls_rc = ['set ssl_verify_certificate off']
    sa = '!127.0.0.1 %(port)d'
    box = {}

    def h5(c):
        assert negotiate(c, caps='sasl=PLAIN,SCRAM-SHA-256') == 'PLAIN'
        c.send('AUTHENTICATE +')
        box['payload'] = recv_auth(c)
        c.send(':test.server 903 * :SASL authentication successful')
        c.settle()
    r = run_scenario(ctx.tls_binary, ctx.tmp, 'e5-plain-over-tls', h5,
                     tls_rc + rc_basic(mech='PLAIN,SCRAM-SHA-256'),
                     server_arg=sa, tls=(cert, key))
    check(box.get('payload') == b'\x00' + USER.encode() + b'\x00' + PW.encode(),
          'PLAIN payload %r' % box.get('payload'))
    check_registered_once(r)
    check(not contains(r.text, 'not encrypted'), 'bogus plaintext warning')

    box = {}
    azid = 'z' * 420

    def h6(c):
        negotiate(c, caps='sasl=PLAIN')
        c.send('AUTHENTICATE +')
        box['payload'] = recv_auth(c)
        c.send(':test.server 903 * :SASL authentication successful')
        c.settle()
    r = run_scenario(ctx.tls_binary, ctx.tmp, 'e6-plain-chunked', h6,
                     tls_rc + rc_basic(mech='PLAIN', authzid=azid),
                     server_arg=sa, tls=(cert, key))
    check(box.get('payload') ==
          azid.encode() + b'\x00' + USER.encode() + b'\x00' + PW.encode(),
          'PLAIN payload with authzid wrong')
    check(r.conn.auth_chunks[:1] == [400] and len(r.conn.auth_chunks) == 2,
          'chunks %r' % r.conn.auth_chunks)
    check_registered_once(r)

    box = {}

    def h7(c):
        assert negotiate(c, caps='sasl=EXTERNAL') == 'EXTERNAL'
        c.send('AUTHENTICATE +')
        box['arg'] = c.expect('AUTHENTICATE ')
        c.send(':test.server 903 * :SASL authentication successful')
        c.settle()
    r = run_scenario(ctx.tls_binary, ctx.tmp, 'e7-external-over-tls', h7,
                     tls_rc + rc_basic(mech='EXTERNAL', password=None, user=None),
                     server_arg=sa, tls=(cert, key))
    check(box.get('arg') == 'AUTHENTICATE +', 'EXTERNAL payload %r' % box.get('arg'))
    check_registered_once(r)

    box = {}

    def h8(c):
        box['res'] = scram_server(c, negotiate(c), USER, PW)
        c.settle()
    r = run_scenario(ctx.tls_binary, ctx.tmp, 'e8-scram-over-tls', h8,
                     tls_rc + rc_basic(), server_arg=sa, tls=(cert, key))
    check((box.get('res') or {}).get('result') == '903', 'SCRAM over TLS failed')
    check(not contains(r.text, 'not encrypted'), 'bogus plaintext warning')


def scen_f(ctx):
    for num, text, label in ((902, 'Nickname is locked', 'nickname is locked'),
                             (904, 'SASL authentication failed',
                              'authentication failed (904)'),
                             (905, 'SASL message too long', 'too long'),
                             (906, 'SASL authentication aborted', 'aborted')):
        def h(c, num=num, text=text):
            negotiate(c)
            c.send('AUTHENTICATE +')
            c.expect('AUTHENTICATE ')
            c.send(':test.server %d * :%s' % (num, text))
            c.settle()
        r = run_scenario(ctx.binary, ctx.tmp, 'f1-numeric-%d' % num, h, rc_basic())
        check_registered_once(r)
        check(contains(r.text, label), 'no message for %d' % num)
        no_secret_on_wire(r, [PW])

    def h2(c):
        negotiate(c)
        c.send(':test.server 907 * :You have already authenticated')
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'f2-907', h2, rc_basic())
    check_registered_once(r)

    def h3(c):
        negotiate(c)
        c.send(':test.server 908 * PLAIN,EXTERNAL :are available SASL mechanisms')
        c.send(':test.server 904 * :SASL authentication failed')
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'f3-908-missing', h3, rc_basic())
    check_registered_once(r)
    check(contains(r.text, 'mechanisms: PLAIN,EXTERNAL'), '908 list not shown')
    check(contains(r.text, 'SCRAM-SHA-256 is not among them'), 'no explanation')
    check('AUTHENTICATE *' not in r.lines, 'aborted although nothing started')

    box = {}

    def h4(c):
        mech = negotiate(c)
        c.send(':test.server 908 * SCRAM-SHA-256,PLAIN :are available SASL mechanisms')
        c.send(':test.server 901 * alice!a@host :You are now logged out')
        box['res'] = scram_server(c, mech, USER, PW)
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'f4-908-901-informational', h4, rc_basic())
    check((box.get('res') or {}).get('result') == '903', 'exchange broken')
    check(contains(r.text, 'logged out'), '901 text not shown')
    check_registered_once(r)

    def h6(c):
        negotiate(c)
        c.send('AUTHENTICATE +')
        c.expect('AUTHENTICATE ')
        c.send(':test.server 903 * :SASL authentication successful')
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'f6-premature-903', h6, rc_basic())
    check_registered_once(r)
    check(contains(r.text, 'before the exchange was complete'), 'accepted')

    def h7(c):
        c.expect('CAP LS')
        c.send(':test.server CAP * LS :sasl=SCRAM-SHA-256')
        c.expect('CAP REQ')
        c.send(':test.server CAP * NAK :sasl')
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'f7-nak', h7, rc_basic())
    check_registered_once(r)
    check(contains(r.text, 'refused the sasl capability'), 'no message')

    def h8(c):
        c.expect('CAP LS')
        c.send(':test.server CAP * LS :draft/sasl-foo -sasl sasl2 xsasl sasl-x=1 SASL=PLAIN away-notify')
        assert c.expect('CAP REQ', 1.5) is None, 'look-alike capability requested'
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'f8-not-offered', h8, rc_basic())
    check_registered_once(r)
    check(contains(r.text, 'does not offer the sasl capability'), 'no message')

    box = {}

    def h9(c):
        c.expect('CAP LS')
        c.send(':test.server CAP * LS * :multi-prefix away-notify')
        c.send(':test.server CAP * LS * :server-time account-tag')
        assert c.expect('CAP REQ', 0.7) is None, 'REQ before the list ended'
        c.send(':test.server CAP * LS :sasl=SCRAM-SHA-256 batch')
        c.expect('CAP REQ')
        c.send(':test.server CAP * ACK :sasl')
        mech = c.expect('AUTHENTICATE ')[len('AUTHENTICATE '):]
        box['res'] = scram_server(c, mech, USER, PW)
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'f9-multiline-ls', h9, rc_basic())
    check((box.get('res') or {}).get('result') == '903', 'multi-line LS failed')
    check_registered_once(r)

    def h10(c):
        c.expect('CAP LS')
        c.send(':test.server CAP * LS :sasl=EXTERNAL,PLAIN')
        assert c.expect('CAP REQ', 1.5) is None
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'f10-mech-not-offered', h10, rc_basic())
    check_registered_once(r)
    check(contains(r.text, 'does not offer SCRAM-SHA-256'), 'no message')

    def h12(c):
        negotiate(c)
        c.send('AUTHENTICATE +')
        c.expect('AUTHENTICATE ')
        c.send(':test.server CAP * DEL :sasl')
        assert c.expect('AUTHENTICATE ', 2.0) == 'AUTHENTICATE *'
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'f12-cap-del', h12, rc_basic())
    check_registered_once(r)

    def h13(c):
        c.expect('CAP LS')
        c.send(':test.server CAP * LS :sasl=SCRAM-SHA-256')
        c.expect('CAP REQ')
        c.send(':test.server CAP * ACK :-sasl')
        assert c.expect('AUTHENTICATE ', 1.0) is None
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'f13-ack-minus-sasl', h13, rc_basic())
    check_registered_once(r)

    def h14(c):
        c.expect('CAP LS')
        for l in (':test.server CAP', ':test.server CAP *', ':test.server CAP * LS',
                  ':test.server 421', ':test.server AUTHENTICATE',
                  ':test.server CAP * LS :sasl=SCRAM-SHA-256'):
            c.send(l)
        c.expect('CAP REQ')
        c.send(':test.server CAP * ACK')
        c.send(':test.server CAP * ACK :sasl')
        c.expect('AUTHENTICATE SCRAM-SHA-256')
        c.send('AUTHENTICATE')
        c.send(':test.server 908')
        c.send(':test.server 903')
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'f14-malformed-input', h14, rc_basic())
    check_registered_once(r)


def scen_g(ctx):
    sp = '127.0.0.1:%%(port)d:%s' % SERVERPW
    box = {}

    def h(c):
        box['res'] = scram_server(c, negotiate(c), USER, PW)
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'g1-pass-success', h, rc_basic(),
                     server_arg=sp)
    check((box.get('res') or {}).get('result') == '903', 'exchange failed')
    check_registered_once(r, pw=SERVERPW)

    def h2(c):
        negotiate(c)
        c.send('AUTHENTICATE +')
        c.expect('AUTHENTICATE ')
        c.send(':test.server 904 * :SASL authentication failed')
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'g2-pass-failure', h2, rc_basic(),
                     server_arg=sp)
    check_registered_once(r, pw=SERVERPW)

    def h3(c):
        c.expect('CAP LS')
        c.send(':test.server 421 * CAP :Unknown command')
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'g3-pass-421', h3, rc_basic(),
                     server_arg=sp)
    check_registered_once(r, cap_end=0, pw=SERVERPW)

    def h4(c):
        c.expect('CAP LS')
        c.settle(timeout=14.0)
    r = run_scenario(ctx.binary, ctx.tmp, 'g4-pass-timeout', h4,
                     rc_basic(timeout=2), server_arg=sp)
    check_registered_once(r, pw=SERVERPW)

    def h5(c):
        c.expect('CAP LS')
        c.send(':test.server CAP * LS :away-notify')
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'g5-pass-no-sasl-cap', h5, rc_basic(),
                     server_arg=sp)
    check_registered_once(r, pw=SERVERPW)

    def h6(c):
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'g6-no-sasl-configured', h6,
                     ['set realname x'], server_arg=sp)
    check_registered_once(r, cap_end=0, pw=SERVERPW)
    check(r.conn.count(r'CAP ') == 0, 'CAP traffic although SASL is not configured')
    check(not contains(r.text, 'SASL:'), 'SASL messages although not configured')


def scen_h(ctx):
    def plain(c):
        c.settle()

    def case(name, rc, msg):
        r = run_scenario(ctx.binary, ctx.tmp, name, plain, rc)
        check_registered_once(r, cap_end=0)
        check(r.conn.count(r'CAP ') == 0, 'unexpected CAP traffic')
        check(contains(r.text, msg), 'expected message %r' % msg)
        no_secret_on_wire(r, [PW])

    case('h1-unknown-mechanism', rc_basic(mech='SCRAM-SHA-256,FOO'),
         "unknown mechanism 'FOO'")
    case('h2-plus-mechanism', rc_basic(mech='SCRAM-SHA-256-PLUS'),
         'channel binding is not supported')
    case('h3-username-no-password', rc_basic(password=None),
         'SASL_PASSWORD is not set')
    case('h4-authzid-only', rc_basic(password=None, user=None, authzid='x'),
         'SASL_PASSWORD is not set')
    case('h5-old-spelling', rc_basic(mech='SCRAM-SHA256'),
         "unknown mechanism 'SCRAM-SHA256'")

    box = {}

    def h(c):
        mech = negotiate(c, caps='sasl=SCRAM-SHA-1,PLAIN')
        box['mech'] = mech
        box['res'] = scram_server(c, mech, USER, PW)
        c.settle()
    r = run_scenario(ctx.binary, ctx.tmp, 'h6-preference-list', h,
                     rc_basic(mech='SCRAM-SHA-512, scram-sha-256 ,SCRAM-SHA-1'))
    check(box.get('mech') == 'SCRAM-SHA-1', 'picked %r' % box.get('mech'))
    check((box.get('res') or {}).get('result') == '903', 'exchange failed')
    check(contains(r.text, 'does not offer SCRAM-SHA-512'), 'no skip message')

    r = run_scenario(ctx.binary, ctx.tmp, 'h7-set-masks-password',
                     lambda c: None, rc_basic(), no_server=True,
                     extra_cmds=['/set sasl_password', '/set sasl_', '/set'])
    t = re.sub(r'\s+', ' ', r.text)
    check('Current value of SASL_PASSWORD is <HIDDEN>' in t,
          'SASL_PASSWORD not shown as <HIDDEN>')
    check('horse' not in r.text, 'password displayed')


def scen_p(ctx):
    CURRENT[0] = 'p-primitives'
    exe = os.path.join(ctx.tmp, 'sasl-crypto-test')
    cmd = ['gcc', '-std=gnu17', '-Wall', '-I' + os.path.join(ROOT, 'include'),
           '-DHAVE_CONFIG_H', '-o', exe,
           os.path.join(HERE, 'sasl-crypto-test.c'),
           os.path.join(ROOT, 'source', 'saslcrypto.c'),
           os.path.join(ROOT, 'source', 'sha-1.c')]
    p = subprocess.run(cmd, capture_output=True, text=True)
    if p.returncode != 0 or p.stderr.strip():
        fail('could not build sasl-crypto-test cleanly: %s' % p.stderr[:400])
        return
    p = subprocess.run([exe], capture_output=True, text=True, timeout=60)
    check(p.returncode == 0 and p.stdout.startswith('OK'),
          'known-answer tests failed:\n' + p.stdout[-800:])


class Ctx:
    pass


def tls_capable(binary):
    if not binary or not os.path.exists(binary):
        return False
    with open(binary, 'rb') as f:
        return b'SSL connect in progress' in f.read()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--binary', default=DEFAULT_BINARY)
    ap.add_argument('--tls-binary', default=None)
    ap.add_argument('groups', nargs='*')
    args = ap.parse_args()
    if not os.path.exists(args.binary):
        print('missing %s: build the client first (make)' % args.binary)
        return 1
    ctx = Ctx()
    ctx.binary = args.binary
    ctx.tls_binary = args.tls_binary if tls_capable(args.tls_binary) else None
    if tls_capable(ctx.binary) and not ctx.tls_binary:
        ctx.tls_binary = ctx.binary
    groups = [('p', scen_p), ('a', scen_a), ('b', scen_b), ('c', scen_c),
              ('d', scen_d), ('e', scen_e), ('f', scen_f), ('g', scen_g),
              ('h', scen_h)]
    with tempfile.TemporaryDirectory(prefix='sz-sasl-') as tmp:
        ctx.tmp = tmp
        for name, fn in groups:
            if args.groups and name not in args.groups:
                continue
            log('== group %s' % name)
            before = len(FAILURES)
            try:
                fn(ctx)
            except Exception as e:
                import traceback
                traceback.print_exc()
                fail('exception %s: %s' % (type(e).__name__, e))
            log('  %s' % ('ok' if len(FAILURES) == before else 'FAILED'))
    print()
    for s in SKIPPED:
        print('SKIPPED: %s' % s)
    if FAILURES:
        print('%d FAILURE(S):' % len(FAILURES))
        for f in FAILURES:
            print('  ' + f)
        return 1
    print('ALL SASL SCENARIOS PASSED')
    return 0


if __name__ == '__main__':
    sys.exit(main())
