# Architecture, threat model and protocol

The user authorized software progress without hardware on 2026-11-07. Hardware acceptance remains pending. First slice implements test telemetry, not production wardriving/storage/upload.

## Data flow and ownership

```mermaid
flowchart LR
  subgraph C5[Each C5 node, single core]
    W[Passive Wi-Fi beacon callback] --> C[Bounded diagnostic counters]
    C --> S[Schedule + session worker]
    S --> R[Encrypted ESP-NOW on home channel]
  end
  R --> Q[Master receive callback: bounded queue]
  Q --> M[Authentication + replay + receipt worker]
  M --> D[Diagnostic display and USB log]
  M -. later .-> J[Checksummed durable SD journal]
  G[Master GNSS] -. timestamped fixes later .-> J
  J -. reproducible export later .-> F[Immutable WiGLE CSV]
  F -. stopped session only .-> U[Independent WDGWars and WiGLE ledgers]
```

Current FreeRTOS ownership: IDF Wi-Fi task owns receive/promiscuous callbacks. Receive copies <=240 bytes plus MAC/time into 16 fixed queue entries with zero wait. Full queue increments a protected drop counter. Promiscuous callback only checks beacon subtype/minimum length and increments a protected saturating counter; it retains no payload or identifiers. app_main worker processes <=8 queued frames per loop, handles authenticated session/schedule/provisioned peers and bounded replies, then yields 2 ms. No HTTP, filesystem, rendering or allocation in callbacks. Master alone owns display SPI; DMA completion is awaited with a 1 s bound. Task watchdog remains enabled. IDF errors fail visibly rather than continuing with an unknown channel.

One node batch remains outstanding, retransmitted once in its next assigned reporting slot until ACK. It contains cumulative diagnostic counters; incoming observations are not queued or exported in this slice. A session change discards that pending diagnostic batch with a visible counter. Application TX has at most a report or HELLO per scheduled opportunity; master emits replies in worker context. ESP-NOW send completion is deliberately not treated as application ACK. IDF may still reject a send immediately; that is counted. No retry or RF success guarantee is made by compilation.

The fixed worker/callback allocations bound application memory. Later production capture will replace counters with a fixed observation ring and storage backpressure, retaining this ownership boundary. ACK receipt now is volatile; a separate durable-ACK message is mandatory before real collection.

## Schedule

Master stays on channel 6. Node derives a one-way epoch estimate from authenticated master monotonic time and local receive time, not UTC. Epoch = 2 s. HELLO opportunities are 15 ms × node slot during the first 100 ms; the master answers with SYNC. Passive scan runs 100–1300 ms in six 200 ms steps. Nodes 1–3 independently sweep channels 1–11 with four-channel phase offsets; node 4 sweeps 5 GHz channels 36–64, 100–116, 132–165 using the Canadian regulatory list compiled into the scheduler. Guard/home is 1300–1400; every node returns to 2.4 GHz channel 6 before its 150 ms report slot in the 1400–2000 ms window. Missing sync for >4 s stops capture and reacquires at home. Unsynced HELLO retries use 2 s plus random 0–100 ms delay.

This is an initial algorithm, not a verified timing guarantee. Real band-switch latency, coexistence, one-way timing error, API channel restrictions and each slot's effective budget need the approved hardware experiment. Hardware-dependent features (BLE coexistence, GNSS/SD interference and radio capacity) are deliberately not simulated as proof.

## Trust and threats

- Threats: forged radio frames, stale/reordered/replayed frames, malformed lengths, queue floods, stolen nodes, secret disclosure, misleading durability/location, channel/time desynchronization and SD/network faults.
- Local trusted USB provisioning establishes cluster PMK and distinct peer LMKs out of band. No automatic over-air pairing or key discovery. Master accepts only configured MAC/node identity pairs. Removing a peer via complete reprovisioning revokes it; rotation reprovisions PMK/LMKs. Keyboard approval UX and production protected key storage are future work.
- Each ESP-NOW peer uses encrypted unicast and a nonzero PMK. Frames additionally use truncated HMAC-SHA256 with that peer's unique LMK, to authenticate envelope/payload independently of callback metadata. Invalid tags are compared in constant iteration count. No custom cipher or homegrown cryptographic primitive.
- Random 64-bit boot IDs and fresh random 64-bit master-per-node session IDs separate restarts. Every HELLO carries a fresh challenge. SYNC must echo the current node boot/challenge; challenge is consumed once. Within a master boot, SYNC sequence must increase. Master issues a fresh session on node boot change, so replaying an old HELLO cannot reopen its old batch session. A previously recorded authenticated HELLO can disrupt liveness if admitted by lower layers; it cannot cause old batches to be accepted. This residual denial of service is documented, not treated as proof of resistance.
- Batches use strict increasing sequence numbers per node/session; only the latest duplicate is re-ACKed. Sequence zero invalid; sender restarts before wrap. No arbitrary fragment memory allocation. This slice has no fragmentation, config/update over radio, discovery or OTA.
- NVS lab key storage is **plaintext by default**. This is prominently announced at setup. Physical flash access compromises cluster keys; no production security claim. Production NVS/flash encryption, secure boot, secure provisioning and crash-dump policy require another stage before real private data/credentials.
- No WiGLE/WDGWars credentials anywhere in this slice. USB boot log exposes own MAC solely for provisioning; runtime counters omit captured identifiers. No synthetic telemetry can be exported/uploaded. No LoRa transmissions, active AP/BLE scans, association, authentication or data-payload capture.

