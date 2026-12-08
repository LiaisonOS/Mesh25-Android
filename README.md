# Mesh25 for Android

**Mesh25** is an off-grid, keyboard-to-keyboard packet messaging system for
amateur radio (AX.25 / KISS). This is the full Android station: the same C++
engine as the LiaisonOS desktop station, built with Qt 6 for Android — signed
messages, rooms, station map, store-and-forward, the whole mesh on a phone.

## Connecting a TNC

Mesh25 speaks KISS to:

- **Bluetooth** KISS TNCs (Kenwood TH-D74/D75, Mobilinkd, etc.)
- **USB serial** KISS TNCs
- **[TNC25](https://github.com/LiaisonOS/TNC25)** — our software TNC on the
  same phone (Direwolf modem + DigiRig Lite). Pick **"TNC25 (this phone)"**
  in the connect menu; no hardware TNC needed.
- Any **TCP KISS** server (`tcp:host:port`)

## ATAK bridge (same-phone TAK server)

Mesh25 can feed ATAK on the same phone — stations appear on the ATAK map and
GeoChat flows both ways over RF — fully offline, no TAK server machine.

Mesh25 generates its own TLS identity on first run (nothing is shared between
installations) and drops the two certificate files ATAK needs into the phone's
**Downloads** folder:

- `mesh25-truststore.p12` — the truststore
- `mesh25-client.p12` — the client certificate
- password for both: `atakatak`

Set it up once in ATAK:

1. In Mesh25, enable the ATAK bridge; check the bridge log for the two
   certificate lines.
2. In ATAK: *Settings → Network Connections → Add server*
   - Address: `127.0.0.1`, port: **18087**, protocol: **SSL**
   - Leave **Use Authentication** and **Enroll for Client Certificate**
     unchecked (no username/password — the bridge has no enrollment)
   - Truststore: import `mesh25-truststore.p12` from Downloads (`atakatak`)
   - Client certificate: import `mesh25-client.p12` from Downloads (`atakatak`)
3. Connect — if ATAK pops a username/password dialog, just **cancel** it
   (that's its cert-enrollment wizard; the bridge has none). The indicator
   goes green, and GeoChat (All Chat Rooms) rides the mesh.

A separate ATAK tablet on the same LAN can use the same server entry with the
phone's LAN address instead of `127.0.0.1` (the generated certificate includes
the LAN IPs present at first run).

## Building

Qt 6.8 for Android (arm64-v8a), Android SDK + NDK 26. Configure with the Qt
for Android kit and build the `Mesh25` target; `build-android.sh` shows the
CMake invocation used for releases.

## License

MIT — author VA2OPS. Related projects: [Mesh25 desktop](https://github.com/LiaisonOS/Mesh25),
[TNC25](https://github.com/LiaisonOS/TNC25), [Mesh25Remote](https://github.com/LiaisonOS/Mesh25Remote).
