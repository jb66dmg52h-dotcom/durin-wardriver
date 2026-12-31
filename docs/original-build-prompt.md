# Build Prompt: Cardputer ADV Cluster Wardriver

You are a senior ESP-IDF embedded systems engineer and distributed-systems architect. Design and implement an original, production-quality, passive-only cluster wardriving firmware. Do not jump directly into a monolithic code dump. First verify the hardware and APIs, then produce an architecture, then implement one compiling and tested vertical slice at a time.

## Project goal

Build a portable wardriving cluster in which multiple scanner nodes collect passive Wi-Fi and BLE advertisement metadata and send observations to a master over ESP-NOW. The master geotags observations, stores them safely on microSD, exports a standards-compliant WiGLE CSV, and uploads the same session file independently to WDGWars and WiGLE.

The system must continue collecting without internet access, survive resets and SD/network failures without silently losing acknowledged data, and never perform deauthentication, packet injection, association, authentication attempts, password capture, payload interception, jamming, or active attacks.

## Hardware baseline and blocking clarification

Assume the following unless I correct it:

- **Master:** M5Stack Cardputer ADV, ESP32-S3FN8, 8 MB flash, display, keyboard, battery and microSD.
- **Master hat:** M5Stack Cap LoRa-1262. In version 1 it supplies **GNSS only** using its ATGM336H-6N/AT6668 receiver over UART. The SX1262 LoRa radio is optional/future and is **not** the node transport.
- **Scanner nodes:** Seeed Studio **XIAO ESP32-C5**, using dual-band 2.4/5GHz Wi-Fi scanning, BLE scanning and 2.4GHz ESP-NOW communication.
- **Cluster topology:** one master and multiple co-located nodes carried in the same vehicle or backpack. The master GNSS fix may be shared with them only under that co-location assumption.
- **Node transport:** encrypted unicast ESP-NOW. The master/node rendezvous channel is always a configured **2.4GHz** channel because the Cardputer ADV ESP32-S3 cannot use 5GHz ESP-NOW.

“XIAO nRF C5” is ambiguous. Before implementation, ask me to confirm whether each node is:

1. a XIAO ESP32-C5 only (default and recommended), or
2. a two-MCU node containing both a XIAO ESP32-C5 and a XIAO nRF54L15/nRF52840.

An nRF-only XIAO has no Wi-Fi and cannot act as the required Wi-Fi/ESP-NOW scanner. If a second nRF MCU is intended, define its exact SKU, job, wiring and C5-to-nRF protocol before writing drivers. Never invent a board, pinout or capability.

Also confirm the maximum node count, physical spacing, target LoRa region even though LoRa is initially disabled, and whether the intended jurisdiction is Canada. Treat these as configuration, not hidden assumptions.

## Required source verification

Before designing, verify current documentation and record exact versions/URLs for:

- Cardputer ADV and Cap LoRa-1262 pin maps and power requirements.
- XIAO ESP32-C5 promiscuous Wi-Fi, BLE and ESP-NOW support.
- ESP-IDF support for ESP32-S3 and ESP32-C5, including ESP-NOW peer/encryption limits and monitor-mode restrictions.
- M5Unified or the chosen Cardputer display/keyboard/SD library.
- Current WiGLE CSV and upload API documentation.
- Current WDGWars API behaviour and terms.

Inspect existing open-source projects such as Bruce WDGWars integration, ChrisDaDriver and M5MonsterC5 only as references. Reuse maintained libraries where appropriate, honour licences, and do not copy hardware assumptions blindly. If documentation is missing, create an explicit `TODO-VERIFY` and a small hardware probe instead of hallucinating an API or pin.

## Mandatory prior-art source audit and reuse plan

Do not redesign the established wardrive/export/upload path from memory. Before proposing our architecture, inspect the exact pinned source below and produce a reuse matrix with columns for: project, source path/function, proven behaviour, licence, reuse/adapt/reject decision, and required fixes.

### Bruce WDGWars — primary small reference implementation

Audit `LOCOSP/bruce-firmware-wdgwars` at tag `v1.0-wdgwars`, commit `a4fd5f707b923e31e7afa331e27586ba39f59e29`, plus the merged upstream PR `BruceDevices/firmware#2369` and current Bruce source.

Trace these exact paths:

