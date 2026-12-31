# Validation — first software slice, 2026-11-07

No physical master, nodes, GNSS receiver or SD card was attached. No radio transmission, display output, timing, positioning, storage durability or remote API acceptance has been tested on hardware. Compilation is not hardware acceptance.

## Target builds

ESP-IDF v5.5.3, commit 2c211b236707889e8400c4dc5644dd5c4ee071e0; toolchain esp-14.2.0_20251107 (GCC 14.2.0); CMake 3.30.5; Ninja 1.11.1.1; Python 3.12.14. Recursive dependency revisions and actual Python package snapshot are under tools/. Effective sdkconfigs and build logs are under docs/evidence/.

| Target | Command after IDF export | Result | Application size | Factory partition |
|---|---|---|---:|---:|
| Master, ESP32-S3 | ./tools/build.sh master | PASS: Project build complete | 699264 bytes | 1048576 bytes, 33% free |
| Node, ESP32-C5 | ./tools/build.sh node-c5 | PASS: Project build complete | 788976 bytes | 1048576 bytes, 25% free |

Both targets initially built from empty build directories, then rebuilt after the final board-button/entropy-source/region-handling fixes and formatting. No application compiler warnings/errors in final logs. The initial build required installing the pinned SDK and toolchains; Python installation was retried with the base interpreter after the first attempt detected a nested virtual environment. These setup issues did not require changing the pinned SDK.

The SDK builds and linker partition checks succeeded; no flashing performed. Release artifacts include per-target bootloader, partition table, app and generated flash_args. SHA256s are in artifacts/manifest.json. C5 and S3 bootloader offsets differ: **use the target's generated arguments**, never transplant offsets or firmware across targets. Artifacts contain no provisioned keys.

## Host checks

Command: ./tests/run.sh. GCC with -Wall -Wextra -Werror, AddressSanitizer and UndefinedBehaviorSanitizer; OpenSSL supplies test HMAC-SHA256, firmware uses IDF mbedTLS. Test exercises the actual shared protocol/session/schedule C module, not mocked copies of those functions.

```text
PASS four-peer receipt-state simulation: 40000 unique batches, 13332 duplicate retries, injected frame/ACK loss
PASS protocol: max frame, serialization, authentication, tamper/truncation, invalid fields, replay order, schedule, 100000 malformed frames, reboot/session replay, duplicate batch, sync challenge
```

Tests cover maximum 240-byte frame serialization, wrong-key rejection, every-byte tampering, every truncation length, oversize lengths, authenticated invalid type, sequence wrap/rejection, non-overlapping four-node slots, changed boots/sessions, old HELLO replay issuing a new session, fresh challenge binding, consumed challenge rejection and a deterministic malformed-frame corpus. Four-peer receipt simulation injects initial data-frame/ACK loss and retries the same serialized batch; each is counted once. It does not simulate Wi-Fi timing, scheduler delays, RF, radio drivers, NVS power cuts, FreeRTOS priority effects, display DMA or a full device reboot.

## Implemented and pending

Implemented: trusted local USB peer provisioning (lab plaintext NVS), encrypted unicast ESP-NOW, application HMAC authentication, random boot/session/challenge binding, bounded receive queue, restricted passive beacon-count scan schedule, one pending diagnostic batch/node, receipt ACK/retry, rejection/drop counters, master native LCD counters, build tooling and host checks.

Pending hardware proof: actual C5 band-switch/rendezvous behavior, 1/4-node radio loss/latency, synchronization uncertainty/drift, display orientation/offset, button timing, bootloader/USB behavior, power/temperature, coexistence and the Phase-0 experiment thresholds. Wi-Fi errors currently halt visibly; the later resilient radio-recovery/safe-mode policy is not implemented.

Pending product stages: full Wi-Fi/BLE metadata records and capability negotiation, BLE scanning, production key protection and keyboard approval/revocation UX, application ACK persistence, durable journal, GNSS parsing and observation-time positions, dedupe/quotas, CSV, independent destination ledgers/TLS upload clients, config migration, fragmentation and mixed-version tests. WDGWars official contract/terms verification remains unresolved. No observed identifiers, coordinates, packet payloads or user API keys are stored by this slice. It cannot generate or upload a wardriving file.
