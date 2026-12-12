# Plan: soporte de WebSocket en ScrollZ (IRCv3 websocket)

Spec objetivo: https://ircv3.net/specs/extensions/websocket (+ RFC 6455 para el handshake/framing).

## 1. Estado actual (verificado en el código)

- **ScrollZ NO tiene soporte WebSocket** (grep de "websocket" no da resultados).
- Arquitectura de red relevante:
  - `include/server.h` — struct `Server`: descriptores `read`/`write`, `buffer`, y campos SSL opcionales (`enable_ssl`, sesión gnutls u openssl) tras `#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)`.
  - `source/server.c:976` — `connect_to_server_direct()`: conexión TCP (con upgrade TLS opcional). También existe `connect_to_server_process()` (modo proceso auxiliar) — **fuera de alcance**.
  - `source/server.c` (~l.430-480) — bucle de lectura/despacho: `dgets()` sobre `server_list[i].read` → `parse_server(lbuf)`. **Punto de integración principal en lectura.**
  - `source/newio.c:199` — `dgets()`: lectura línea-a-línea sobre fd con buffer propio (`io_rec`); `SSL_dgets()` para TLS.
  - Escritura: `send_to_server()` (formatea y escribe al fd del servidor, con variante SSL).
- **SSL deshabilitado en el build actual** (`include/config.h` no define `HAVE_SSL`/`HAVE_OPENSSL`; configure tiene `--with-ssl` para GnuTLS). `wss://` depende de esto.
- Hay `source/sha-256.c` pero **no hay SHA-1**, que el handshake RFC 6455 necesita para verificar `Sec-WebSocket-Accept`.
- Build: flags de `Makefile.in`/`source/Makefile.in` (gnu17 + -Wno-error, ver skill scrollz-modern-build). El código nuevo debe compilar bajo esas flags.

## 2. Requisitos de la spec (resumen normativo)

- Subprotocolos WebSocket: `binary.ircv3.net` y `text.ircv3.net`. El cliente **DEBE** solicitar uno o ambos en orden de preferencia; el servidor **DEBE** soportar ambos.
- Cada mensaje WS = **una única línea IRC**, **sin** `\r` ni `\n` finales.
- Mensajes de texto deben ser UTF-8 válido; los binarios pueden llevar cualquier byte.
- Tamaño máximo de mensaje reducido 2 bytes (510 por defecto en la parte sin tags, porque el servidor reañade CRLF).
- Consideración de seguridad: **DEBEN** imponerse límites de tamaño de mensaje (anti-DoS).
- Conexión vía URI `ws://host[:puerto]` / `wss://host[:puerto]` (HTTP upgrade; puertos 80/443 por defecto).

## 3. Decisión de arquitectura

**Opción A (recomendada): implementación nativa mínima de RFC 6455** en `source/websocket.c` + `include/websocket.h`.
- Motivos: encaja con el modelo fd/select/`dgets()` de ScrollZ; `ws://` no añade dependencias; `wss://` reutiliza la ruta SSL existente (gnutls/openssl); la spec es sencilla para uso IRC (frames de texto/binario, una línea por mensaje).
- Coste: escribir y probar framing, enmascarado, fragmentación y frames de control (~600-900 líneas).

**Opción B: libwebsockets** (apt: `libwebsockets-dev` 4.3.5 disponible en repos oficiales).
- Robusto y mantenido, pero su event loop es de callbacks y choca con el `select()`/`dgets()` de ScrollZ; añade dependencia de runtime. Solo compensa si se quiere evitar escribir framing a mano.

**Opción C: proxy externo WS↔TCP** (p.ej. un relay local pequeño).
- Cero cambios en el cliente, pero no es soporte nativo. Útil solo como parche temporal mientras se desarrolla la opción A.

El resto del plan asume la **opción A**.

## 4. Fases

