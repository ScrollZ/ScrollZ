# ScrollZ WebSocket support (IRCv3) — plan, status & next steps

Spec: https://ircv3.net/specs/extensions/websocket (+ RFC 6455 for handshake/framing).
Architecture decision: **Option A — native minimal RFC 6455 implementation**
(`source/websocket.c` + `include/websocket.h` + `source/sha-1.c`).

---

## Workflow rules (READ FIRST)

**Implement in chunks, one chunk per short session. Never try to do a whole
phase — let alone several phases — in one long-running session; long sessions
overflow the agent context and produce half-finished, unverified work.**

For every chunk:

1. Pick the **next unchecked chunk** below (top-to-bottom order).
2. Implement **only that chunk**. Keep the diff small and focused.
3. Verify: build must be clean (`make` in `source/`), and run the chunk's
   stated check (test server, harness, regression).
4. **Update this file in the same change**: tick the chunk's checkboxes,
   update the Status table and the "Current next step" section, and note the
   date of verification in the Compliance audit if protocol behavior changed.
5. Commit the chunk separately.
6. Stop. Do not start the next chunk in the same session.

A fresh session resumes by reading this file: Status table → "Current next
step" → first unchecked chunk.

---

## Current status (verified against code, 2026-12-12)

| Area | State |
|---|---|
| Phase 0 — decisions & prerequisites | **DONE** (Option A; `binary.ircv3.net` preferred; `ws://` parsed in `/server`) |
| Phase 1 — WS core + SHA-1 | **DONE**, spec-compliant, verified with standalone harness |
| Phase 2a — `Server` struct, connect, handshake, close | **DONE** (handshake wired in `login_to_server()`, not `connect_to_server_direct()`; works equivalently) |
| Phase 2b — read path | **DONE** — `do_server()` read loop uses `ws_read_line()` when `ws_mode` (select() peek, 1s budget, same contract as `dgets()`); verified in-client + harness |
| Phase 2c — write path | **DONE** (2026-12-12) — `send_to_server()` wraps lines with `ws_send_line()` when `ws_mode`; NICK/USER/JOIN/QUIT round-trip verified |
| Phase 2d — auto-reconnect | **DONE** (2026-12-12) — reconnect rebinds `ws_new()` + re-handshakes, verified with `tools/ws-reconnect-server.py` (simulated drop) and kill/restart test |
| Phase 3 — config & UX (persistence, flag, help) | **DONE** (2026-12-12) — `enable_ws` per-server flag; `/server -WS`, `ws://`/`wss://` prefix (server cmd, `IRCSERVER`, command line); persisted across re-connects; `W` marker in server lists; `enable ws` trace; help text |
| Phase 4 — `wss://` (TLS) | **DONE** (2026-12-12) — TLS upgrade before the WS handshake via crypto-agnostic transport hooks (`ws_set_ssl()`); OpenSSL path verified end-to-end with `tools/wss-test.c` |
| Phase 5 — testing & hardening | **DONE** (2026-12-12: harness hardening scenarios + plain TCP/SSL in-client regression; optional real-network test deferred — no WS-capable ircd in the test environment) |
| Phase 6 — documentation | **DONE** (2026-12-12) — `doc/ScrollZ.doc` section 8.4 (ws/wss syntax, defaults, `W` marker, limitations: direct mode only, no ircio/ircflush/wserv) + `help/server` done with Phases 3/4; ChangeLog entry added |

### Compliance audit vs. the IRCv3 websocket spec