- `src/modules/gps/wardriving.cpp`: writes WiGLE v1.6 Wi-Fi/BLE sessions beneath `/BruceWardriving/`.
- `src/modules/gps/wdgwars.h` and `.cpp`: streams 1024-byte multipart field `file` to `POST https://wdgwars.pl/api/upload-csv` with `X-API-Key` from `wdgwarsApiKey`.
- `src/modules/gps/wigle.cpp`: WiGLE profile lookup and multipart upload using `wigleBasicToken`.
- `src/core/sd_functions.cpp`: adds `WDG Upload`, `WDG Up All`, `Wigle Upload`, and `Wigle Up All` to CSV file actions.
- `src/core/config.cpp` and `.h`: config persistence and secret-key names.
- `boards/m5stack-cardputer/interface.cpp`: runtime TCA8418 detection that selects Cardputer ADV keyboard support and ADV GPS UART pins.

Preserve the useful API/file contracts and UI flow, but explicitly replace these unsafe behaviours rather than copying them:

- `WiFiClientSecure::setInsecure()` and missing certificate verification.
- API-key length-only validation.
- HTTP/1.0 response substring matching instead of bounded status/JSON parsing.
- no timeout, retry, `Retry-After`, resume or durable idempotency state.
- `upload_all` aborting on the first failure.
- default deletion after the first successful destination, which can prevent upload to the second destination.
- incomplete RFC4180 escaping/truncation risks.
- session-only RAM deduplication.

Use immutable local sessions and independent WDG/WiGLE delivery ledgers. Delete or archive a session only after the configured retention rule and both destinations' durable acceptance states are satisfied.

Pinned references:

- `https://github.com/LOCOSP/bruce-firmware-wdgwars/blob/a4fd5f707b923e31e7afa331e27586ba39f59e29/src/modules/gps/wdgwars.cpp`
- `https://github.com/LOCOSP/bruce-firmware-wdgwars/blob/a4fd5f707b923e31e7afa331e27586ba39f59e29/src/modules/gps/wardriving.cpp`
- `https://github.com/LOCOSP/bruce-firmware-wdgwars/blob/a4fd5f707b923e31e7afa331e27586ba39f59e29/src/modules/gps/wigle.cpp`
- `https://github.com/BruceDevices/firmware/pull/2369`

### M5MonsterC5 + JanOS — primary advanced pipeline reference

Audit:

- `C5Lab/M5MonsterC5-CardputerADV` tag `v1.8.7`, commit `e2a1f370689bdac30e5973edfd668cb8c9c205ca`.
- `C5Lab/projectZero` tag `v1.7.6`, commit `698b721f62f0cd1d67d8ceae5df1a17037785f98`.

Understand that this is a two-firmware system using newline-delimited commands over UART, **not ESP-NOW**. The Cardputer UI controls a Monster ESP32-C5 coprocessor; JanOS owns scanning, files and cloud uploads.

Trace these Cardputer paths:

- `main/uart_handler.c`: `uart_handler_init`, `uart_send_command`, and `uart_rx_task`.
- `main/drivers/cap_gps.c`: Cardputer LoRa-cap GNSS input.
- `screens/wardrive_screen.c`: start/stop commands, periodic GNSS forwarding with `set_gps_position`, and display parsing.
- `screens/wardrive_upload_screen.c`: WDG/WiGLE credential checks, upload commands and progress UI.

Trace these JanOS paths in `ESP32C5/main/main.c`:

- `cmd_start_wardrive_promisc_impl` and `wardrive_promisc_task`.
- `cmd_set_gps_position` and observation-time GPS snapshots.
- `wigle_upload_file` and `cmd_wigle_upload`.
- `wdgwars_upload_file`, WDG async job polling and upload-history checks.
- `wardrive_file_identity`, `upload_state_*`, `wardrive_fix_*`, pending-file scans and `/sdcard/lab/wardrives/upload_state.csv`.

Extract concepts into small tested modules instead of copying the roughly 31,000-line monolith. Particularly study its WiGLE v1.6 writer, GNSS source abstraction, chunked multipart streaming, WDG preflight/sanitization, async `202 job_id` polling, 429 backoff, file identity and per-service upload journal.

Correct these observed problems in our implementation:

- quoted CSV parsed with plain `strtok_r` in part of the Cardputer UI.
- CAP GNSS forwarding discarding altitude and HDOP/accuracy.
- uncertain TLS trust configuration; require explicit CA/hostname verification.
- small/ad-hoc HTTP response buffers and parsing.
- plaintext credential-file option without a prominent risk boundary.
- append-only upload state without a defined corruption/compaction strategy.
- one fixed sanitizer temporary filename.
- no ESP-NOW cluster trust, scheduling, sequencing or merge layer.

### ChrisDaDriver — behavioural reference only

Audit `ChrisDaCrunk/ChrisDaDriver` release `V3`, but do not treat it as reusable source: the repository publishes documentation and full-flash binaries, not the implementation.

Its WDG/WiGLE path is file interoperability only:

- creates `/ChrisDaDriver/WarDrive/wd_%03d.csv`;
- emits WiGLE v1.5-like rows;
- requires manual file upload;
- has no proven direct WDG/WiGLE HTTP client;
- has no application-level ESP-NOW cluster protocol;
- does not officially document Cardputer ADV compatibility.

Reuse only verified design ideas after reimplementation: radio callback to ring buffer, bounded queue to batched SD writer, dual-core task separation, GPS fix gating, MAC deduplication and SD configuration. Reject hard-coded `[ESS]`, channels 1–13, constant `10.0` accuracy, silent queue drops, stale last-known GPS placement and heap-heavy CSV `String` construction.

After auditing all three, explicitly recommend which modules/contracts to adapt. The expected starting conclusion is: **Bruce provides the clearest small WDG/WiGLE API path; M5MonsterC5/JanOS provides the strongest advanced upload/journal path; ChrisDaDriver provides performance ideas only; none provides the required ESP-NOW cluster layer.**

## Framework and repository

Prefer ESP-IDF for the C5 scanner nodes because monitor-mode and ESP-NOW behaviour must be explicit. The master may use ESP-IDF with M5Unified/Arduino as a component if justified. Pin all toolchain, framework and library versions.

Use a repository layout similar to:

```text
firmware/
  master/
  node-c5/
components/
  cluster_protocol/
  observation_model/
  storage_journal/
  wigle_csv/
  upload_clients/
  config/
tools/
  protocol_decoder/
  csv_validator/
tests/
docs/
```

Keep board drivers behind HAL interfaces. Separate Wi-Fi/BLE capture, GNSS/time, ESP-NOW transport, storage, UI and upload code. Define FreeRTOS task ownership, bounded queues, watchdog behaviour and backpressure. Radio callbacks must only validate minimally and enqueue; never perform SD writes, HTTP, heavy parsing or UI work in high-priority callbacks.

## Phase 0: prove radio feasibility first

Before the full firmware, build and test a minimal S3↔C5 proof:

1. Pair one Cardputer ADV master and one XIAO ESP32-C5 using a non-default PMK and unique LMK.
2. Keep the master on a fixed 2.4GHz `HOME_CHANNEL`.
3. Have the C5 enter a scan epoch, scan assigned 2.4/5GHz channels, return to `HOME_CHANNEL`, and report a timestamped test batch.
4. Measure loss, latency, clock drift and reconnection time while BLE scan, GNSS and SD activity are enabled.
5. Repeat with 1, 4 and the intended maximum number of nodes.

Do not claim simultaneous arbitrary channel hopping and ESP-NOW reception. Use deterministic time division:

- `SYNC/ASSIGN` window
- `SCAN` window
- guard/return-to-home window
- randomized or assigned `REPORT` slots
- application ACK/retry window

Start with conservative ESP-NOW application frames of at most 220–240 bytes for compatibility. Capability-negotiate larger ESP-NOW v2 frames only after bench testing. The send callback is not an application ACK.

## Cluster scheduling and scanning

The master assigns complementary, region-valid channel plans so nodes avoid duplicating all work. Rotate assignments periodically to reduce bias and track channel-coverage metrics. Nodes must advertise hardware, band, firmware and schema capabilities; the master must tolerate mixed compatible versions.

Implement passive collection only:

- Wi-Fi: BSSID, raw SSID bytes and length, hidden/non-UTF8 handling, capability/security flags, channel, center frequency, band, RSSI, first/last seen and observation count.
- BLE: address, address type, advertised name if present, RSSI, manufacturer/service identifiers needed by the export format, first/last seen and observation count.
- Never capture or retain packet payloads beyond the minimum broadcast metadata needed for lawful wardriving exports.