### Fase 0 — Decisiones y prerrequisitos
1. Preferencia de subprotocolo: **`binary.ircv3.net` primero**, `text.ircv3.net` de fallback. Motivo: ScrollZ maneja codificaciones no-UTF-8 vía iconv; los frames binarios evitan la restricción UTF-8 de la spec. (Decisión reversible.)
2. `wss://` requiere SSL habilitado: `sudo apt install libgnutls28-dev` y `./configure --with-ssl` (ruta de código ya existente, hoy inactiva). El soporte `ws://` plano **no** requiere nada de esto.
3. Sintaxis de conexión propuesta: aceptar esquema en el campo servidor (`/server ws://host` / `wss://host`) o una variable por servidor al estilo de `enable_ssl` (p.ej. `enable_ws` + parsing de URI en `add_to_server_list()`). Decidir en esta fase; lo más limpio es parsear `ws://`/`wss://` en `connect_to_server_direct()`.

### Fase 1 — Núcleo WebSocket (`source/websocket.c`, `include/websocket.h`)
1. **Handshake cliente** (estado HANDSHAKE):
   - Request: `GET / HTTP/1.1`, `Host:`, `Upgrade: websocket`, `Connection: Upgrade`, `Sec-WebSocket-Key: <base64(16 bytes aleatorios)>` (aleatoriedad vía `getrandom()`/`/dev/urandom`), `Sec-WebSocket-Version: 13`, `Sec-WebSocket-Protocol: binary.ircv3.net, text.ircv3.net`.
   - Response: esperar `101`, verificar `Sec-WebSocket-Accept == base64(SHA1(key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"))`.
   - **SHA-1**: añadir `source/sha-1.c` (implementación de dominio público ~150 líneas, mismo estilo que sha-256.c) — necesaria también cuando se compila sin SSL.
   - Guardar el subprotocolo negociado (si el servidor no ecoa `Sec-WebSocket-Protocol`, fallback a texto según spec "implementation-defined": elegir `text.ircv3.net` y documentarlo).
2. **Encoder de frames** (cliente→servidor): `FIN=1`, opcode `0x1` (texto) o `0x2` (binario) según subprotocolo negociado, `MASK=1` **obligatorio** (RFC 6455 §5.1) con máscara de 4 bytes aleatorios por frame, longitudes 7/16/64-bit. Una línea IRC por frame, **sin CRLF final**.
3. **Decoder de frames** (servidor→cliente): los frames del servidor vienen sin máscara; manejar:
   - frames de continuación (opcode `0x0`) con buffer de reensamblado,
   - control: ping `0x9` → responder pong `0xA` con mismo payload; close `0x8` → marcar EOF/cierre,
   - **límite de tamaño** (spec, seguridad): p.ej. 4096 bytes para líneas IRC; abortar conexión si se excede,
   - buffering de lecturas parciales del fd (el patrón `buffer` ya existe en `Server`).
4. Máquina de estados: HANDSHAKE → OPEN → CLOSING; API: `ws_client_handshake()`, `ws_send_line()`, `ws_read_line()` (devuelve una línea IRC completa o 0/EOS), `ws_close()`.

### Fase 2 — Integración con el resto del cliente
1. `include/server.h`: añadir al struct `Server`: `int ws_mode; int ws_state; char ws_subproto[32]; unsigned char ws_mask[4];` y buffers rx/tx (punteros a malloc).
2. `source/server.c` `connect_to_server_direct()`: si `ws_mode`:
   - TCP connect (puerto 80/443 si no se especificó),
   - upgrade TLS si `wss://` (reutilizar código SSL existente),
   - `ws_client_handshake()`; si 101 →fd registrado en el select loop como siempre.
3. Ruta de lectura (bucle server.c ~l.430-480): si `ws_mode`, obtener líneas con `ws_read_line()` en lugar de `dgets()`; respetar el contrato de `dgets()` (línea sin CRLF final, manejo de EOF) para que `parse_server()` no cambie.
4. Ruta de escritura (`send_to_server()` y variantes SSL): si `ws_mode`, envolver la línea formateada en un frame enmascarado (`ws_send_line()`); manejar escrituras parciales.
5. `close_server()`/`HandleClosedConn()`: enviar frame close (opcode 0x8, status 1000) best-effort antes de cerrar el fd.
6. Reconexión automática (ruta `AUTO_RECONNECT` en server.c ~l.440-470 y `get_connected()`): rehacer handshake en cada reconexión.