| Requirement | Status | Where |
|---|---|---|
| Client requests `binary.ircv3.net`, `text.ircv3.net` in order of preference | DONE | `websocket.c: ws_client_handshake()` |
| Verify `101` + `Upgrade`/`Connection` headers + `Sec-WebSocket-Accept` (SHA-1) | DONE | `websocket.c`, `sha-1.c` |
| One IRC line per WS message, no trailing CR/LF | DONE | `ws_send_line()` strips trailing CR/LF |
| Client→server frames masked (RFC 6455 §5.1) | DONE | `ws_build_frame()` |
| Handle server fragmentation (cont. frames), ping→pong, close | DONE | `ws_pump()` |
| Message size limit enforced (anti-DoS) | DONE | `WS_MAX_MESSAGE` = 4096 |
| Non-minimal length encoding rejected (126/127 forms) | DONE (2026-12-12, Phase 5: 127-form minimal check added — previously only the 126 form was rejected; harness-verified) | `ws_decode_frame()` |
| Send close frame (1000) on disconnect | DONE (core) | `ws_close()` — wired into `HandleClosedConn()` |
| Connection via `ws://` / `wss://` URIs, default ports 80/443 | DONE | Both schemes parsed in `/server`, `IRCSERVER`/command-line server list; ports 80/443 defaults; persisted via `enable_ws`/`enable_ssl` |
| `wss://` TLS path | DONE | Phase 4 — TLS upgrade in `login_to_server()` before `ws_client_handshake()`; `ws_set_ssl()` transport hooks; OpenSSL verified end-to-end (2026-12-12) |
| Read path integration | DONE | Phase 2b — `ws_read_line()` in `do_server()` |
| Write path integration (`send_to_server()`) | DONE | Phase 2c — `ws_send_line()` branch in `send_to_server()` |
| Auto-reconnect with re-handshake | DONE | Phase 2d — verified end-to-end |
| User-visible configuration (persistence, flag, help) | DONE | Phase 3 — `-WS` flag, `ws://` prefix, `enable_ws` persistence, `W` marker, help |

Verified working (2026-12-12, chunk 2c): `send_to_server()` write path —
NICK/USER/JOIN/QUIT all round-trip against `tools/ws-test-server.py` as
masked frames (server logs each received line, echoes it back; MOTD and
JOIN render in-client), WS ping→pong OK, clean close (status 1000).
Plain-TCP regression (fake server, port 9003): raw `NICK`/`USER` with
trailing `\n` still sent unframed.

Verified working (2026-12-12): standalone harness (`tools/ws-test.c` +
`tools/ws-test-server.py`) PASS: handshake, subprotocol negotiation,
masking, echo round-trip, fragmented message reassembly, 16-bit length frames,
ping→pong, clean close (status 1000). In-client integration run
(`./source/scrollz -d -q -n -t` + `/server ws://127.0.0.1:9001`):
handshake + `binary.ircv3.net` negotiated, 375/001/002 displayed, fragmented
376 reassembled (triggers `ScrollZLoad()`; display suppressed by
default `SHOW_END_OF_MSGS=0`). Full project builds clean (`sha-1.o`/
`websocket.o` already in `source/Makefile.in` OBJECTS; gnu17 + `-Wno-error`
flags).