## Wire protocol 1 (implemented subset)

All multibyte integers little endian; no native struct serialization. Total application frame 64–240 bytes: 48-byte envelope, 0–176 bytes payload, 16-byte authentication tag. There are no fragments in version 1; future fragmented messages must negotiate a new schema/version with explicit bounds.

| Offset | Size | Field |
|---|---:|---|
| 0 | 2 | ASCII CW magic |
| 2 | 1 | Version=1 |
| 3 | 1 | Type HELLO=1, SYNC=2, BATCH=3, ACK=4 |
| 4 | 1 | Node identity 1..4 (also used on master replies) |
| 5 | 1 | Reserved=0 |
| 6 | 2 | Payload length <=176 |
| 8 | 4 | Nonzero configured cluster ID |
| 12 | 8 | Sender random nonzero boot ID |
| 20 | 8 | Session ID, zero only for HELLO |
| 28 | 4 | Nonzero sender sequence |
| 32 | 4 | ACK target sequence, only meaningful in ACK |
| 36 | 4 | Epoch ordinal |
| 40 | 8 | Sender monotonic microseconds (SYNC/BATCH) |
| 48 | variable | Payload |
| end-16 | 16 | First 16 bytes HMAC-SHA256(LMK, envelope+payload) |

HELLO: payload 8-byte fresh challenge, session zero. SYNC: payload 8-byte target node boot + 8-byte echoed challenge; envelope boot is master boot, session is master's per-node nonce, epoch/time computed immediately before queueing response. BATCH: four uint32 counters (cumulative beacons, RX queue drops, immediate send errors, pending batches discarded on session change). BATCH timestamp is node monotonic, not synchronized UTC. ACK: payload one byte zero = RECEIVED_VOLATILE, envelope ack=batch sequence. All wrong sizes/types, unauthenticated, foreign cluster/node/MAC and stale session values are rejected. Unknown protocol versions fail closed.

Future negotiated types must cover capabilities, assignment, control, health, bounded observation batches, durable ACK/NACK, fragmentation, time uncertainty and update metadata. Do not pretend these are already implemented by reserving unhandled types.

## Canonical observation schema (planned, not implemented)

Version 1 canonical record: session UUID, node ID, boot ID, batch sequence and record ordinal; radio kind WIFI/BLE; capture monotonic microseconds, synchronized master monotonic estimate and uncertainty; first/last seen, count and best RSSI. WIFI fields: 6-byte BSSID, SSID raw bytes[32]+length, hidden flag, security/capability bits and parsed provenance, primary channel, centre frequency MHz and band. BLE fields: 6-byte address+address type, bounded advertised-name raw bytes+length, manufacturer ID and bounded service-ID set. Never retain application payload.

Location attachment: timestamped valid fix ID, latitude/longitude signed e7, optional altitude mm, optional horizontal accuracy mm with source/model provenance, satellite count and fix quality, fix age and interpolation uncertainty. Optional values have explicit validity, not zero sentinels. HDOP is dimensionless; no conversion to measured metres without an explicit justified model. No valid observation-time position means local quarantine, not last-fix placement. Location may be shared only while co-located.

Journal stores validated raw canonical records; derived dedupe preserves first/last, count, best RSSI and best valid location rather than erasing repeats. Per-session cryptographic export identity ties independent service ledgers to immutable files. Actual schema encoding, record checksums, corrupt-tail repair, persistent ACK, quota/rotation and compaction require their own tests before implementation acceptance.

## Repository / dependencies / phases

Implemented: firmware/master, firmware/node-c5, firmware/common, components/cluster_protocol, tests and tools. No empty component scaffolding for later stages. Future components observation_model, storage_journal, wigle_csv, upload_clients and config will be added as each works.

The screen uses IDF-native esp_lcd/ST7789 with the hardware-tested landscape orientation. The six-page UI uses a native I2C TCA8418 driver for navigation and collection/mode controls. Host mapping/control tests pass; physical keyboard checks remain pending. G0 still enters trusted USB setup. See [keyboard-ui.md](keyboard-ui.md) for controls, limitations and hardware mapping references.

Dependency lock: ESP-IDF v5.5.3 commit 2c211b236707889e8400c4dc5644dd5c4ee071e0 with recursive gitlink submodules; compiler/tool versions are dictated by that tools/tools.json and captured in build report. CMake 3.30.5 and Ninja 1.11.1.1 are environment build tools. No extra managed components. Keep sdkconfig.defaults per target, final effective sdkconfig hashes and build metadata with each binary; never include secrets in build arguments.

BOM: existing master/cap, four XIAO C5 boards and their antennas, microSD for later journal, USB data cables and adequate separate power for every node. No nRF board, UART coprocessor or LoRa transport. No claim the master can safely power all nodes from its expansion rail.

Phases: (0) software slice and hardware radio proof; (1) canonical metadata capture and durable journal/ACK with power-cut recovery; (2) observation-time GNSS/time and quarantine; (3) reproducible RFC4180 WiGLE CSV golden files; (4) independently durable upload ledgers and verified service clients; (5) full keyboard UX/health and recovery; (6) mixed-firmware/HIL tests and 24–72 h soak. No simulated test substitutes for steps requiring the missing boards.
