# PLAN — ATAK bridge as a local TAK server (single-app operation)

## ⭐ PIVOT (2026-12-06 evening) — operator is building an OpenTAKServer
VA2OPS is standing up an **OpenTAKServer at 192.168.18.19**. This supersedes the
"Mesh25 hosts a local TAK server" idea below. The RIGHT architecture is now:

    ATAK  ⇄  OpenTAKServer (192.168.18.19)  ⇄  Mesh25 (TLS CLIENT)  ⇄  RF

- ATAK connects to the real server the normal way (server handles SSL/certs) — no
  same-phone multicast/loopback/self-DM problems at all.
- **Mesh25 connects to the SAME server as another CLIENT** (TLS to :8089), subscribes
  to the CoT/chat feed, TXs chat on RF, and publishes RF chat + station markers back up.
- So Mesh25 is a TAK **client**, not a server. The CotBridge TAK-server code built
  tonight (QTcpServer on 18087, heartbeat, 0x16/0xBF probes) is NOT the path — keep it
  dormant/removable; build a TLS client instead.

What Mesh25 needs to connect:
1. Trust the server → `truststore_root_192.168.18.19.p12` (friendlyName OpenTAKServer-CA,
   a CA cert only, no key; password `atakatak`, RC2/legacy p12). ALREADY on the phone.
2. A **client cert** issued by OpenTAKServer (per-user `.p12`, cert+key) — enroll a
   "Mesh25" user on the server and export/download its data package. STILL NEEDED.

Build: QSslSocket client → 192.168.18.19:8089, set CA (from truststore), client cert+key
(from the user p12), peerVerify as the server requires; then speak the TAK stream
(XML v0; add protobuf/TAK-protocol v1 negotiation if the server requires it). Reuse the
existing CoT parse (parseGeoChat / handleInboundCot asSelf) and builders (sendEvent/
sendChat). Inbound chat → `tx` as VA2OPS-7; RF chat → GeoChat up to the server.

## The goal (one sentence)
The field operator uses **ATAK only**. Mesh25 runs invisibly in the background as
the radio gateway. The operator types in ATAK's normal **All Chat Rooms** → it goes
on the air **as VA2OPS-7** (their own signed identity, no `[TAK]` tag, no messaging
themselves). Stations heard on RF appear in ATAK as contacts/markers. No app-switching.

## Why the current bridge can't deliver that
The current design (per the original spec) is a **UDP/multicast CoT adapter**:
outbound markers+GeoChat to 127.0.0.1:4242, inbound via a per-station TCP "contact
endpoint" + multicast listen. On a SINGLE phone this fails for the thing that matters:
ATAK sends All Chat Rooms chat to the chat **multicast** (224.10.10.1:17012) with
IP_MULTICAST_LOOP off → another app on the same phone never receives it. The only
inbound path that works same-phone is "DM our own station contact," which is nonsense
UX ("talk to yourself to transmit") and always lands on CQ with a `[TAK]` tag.
No receive-side trick beats the multicast-loopback wall. Confirmed over many tests.

## The fix: Mesh25 hosts a local TAK server; ATAK connects to it
TCP to localhost is NOT blocked the way multicast is. ATAK forwards ALL its CoT —
self position AND All Chat Rooms chat AND DMs — to a connected TAK server. So:
- Mesh25 listens as a TAK server on `127.0.0.1:<port>`.
- In ATAK the operator adds ONE TAK Server pointing at that localhost port.
- Operator types in All Chat Rooms (normal ATAK) → ATAK streams it to Mesh25 →
  Mesh25 transmits it on RF as VA2OPS-7's own signed chat.
- RF chat Mesh25 hears → streamed to ATAK as GeoChat (operator sees it in the room).
- Heard stations' positions → streamed to ATAK as markers.

This removes EVERY awkward part: no self-DM, no `[TAK]` prefix, no broken threads,
and All Chat Rooms works. One app for the operator.

## Protocol — start simple (XML v0), verify before building deep
ATAK server streaming supports two framings:
- **v0**: plain CoT XML `<event>…</event>` blocks over the socket (we ALREADY split
  on `</event>` in handleInboundCot — reuse it). Simplest.
- **v1 (TAK Protocol)**: length-delimited protobuf, magic 0xBF, after a negotiation.
  More work; defer.
Plan: implement a **plaintext TCP CoT (v0 XML) server** first. On connect, if ATAK
sends a TAK protocol-version negotiation (`TakControl`/`<event type="t-x-takp-v">`
style), answer "stay on v0 / XML" (or ignore and keep streaming XML — verify ATAK
tolerates this). Only add protobuf if ATAK refuses plain XML.

### FIELD FINDING (2026-12-06, late night) — ATAK FORCES SSL
Spike built: plain-TCP TAK server on 127.0.0.1:18087, heartbeat (t-x-c-t ping every
10s), onscreen diagnostics. Result: ATAK connects then flaps green↔red with
"data reception timeout" / "socket close", NON-STOP. CAUSE: this ATAK build **forces
SSL** on a TAK Server connection — the SSL checkbox re-checks itself when the operator
unchecks it. So our plain-TCP bytes never reach ATAK's TLS layer → ATAK sees no data →
timeout → reconnect forever. Confirmed: plain TCP is a dead end for ATAK's TAK-server
mode. Added a 0x16 (TLS ClientHello) detector that posts "⚠ ATAK is using SSL — turn it
off" to the CQ log (now moot since it can't be turned off, but documents the handshake).
NEXT = TLS, below. (The plain-TCP TAK server code stays as the base to add TLS onto.)

