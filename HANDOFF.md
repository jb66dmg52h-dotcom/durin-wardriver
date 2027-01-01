# Project handoff for local work

For **ADV 0.54 and C5 0.4.2**, start with the
[USB report guide](docs/adv-054.md),
[offline comparison guide](docs/adv-053.md),
[hardware handoff](docs/releases.md#hardware-handoff), [trip guide](docs/adv-052.md),
[upload history guide](docs/adv-051.md),
[node controls](docs/adv-050.md) and [roadmap](docs/roadmap.md).
ADV 0.52 and 0.53 reports still work. The new USB command needs ADV 0.54.
Keep C5 0.4.2 installed. Use one accessible node for
the first OTA if upgrading older nodes. Check **8 Trip Stats** before
and after a normal restart. Copy a full `!REPORT` block each time.
Use **Restart check** in **CLUSTER-HEALTH.html**. Check
**4 Files → H** offline. Leave held files and their markers together. Keep logs,
job IDs and credentials out of the report.
The original phase-zero notes below describe the native-IDF reference
master. The [ADV application](firmware/adv-wardriver/README.md) has its own
display, storage and radio behavior.

## Native-IDF reference

## Goal and hardware

Passive-only wardriving cluster: four Seeed XIAO ESP32-C5 nodes, user SKU 100010048, and one M5Stack Cardputer ADV ESP32-S3 master. All co-located in Canada. Cap LoRa-1262 868–923 MHz initially GNSS-only; LoRa is disabled in current firmware. Transport is encrypted unicast ESP-NOW at home channel 6, with nodes scheduling 2.4/5 GHz passive beacon capture and returning home to report.

## Project status

Original specification is in docs/original-build-prompt.md. Distinguish
compiled/host-tested behavior from hardware-proven behavior; do not claim
Phase-0 hardware acceptance without a repeatable bench test. This repository
is the public source mirror for collaboration. Keep device-specific captures,
credentials, NVS dumps, and build outputs outside Git.

## Implemented first slice

Source in firmware/master, firmware/node-c5 and firmware/common. Shared tested C module in components/cluster_protocol. Trusted USB provisioning; unique per-node LMKs, shared PMK; ESP-NOW encryption plus application HMAC-SHA256, boot/session/challenge binding and replay/duplicate handling. Bounded RX queue; passive beacon counts only; one pending diagnostic batch/node; volatile ACK/retry; native ST7789 master screen (N/B/E counters), USB diagnostics. G0 master=GPIO0; C5 BOOT=GPIO28. Configured boards expose a two-second button window after normal boot.

## Validation and limitations

Pinned ESP-IDF v5.5.3, commit 2c211b236707889e8400c4dc5644dd5c4ee071e0. Both targets compiled. Host ASan/UBSan tests passed: 100000 malformed frames, frame tampering/truncation, session/replay checks and four-peer receipt-state simulation with 40000 unique batches and 13332 duplicate retries. Read docs/validation.md and its evidence logs.

No physical hardware tests, flashing or service uploads occurred. Keys use lab plaintext NVS. Current capture records are diagnostic counts, not production observations. BLE, GNSS, durable journal/ACK, full metadata/dedupe, CSV, upload ledgers/clients, keyboard UI and production key protection are pending. RF timing, screen rotation/offset, power, coexistence, reboot/recovery and SD durability remain unverified.

## UI

User requested and received a six-screen conceptual preview: Session, Nodes, GNSS, Storage, Uploads, Settings. docs/ui-concept.png is a generated design mockup with illustrative data, not a screenshot of implemented firmware. UI requirements derive from the original prompt; reference workflows informed planning, no UI source/artwork copied.

## MeshCore research

Read docs/wdgwars-meshcore-research.md. WDGWars has separate mesh-node JSON ingestion; do not put MeshCore into WiGLE CSV. Preserve advertised origin position separately from collector GNSS. Verify signatures and hop provenance before future receive-only SX1262 integration. Regional Canadian radio profile and authenticated service contract remain untested. Research did not change firmware or enable LoRa.

## Power discussion

User plans a USB-C 5V breakout feeding each node's 5V/GND in parallel, not series. Recommended supply budget 5V 3A is conservative, not measured. Last pictured breakout advertises up to 3A and has two 512-marked CC pulldowns; seller rating and actual wiring/load performance remain unverified. Verify 5V before connecting. Do not inadvertently backfeed shared rail when connecting USB for flashing. Earlier 3.3V direct-power discussion was superseded by the simpler 5V-pin plan.

## Files

artifacts/ contains target-specific app, bootloader, partition table and flash_args plus SHA256 manifest. These prebuilt diagnostic images require no compiler just to flash. tools/ holds build scripts and dependency snapshots. tests/run.sh requires a host C compiler/OpenSSL and was validated on Linux; adapt host toolchain for macOS before claiming Mac test success.

Cloud build directories and SDK executables are deliberately excluded: they contain Linux toolchains and absolute paths. Downloaded third-party reference implementations are excluded; docs retain pinned source URLs/licence findings. Rebuild locally from the pinned SDK if making changes.