Verified working (2026-12-12, Phase 4): full clean rebuild; TLS harness
(`tools/wss-test.c` against `tools/wss-test-server.py` — a self-signed-cert
TLS listener that reuses the plain test server's framing via import) shows a
TLS 1.3 session established **before** the HTTP upgrade, the WebSocket
handshake completing inside it, all 8 behavioural checks passing
(subprotocol negotiation, fragment reassembly, 200-byte 16-bit-length line,
masking, ping→pong, close handshake) and a clean client exit. Plain `ws://`
regression (`tools/ws-test*`) still passes. In-client, `/server wss://host`
connects with the default port 443 and stores `enable_ssl`, so re-connects
stay on TLS.

Verified working (2026-12-12, Phase 5 chunk 1): `tools/ws-test-server.py
--hardening` + `tools/ws-test.c ... hardening` — after the basic scenario,
four adversarial scenarios on fresh connections all PASS: (1) non-minimal
64-bit length frame rejected (RFC 6455 §5.2; `ws_decode_frame()` minimal
check added), (2) 64-bit frame declaring 4 GiB rejected from the header
without buffering (only 64 bytes ever sent), (3) fragmented message of
3×3000 bytes rejected when the accumulated size exceeds `WS_MAX_MESSAGE`,
(4) CLOSE frame mid-message: partial message dropped, close echoed
(status 1000, verified server-side), clean EOF reported. Full project
builds clean; plain-WS and TLS (`wss-test`) regressions still pass.

Verified working (2026-12-12, Phase 5 chunk 2): plain TCP and SSL
regression, run in-client (pty-driven `./source/scrollz -d -q -n -t`) against
the new `tools/fake-irc-server.py` on committed HEAD (unrelated SSL WIP
parked in `git stash` during the run):
- **Plain TCP** (`/server 127.0.0.1 9003`): registration sent as raw
  unframed LF-terminated lines (`NICK`/`USER`/`JOIN`/`QUIT` all seen
  server-side — note ScrollZ terminates plain/SSL server lines with a bare
  `\n`, as verified back in chunk 2c), welcome burst (001/002/376) and
  JOIN echo rendered in-client, clean `/quit`. Server reports PASS.
- **SSL / OpenSSL** (`/server !127.0.0.1 9445`, the classic `!` prefix;
  `SSL_VERIFY_CERTIFICATE OFF` for the self-signed test cert): TLS handshake
  via `login_to_server()`'s OpenSSL path ("SSL connect in progress ..."),
  cert warning shown as expected, same NICK/USER/JOIN/QUIT + welcome inside
  TLS, clean `/quit`. Server reports PASS.
No WebSocket framing leaked into either classic path. The optional
real-network item stays deferred (no WS-capable ircd installed).

---

## Current next step

**All phases DONE (2026-12-12).** Phase 6 finished: limitations note in
`doc/ScrollZ.doc` completed (direct mode only; ircio/ircflush/wserv not
available for WS servers) and ChangeLog entry added (`ScrollZ.addon` is a
user-script directory, not a changelog — no update needed there).
The optional real-network end-to-end (Erg/InspIRCd with WS listener,
CAP/SASL) remains deferred — no WS-capable ircd in the test environment.
The plan is complete; nothing left in the checklists.

---

## Remaining work (checklists)

### Phase 2 — Integration into the connection lifecycle

#### Chunk 2b — Read path (DONE 2026-12-12)
- [x] `source/server.c` main read loop (`do_server()`, `dgets()` on
      `server_list[i].read`): if `ws_mode`, use `ws_read_line()` into `bufptr`
      instead of `dgets()`, respecting the same contract (line without CRLF,
      0=EOF, -1=error) so `parse_server()` is unchanged. Note: `ws_read_line()`
      keeps partial frames internally, so `add_to_server_buffer()` is skipped
      for WS reads (`if (!ws_read)` guard on the `case -1:` path).
- [x] Non-blocking guard: when no complete line is queued (`line_head >=
      nlines`), peek the socket with `select()` (1s budget, same as
      `dgets_timeout(1)`) before the blocking `read()` inside
      `ws_read_line()`; timeout maps to `junk = -1` (existing `real_continue`
      path). `dgets_errno = -1` on `ws_read_line() <= 0` for a sensible
      "closed" message.
- [x] Check: build clean (only pre-existing warnings); `/server
      ws://127.0.0.1:9001` against `tools/ws-test-server.py`: handshake +
      subprotocol OK, MOTD lines (375/001/002) appear, fragmented 376
      reassembled (ScrollZLoad fires); `/nick` does NOT echo back — expected
      until 2c (raw bytes are invalid frames, server logs `unknown opcode`).
      Harness `tools/ws-test.c` PASS (ping→pong, masking, fragmentation,
      16-bit lengths, clean close).

#### Chunk 2c — Write path (DONE 2026-12-12)
- [x] `source/server.c` `send_to_server()` (~l.2880): added a `ws_mode`
      branch inside the `do_hook(RAW_SEND_LIST, ...)` block that calls
      `ws_send_line(server_list[server].ws, lbuf)` instead of the
      `send()`/`gnutls_record_send()`/`SSL_write()` chain; the SSL branches
      are kept as the `else` path (wss:// is Phase 4). The trailing `\n`
      appended by `strmcat()` is stripped by `ws_send_line()`; partial
      writes are handled by the core's blocking `ws_write_all()`. The QUIT
      in `HandleClosedConn()` was already WS-aware.
- [x] Check: build clean (only pre-existing warnings); pty-driven client
      (`-d -q -n -t` + `/server ws://127.0.0.1:900x`) against
      `tools/ws-test-server.py`: NICK/USER/JOIN/QUIT all received as masked
      frames and echoed back (MOTD + JOIN rendered in-client), WS ping→pong
      OK, close frame status 1000. Plain-TCP regression (fake server,
      port 9003): raw `NICK`/`USER` + `\n` still sent unframed.

#### Chunk 2d — Auto-reconnect verification (DONE 2026-12-12)
- [x] `AUTO_RECONNECT` path (~l.453-484) + `get_connected()`: confirmed that
      reconnect rebinds a fresh `WebSocket` (done in
      `connect_to_server_direct()`) and re-runs `ws_client_handshake()` (done
      in `login_to_server()`). `ws_mode` persists in the server list across
      disconnects, and both `close_server()` and `connect_to_server_direct()`
      free any stale `ws` state before rebinding — no changes needed there.
      Fix applied: `ws_read_line()` no longer prints "WebSocket: read error"
      for connection-level errnos (`ECONNREFUSED`/`ECONNRESET`/`ECONNABORTED`/
      `EPIPE`/`ENOTCONN`) — these occur when a non-blocking reconnect connect()
      fails after being reported pending, and the caller already reports the
      disconnect; previously the line surfaced as a scary spurious message.
- [x] Check: new `tools/ws-reconnect-server.py` (Python 3 stdlib, listens
      across connections) verifies the deterministic path: connection #1 gets
      MOTD #1, then a CLOSE frame on the client's first line (simulated drop
      with the listener still up); the client auto-reconnects and performs
      handshake #2 (rebind + re-handshake proven), receives MOTD #2, answers
      the server PING, and exits with a clean close frame (status 1000) —
      server reports `PASS`. Kill/restart test with `ws-test-server.py`:
      server process killed mid-session → client detects the drop, reconnect
      attempt to the dead port fails cleanly (no crash, no spurious WS error),
      state fully reset; manual `/server ws://...` after restart reconnects
      and re-handshakes. Standalone harness `tools/ws-test.c` re-run: PASS.
      Leak check by inspection (valgrind unavailable): `ws_free()` in
      `close_server()` and in the rebind path of `connect_to_server_direct()`;
      consumed line slots nulled in `ws_read_line()`. Build clean.

### Phase 3 — Configuration & UX (DONE 2026-12-12)
- [x] Formal URI parsing: `ws://host[:port]` accepted in `/server`,
      `build_server_list()` (`IRCSERVER` env var and command line) and
      stored via the new persistent `enable_ws` field in `struct Server`
      (`include/server.h`).  `ws://` defaults to port 80, `wss://` to 443
      (TLS still rejected, Phase 4).  Backward-compatible storage is moot:
      `read_server_file()` is dead code (`SERVERS_FILE` commented out in
      `include/config.h`), so there is no on-disk server-list format to
      migrate; `enable_ws` is in-memory only, mirroring `enable_ssl`.
- [x] User-facing flag/setting following the `enable_ssl` pattern:
      `/server -WS` (next to `-SSL`), `ws://`/`wss://` name prefix (next
      to `!`), `enable_ws` set on a successful connect and re-applied in
      `connect_to_server()` so `/server <name|number>`, `+`/`-` cycling
      and `AUTO_RECONNECT` reuse the WebSocket transport; `W` marker in
      `display_server_list()` and `ListServers()` next to the SSL `!`;
      `enable ws` line in `TraceServerInfo()`.  No `/set` variable added
      (`enable_ssl` has none either — both are per-server/per-connection
      flags).
- [x] Help text: `help/server` (`-WS` usage + flag, `ws://` note next to
      the `!`/SSL paragraph) and `doc/ScrollZ.doc` (new section 8.4
      "Connecting via WebSocket (IRCv3 ws://)": syntax, defaults,
      `W` marker, limitations).  Check: clean `make` (only pre-existing
      warnings); `wss://` still cleanly rejected.

### Phase 4 — `wss://` (TLS) (DONE 2026-12-12)
- [x] TLS upgrade **before** `ws_client_handshake()`, reusing the gnutls /
      openssl paths in `login_to_server()`. Done as: `WSSconnect` global
      (set by `/server wss://` and `build_server_list()`, mirroring the
      existing `SSLconnect` lifecycle and reset in `connect_to_server()`);
      `login_to_server()` upgrades to TLS, then calls `ws_attach_ssl(server)`
      which attaches crypto-agnostic read/write/pending adapters
      (`ws_gnutls_*` / `ws_openssl_*`, guarded by
      `#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)`) via the new
      `ws_set_ssl()` hook; `websocket.c` routes every read/write (handshake
      included) through the hooks and falls back to raw fd I/O when detached.
      `pending_fn` is mandatory (not sugar): decrypted data can sit in TLS
      buffers, invisible to `select()` on the fd — the read loop consults it
      before the peek. Control frames use a blocking TLS write (no
      `O_NONBLOCK` trick over TLS: a partial record cannot be resumed).
- [x] Default port 443 for `wss://` when none given:
      `port_num = WSSconnect ? 443 : 80;` in `/server`; `build_server_list()`
      uses the same 80/443 defaults and stores `enable_ssl` on wss entries
      (re-connects stay on TLS, like `enable_ws`).
- [x] Fallback error without SSL: `/server wss://...` now says
      "wss:// (WebSocket over TLS) requires a build with SSL support" when
      built without `HAVE_SSL`/`HAVE_OPENSSL` (the old "not supported yet"
      rejection is gone in SSL builds). Without SSL, `IRCSERVER`/command-line
      wss entries degrade to plain WS on 443 (fails loudly against a real
      wss endpoint).
- [x] Dependency: OpenSSL 3.5.5 present; tested with a local TLS-terminating
      WS server: `tools/wss-test-server.py` (self-signed cert generated on
      the fly with the `openssl` CLI) + `tools/wss-test.c` — TLS 1.3, all 8
      checks pass, clean exit. GnuTLS adapter written but untestable here
      (OpenSSL-only build).

### Phase 5 — Testing & hardening
- [x] Re-run `tools/ws-test` + extend test server: 64-bit length frames,
      oversized-message rejection, close mid-message. (2026-12-12:
      `ws-test-server.py --hardening` + `ws-test.c ... hardening`; added
      the missing 127-form non-minimal check to `ws_decode_frame()` —
      all four scenarios PASS, see Compliance audit.)
- [ ] Optional: real network (Erg/InspIRCd with WS listener) end-to-end with
      CAP/SASL. (Deferred 2026-12-12: no Erg/InspIRCd/inspircd or any
      WS-capable ircd installed in the test environment and the item is
      optional per this plan; revisit if one becomes available.)
- [x] Regression: plain TCP and SSL connections still fine. (2026-12-12:
      in-client pty-driven run against new `tools/fake-irc-server.py` —
      plain TCP port 9003 and OpenSSL TLS port 9445; see "Verified
      working" below.)

### Phase 6 — Documentation (DONE 2026-12-12)
- [x] `doc/ScrollZ.doc`: ws/wss syntax, defaults, limitations (v1: direct
      mode only; no ircio/ircflush/wserv process mode). (Syntax/defaults/
      `W` marker/limitations done with Phase 4, 2026-12-12; limitations
      note completed 2026-12-12 to explicitly name ircio/ircflush/wserv.)
- [x] Update `ScrollZ.addon` / ChangeLog if the project convention
      requires. (ChangeLog updated 2026-12-12 with a `+` entry under the
      unreleased `ScrollZ` section, matching the convention of prior
      feature entries; `ScrollZ.addon` is a user-script directory per
      `doc/ScrollZ.doc` §3.1, not a changelog — left untouched.)

---

## Background (from the original plan)

### Spec requirements (normative summary)

- Subprotocols: `binary.ircv3.net` and `text.ircv3.net`; client MUST request
  one or both in order of preference. Decision: **binary first** (ScrollZ
  handles non-UTF-8 via iconv; binary frames avoid the UTF-8 restriction).
- Each WS message = one IRC line, **no** trailing `\r`/`\n`.
- Client→server frames MUST be masked (RFC 6455 §5.1).
- Message size limits MUST be enforced (anti-DoS) → `WS_MAX_MESSAGE` = 4096.
- URIs `ws://host[:port]` / `wss://host[:port]`, default ports 80/443.
- Line length reduced by 2 bytes server-side (510 default, no tags) because
  the server re-adds CRLF; do not change ScrollZ's line buffers in v1.

### Architecture

Option A chosen: native minimal RFC 6455 implementation. Fits ScrollZ's
fd/select/`dgets()` model; `ws://` adds no dependencies; `wss://` reuses the
existing (currently disabled) gnutls/openssl paths. Rejected: libwebsockets
(callback event loop clashes with select/`dgets()`, runtime dependency) and
external WS↔TCP proxy (not native support).

### Risks & notes

- **Masking** client→server is a security requirement; never omit.
- **SHA-1** (`source/sha-1.c`, added) verifies `Sec-WebSocket-Accept`; needed
  even in builds without SSL.
- **Fragmentation/control frames** reassembly is the subtlest part of the
  decoder (handled in `ws_pump()`).
- Out of scope for v1: `connect_to_server_process()` (helper process),
  `ircio`/`ircflush`/`wserv`.
- Style: ANSI C, no VLAs, compile with current Makefile flags
  (gnu17 + `-Wno-error`); edit both `Makefile.in` files if objects change.

### Test harness

- `tools/ws-test-server.py` — Python 3 stdlib WS test server (handshake with
  accept verification, `binary.ircv3.net`, test IRC lines, ping/pong, close).
  With `--hardening` (Phase 5), runs the basic scenario on connection #1 and
  then four adversarial scenarios on fresh connections (non-minimal 64-bit
  length frame, 4 GiB-declared 64-bit frame, oversized fragmented message,
  CLOSE mid-message); exits non-zero if the client fails to react to any.
- `tools/ws-test.c` — standalone C harness (build via `source/Makefile`
  target or manually) exercising framing edge cases.
- `tools/ws-reconnect-server.py` — multi-connection Python 3 stdlib WS test
  server for Phase 2d: simulates a server drop (CLOSE frame while staying
  reachable) and requires a second connection to re-handshake; exits 0 only
  on the full PASS sequence.
- `tools/wss-test-server.py` (Phase 4) — TLS variant: generates a
  self-signed 127.0.0.1 cert on the fly with the `openssl` CLI (cached in
  /tmp), wraps the listener in TLS, and reuses the plain server's framing
  code via `importlib` so the two cannot drift. Default port 9443.
- `tools/wss-test.c` (Phase 4) — OpenSSL-only harness mirroring `ws-test.c`
  plus `ws_set_ssl()`; build manually:
  `gcc -std=gnu17 -Wall -Iinclude -DHAVE_CONFIG_H -o /tmp/wss-test
  tools/wss-test.c source/websocket.c source/sha-1.c -lssl -lcrypto`.
- `tools/fake-irc-server.py` (Phase 5) — minimal plain IRC server (no
  WebSocket) for classic-path regression: waits for `NICK`/`USER` (accepts
  LF- or CRLF-terminated lines — ScrollZ sends bare `\n`), sends a welcome
  burst (001/002/376), echoes JOINs, expects a final `QUIT`, and exits 0
  only if all four commands were seen raw/unframed. `--tls` wraps the
  listener in TLS with a self-signed 127.0.0.1 cert (openssl CLI, cached in
  /tmp) to exercise the classic `!host` SSL path. Default ports 9003 plain /
  9445 TLS.

### Estimation (original, pre-integration)

Phase 1: 1-2 days (done). Phase 2: 1-2 days. Phases 3-6: ~1 day.
Remaining: effectively Phases 2b-6, with `ws://` fully working before
touching `wss://`.