### TLS BUILD (required — the real next step)
1. Our server must be a **TLS server** (QSslServer, Qt 6.8 has it; or QTcpServer +
   QSslSocket::startServerEncryption on incomingConnection). Present a **self-signed
   server certificate** (generate once; store in app data; peerVerifyMode = VerifyNone
   so we don't demand a client cert).
2. **ATAK must TRUST our cert** — this is the crux. ATAK won't talk TLS to an unknown
   cert. Options to investigate at the phone:
   a. Build a TAK **data package** (.zip: our CA/server cert + a MANIFEST) and import it
      into ATAK as the truststore for this server. Most reliable, most setup.
   b. Any ATAK "do not verify server cert / accept all" toggle for a manually-added
      server (varies by version) — simplest if it exists.
3. Keep the heartbeat + the onscreen diagnostics through the TLS bring-up.
4. Verify order: (i) ATAK completes the TLS handshake and STAYS green; (ii) ATAK streams
   its SA + chat to us (watch for "ATAK event:" lines); (iii) typed chat → RF as VA2OPS-7.

### RISKS TO VERIFY AT THE PHONE *before* building the whole thing
1. **Does ATAK civ allow a NON-TLS TCP streaming server connection?** Modern ATAK
   often defaults TAK Servers to TLS (8089) with cert enrollment. If plain TCP (8087)
   is not accepted, we need a self-signed TLS endpoint + make ATAK trust it (bigger).
   → First experiment: stand up a bare TCP listener on 127.0.0.1:8087, add it in ATAK
     as a TCP (non-SSL) server, and see if ATAK connects and what bytes it sends.
2. **Does ATAK forward All Chat Rooms chat to the server?** (Expected yes — that's the
   whole point of a TAK server — but confirm the GeoChat actually arrives on the stream.)
3. **Protocol negotiation**: capture ATAK's first bytes on connect. Does it demand a
   version handshake, or just start streaming XML? Shapes whether v0 XML is enough.
4. **Self identity**: ATAK's self SA position arrives on the stream → gives us ATAK's
   device uid + callsign directly (no more guessing / no multicast needed).

## Message mapping
Inbound (ATAK → RF):
- ATAK self **GeoChat to All Chat Rooms** → `engine.command({type:"tx", to:"CQ",
  text:<message>})` — our OWN identity, signed, NO prefix. The operator *is* VA2OPS-7.
- ATAK self **GeoChat DM to a specific heard station** → `tx` DM to that station on RF
  (route by recipient callsign). Phase 2.
- ATAK self **SA position** → capture uid/callsign (identity + loop guard); optionally
  feed as our GPS/beacon position later. Not transmitted as chat.
- Ignore everything else.

Outbound (RF → ATAK), over the same stream:
- RF room chat heard → GeoChat to All Chat Rooms, senderCallsign = the RF origin.
- Heard station positions/beacons → station markers (as today).
- Our station marker → as today (map presence).

## Loop prevention (critical)
- A message that came FROM ATAK and we TX'd must NOT be streamed back to ATAK — the
  operator already sees it (they typed it). Track inbound-originated text/ids briefly
  and suppress its RF→ATAK echo. (The current `[TAK]` prefix marker goes away, so use
  an internal flag/set, not the visible text.)
- Our own outbound GeoChat uids keep the `GeoChat.MESH25-…` marker; if ATAK ever
  reflects one back, drop on the `MESH25-` guard (already in place).

## Migration from the current bridge
- Keep the outbound CoT builders (markers, GeoChat) — reuse over the TCP stream.
- Retire: the 4242 UDP output, the per-station "contact endpoint", the 224.10.10.1 /
  239.2.3.1 multicast listeners, the MulticastLock. (All were workarounds for the wall
  this design removes.) Keep them only if we still want a 2-device (separate tablet)
  mode — in which case multicast is fine and this TAK-server mode is the same-phone path.
- Settings: replace "ATAK host/port/inbound" with a single "TAK server port" (default
  127.0.0.1:8087) + on/off. The on-screen `· echo` / `↑ sent` diagnostics stay until
  the stream is proven, then get stripped.

## Build order
1. **Spike (verify risks 1–3):** bare TCP listener on 127.0.0.1:8087, log every byte
   ATAK sends on connect. Add server in ATAK (non-SSL). Confirm connect + that All Chat
   Rooms chat arrives. THIS GATES EVERYTHING — do it first, at the phone.
2. If XML v0 works: build the TakServer class (QTcpServer, per-connection XML reader
   reusing the `</event>` splitter), wire inbound chat → `tx as VA2OPS-7`, capture self.
3. Outbound over the stream: markers + RF-chat GeoChat written to the connected socket.
4. Loop suppression + DM-to-specific-station routing.
5. Strip diagnostics; update settings UI to the single TAK-server toggle.
6. (If TLS turns out mandatory) add a self-signed TLS endpoint + ATAK trust flow.

## Threading / background
Lives on the existing dedicated bridge thread (m_cotWorker), same as now — TAK server
socket + engine stay off the GUI thread, run under the foreground service, work while
ATAK is foreground and Mesh25 backgrounded. Inbound `tx` is queued onto the engine
thread (already wired that way).