### Fase 3 — Configuración y UX
1. Parsing de `ws://`/`wss://` (y puerto explícito) en el comando de conexión / `add_to_server_list()`.
2. Persistencia: formato de `read_server_file()`/guardado de servidor compatible hacia atrás (campo nuevo opcional al final).
3. Variable/flag visible al usuario (p.ej. `/set USE_WEBSOCKET` o flag en `/server`), estilo `enable_ssl`.

### Fase 4 — Build
- `ws://` no requiere cambios de configure (sin librerías nuevas).
- `wss://` reutiliza `--with-ssl` (ya existe en configure.in l.1303+); dependencia apt: `libgnutls28-dev` (repo oficial, candidato 3.8.12).
- Añadir `source/sha-1.c` a la lista OBJECTS de `source/Makefile.in` (y regenerar vía `./configure`, o editar ambos `.in` como con los CFLAGS).
- Verificar que todo compila con las flags del Makefile (gnu17 + -Wno-error...).

### Fase 5 — Pruebas
1. **Servidor de pruebas local**: `tools/ws-test-server.py` en Python 3 stdlib (socket, base64, hashlib, struct — sin pip): handshake con verificación de accept, acepta `binary.ircv3.net`, envía líneas IRC de prueba (una por frame), responde a PING/NICK/USER, prueba ping/pong y close.
2. Prueba manual: `/server ws://127.0.0.1:9001` contra ese servidor; verificar registro, eco, ping/pong, cierre limpio.
3. Round-trip de framing: caso pequeño (p.ej. target `wstest` en source/Makefile o prueba en ircbug) para encode/decode de frames con longitudes 7/16/64-bit y fragmentación.
4. Red real (opcional): red pública con soporte WS (p.ej. un servidor Erg/InspIRCd con listener websocket) para validación end-to-end con CAP/SASL normales.
5. Regresión: conexiones TCP/SSL normales siguen funcionando (código WS inerte cuando `ws_mode=0`).

### Fase 6 — Documentación
- Actualizar `doc/ScrollZ.doc` / ayuda: sintaxis `ws://`/`wss://`, limitaciones (v1 solo modo directo, no ircio/ircflush/wserv).

## 5. Riesgos y notas

- **Enmascarado obligatorio** cliente→servidor: error de seguridad si se omite.
- **SHA-1** para verificar el accept: sin él el handshake es inseguro a MITM; añadir sha-1.c propio (evita dependencia de openssl en builds sin SSL).
- **Fragmentación y frames de control**: los servidores pueden fragmentar líneas largas (>125 bytes de payload con length de 7 bits... en realidad la fragmentación la decide el servidor); el reensamblado es la parte más sutil del decoder.
- **wss://** amplía el alcance: depende de habilitar SSL (hoy desactivado). Estrategia: implementar y probar primero `ws://` contra servidor local; `wss://` después, reutilizando la ruta gnutls.
- **Límite 510+2 bytes**: ScrollZ usa buffers mayores; no cambiar límites de línea en v1 (el servidor rechaza líneas largas de todas formas), pero documentarlo.
- El modo `connect_to_server_process()` (proceso auxiliar) y `ircio`/`ircflush`/`wserv` quedan **fuera de alcance** en v1.
- Estilo: código nuevo en ANSI C (el proyecto ya migró de K&R), compilar con las flags actuales; evitar VLAs.

## 6. Estimación

- Fase 1 (núcleo WS + SHA-1): 1-2 días.
- Fase 2 (integración): 1-2 días (la ruta de lectura/escritura con SSL+WS es la parte delicada).
- Fases 3-6: 1 día.
- Total orientativo: **3-5 días** de trabajo, con `ws://` fully funcional y probado antes de tocar `wss://`.