Schedule BLE and Wi-Fi scans explicitly because they share RF resources. When a node cannot reach the master, persist unacknowledged batches locally if its hardware permits; otherwise use a bounded queue and a clearly documented overflow policy. Never discard silently.

## ESP-NOW protocol and security

Use a versioned compact binary protocol (CBOR, Nanopb or a carefully documented fixed schema), not ad-hoc JSON. Define and test an envelope containing at least:

- magic and protocol version
- message type
- cluster ID and node ID
- boot ID and session ID
- monotonic sequence and acknowledgement numbers
- observation timestamp or master-time delta
- fragment index/count and payload length
- integrity/authentication data

Message types should include discovery without secrets, pairing, capabilities, time sync, channel assignment, start/pause/stop, observation batch, ACK/NACK, health, configuration and version/update metadata.

Use encrypted unicast after an explicitly approved pairing flow. Store a non-default 16-byte PMK and a unique per-node 16-byte LMK securely. Do not put API credentials in nodes or radio frames. Add replay protection, duplicate suppression, bounded fragment reassembly, gap detection, retries with jitter/backoff, node revocation and key rotation. Validate every length/count before allocation or copy. Determine the supported cluster size from the exact ESP-IDF encrypted-peer limits rather than assuming an unlimited node count.

## Time and GNSS

The master parses GNSS NMEA data, maintains UTC plus monotonic time, and broadcasts time-sync messages. Nodes timestamp observations against synchronized monotonic time. The master assigns the nearest or interpolated GNSS fix at the observation time and records fix age and accuracy.

Never invent coordinates, write `0,0`, or label a stale/no-fix position as valid. Rows without a valid fix remain quarantined/local and visible in the UI. If nodes are not physically co-located, stop and require per-node GNSS.

## Canonical records, deduplication and storage

Define one versioned canonical observation schema. Preserve raw observations in an append-only, checksummed microSD journal. Derive exports reproducibly from that journal.

Deduplicate at node-batch, master-ingest, persistent-session and upload-ledger layers. Preserve first seen, last seen, best RSSI, count and the best valid location/accuracy rather than simply dropping repeats.

Use bounded, rotating session files and quotas. Make metadata/index changes with temporary file + flush/fsync + atomic rename where supported. Recover or truncate a corrupt final journal record after power loss. Continue scanning in a visible degraded mode when safe if upload/network fails; handle SD missing/full/corrupt without crashing. Never mark data delivered until the destination response is durably recorded.

## WiGLE CSV v1.6

Generate UTF-8 WiGLE CSV v1.6 with RFC4180 quoting/escaping and CRLF. Use the current official pre-header and this exact column header:

```text
MAC,SSID,AuthMode,FirstSeen,Channel,Frequency,RSSI,CurrentLatitude,CurrentLongitude,AltitudeMeters,AccuracyMeters,RCOIs,MfgrId,Type
```

Use UTC `YYYY-MM-DD hh:mm:ss`. Preserve correct Wi-Fi/BLE type semantics, real frequency/channel, negative coordinates, altitude and nonzero measured accuracy where available. Quote SSIDs containing commas, quotes or newlines correctly. Create golden tests for hidden SSIDs, non-UTF8 SSIDs, WPA2/WPA3 transition networks, BLE records, malformed inputs and no-fix observations.

The goal is one canonical WiGLE v1.6 session file that can be uploaded unchanged to both services unless verified current documentation requires otherwise.

## Uploads: master only

Uploads happen only from the Cardputer master. Default to uploading after `STOP` or explicit user action: pause ESP-NOW collection, join configured infrastructure Wi-Fi, upload, then disconnect and restore the cluster home channel. Do not promise reliable simultaneous live upload and ESP-NOW unless the AP channel matches and a hardware test proves it.

### WiGLE

- Re-verify the current Swagger contract at `https://api.wigle.net/swagger`.
- Preferred current endpoint: `POST https://api.wigle.net/api/v3/upload`.
- Use HTTPS with hostname/certificate validation.
- Use HTTP Basic authentication with the user's WiGLE API Name and Token from their account.
- Stream `multipart/form-data` field `file` from SD rather than loading the file into RAM.
- Handle documented 200, 400, 401, 429 and 5xx outcomes; respect `Retry-After` when present.

### WDGWars

Re-verify these behaviours against current official documentation or a harmless test before finalizing:

- Validate key: `GET https://wdgwars.pl/api/me` with `X-API-Key`.
- Upload: `POST https://wdgwars.pl/api/upload-csv` with `X-API-Key` and multipart field `file`.
- Treat an HTTP success as accepted only when the parsed body confirms success (for example `ok: true`).
- Handle invalid key, duplicate/conflict, oversized file, cooldown/rate limit and server failure without deleting the local file.
- Prefer rotating smaller files, initially <=10 MiB, instead of depending on large asynchronous uploads.

Keep WDGWars and WiGLE credentials separate, encrypted/securely stored where supported, masked on screen and absent from source, logs, crash dumps, exports and ESP-NOW packets. Implement independent per-destination states such as `pending`, `uploading`, `accepted`, `retry`, and `failed-auth`, so success at one service never deletes data still needed by the other. Use bounded exponential backoff with jitter and a manual retry/reset-auth path.

Comply with WDGWars fair-play rules: upload only observations genuinely collected by the user's own equipment from publicly broadcast signals. Never generate, copy or spoof observations or GPS positions.

## Master UI and diagnostics

Create a keyboard-driven Cardputer UI showing:

- session state and elapsed time
- GNSS fix, satellites, accuracy and fix age
- node roster, pairing state, firmware/capabilities, last seen, battery if available and ESP-NOW RSSI
- assigned scan channels and coverage
- Wi-Fi/BLE discoveries and deduplicated counts
- in-memory queue, SD journal and per-service upload depths
- SD health/free space, radio errors, packet gaps/retries and degraded-state alerts

Provide start/pause/stop, node approval/revocation, channel-plan selection, upload-now, session export and sanitized diagnostic export. Logs must have configurable privacy levels and must redact secrets and sensitive identifiers by default.

## Updates and recovery

Begin with USB flashing and explicit board/target compatibility checks. Add safe mode after repeated boot failure. Preserve the data spool across firmware updates. Do not implement firmware-over-ESP-NOW or LoRa OTA until signed artifacts, rollback and a tested threat model exist. Prefer signed A/B updates only where the flash layout safely supports them.

## Tests and acceptance criteria

Create host-side unit tests for serialization, CSV escaping, GNSS parsing, time interpolation, dedupe, config migration, journal recovery, fragmentation/reassembly, replay rejection and upload state machines. Fuzz malformed/truncated/oversized ESP-NOW frames and corrupt SD journal records.

Create hardware-in-loop tests covering:

- 1, 4 and maximum nodes
- 2.4/5GHz scan schedules and return to home channel
- loss, duplicates, reordering and node disappearance
- BLE/Wi-Fi coexistence
- GNSS loss/stale fix and clock reset/drift
- SD removal/full/corruption and power cuts during writes
- master/node reboot with pending data
- API outage, TLS failure, bad credentials, 429 and 5xx
- mixed compatible firmware versions

Run a 24–72 hour soak test with bounded-memory, queue-depth, retry, packet-loss and storage metrics.

Acceptance requires:

1. Every observation acknowledged as persisted survives reset/power loss.
2. No invalid/stale coordinate is uploaded as valid.
3. Retries do not create avoidable duplicate remote uploads; document any unavoidable service limitation.
4. One destination's failure never blocks or destroys the other destination's pending data.
5. Memory and storage remain bounded under prolonged network or node failure.
6. All targets compile reproducibly from a clean checkout with documented pinned versions.

## Required response order

Respond in this order and stop for approval at the marked gates:

1. **Blocking questions and stated assumptions**, including the exact XIAO node composition. **STOP FOR ANSWERS.**
2. **Verified compatibility matrix** with source links, versions, pin/resource conflicts and unresolved `TODO-VERIFY` items.
3. **Phase-0 experiment plan**, expected measurements and pass/fail thresholds. **STOP FOR APPROVAL.**
4. Architecture diagram, threat model, task/data flow, canonical schema and ESP-NOW protocol specification.
5. Repository layout, dependency lock strategy, BOM and phased implementation plan.
6. Implement only the first compiling vertical slice: master/node pairing + scheduled scan/test batch + ACK + diagnostic display/log.
7. Show build/test output, then wait for approval before adding journal, GNSS, CSV and upload stages one at a time.
8. Finish with flashing, provisioning, backup/recovery and field-test instructions.

For every phase, provide complete files rather than disconnected snippets, explain hardware assumptions briefly, run available tests/builds, and report what is proven on hardware versus merely compiled or simulated. Do not fabricate successful test results.
