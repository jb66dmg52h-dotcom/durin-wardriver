# Build and lab provisioning

For a ready-to-flash download, start with the [release guide](releases.md).

## Cardputer ADV with ESP32-C5 companions

Install Git and Python 3.12. From the repository root, run
`python tools/build.py` (on Windows, `py -3.12 tools/build.py`).
It sets up PlatformIO Core under `.pio/venv` and verifies the build.
The first build downloads the compilers and libraries. Use
`python tools/build.py -j 2` to limit parallel compilation for both boards.

For a manual build in an activated Python environment, use the equivalent
PlatformIO commands.

```sh
python -m pip install platformio==6.1.19
pio run -d firmware/adv-wardriver
python tests/verify_firmware.py
```

The middle command builds both applications. It also works as `pio run` from
`firmware/adv-wardriver`. PlatformIO checks the C5 project on every ADV build,
so changes to shared code and node sources are picked up on incremental builds.
A failed node build stops the ADV build. The build ignores any old
`firmware/adv-wardriver/node-c5.bin` or SD card file.

| Target | PlatformIO output directory |
| --- | --- |
| ADV (ESP32-S3) | `firmware/adv-wardriver/.pio/build/cardputer_adv/` |
| XIAO ESP32-C5 | `firmware/node-c5/.pio/build/seeed_xiao_esp32c5/` |

Each directory contains its own `bootloader.bin`, `partitions.bin` and
`firmware.bin`. The node also has `ota_data_initial.bin`. Only the C5
application is embedded in the ADV. Run `pio run -d firmware/node-c5`
to build just the node. Keep the two checked-in `partitions.csv` files
under version control. Build outputs are ignored by Git. The release workflow distributes only the
verified ZIPs and their checksums.

The verifier checks the ESP image digests, partition boundaries, bootloader
sizes, factory offsets and the exact C5 payload in the ADV. Its two SHA-256
values identify the finished application files for comparison after copying.
These checksums detect accidental changes. They provide no authentication. The CI job also makes a temporary
change to the node code and rebuilds without cleaning. It checks for that
change in both images.

Both layouts assume 8 MiB flash and reserve 24 KiB at `0x9000` for NVS.
Before flashing existing hardware, compare the actual layout to the CSVs,
especially the pairing region. Use the [ADV flash notes](../firmware/adv-wardriver/README.md#build--flash-safety)
and [C5 bootstrap instructions](node-ota.md). A full erase or padded factory
image can overwrite pairing data. Building and checking images never flashes
a device.

## Original native ESP-IDF fallback

The following describes the older master in `firmware/master`. It is a
separate target and is not needed to build the ADV with its C5 payload.

The firmware saves local beacon observations and fresh capture-time GNSS snapshots to native SD CSV files; see [storage.md](storage.md). It does not yet produce WiGLE/WDGWars exports. The Cardputer always starts in standalone mode and sweeps Canadian 2.4 GHz channels 1–11, including when C5 peers are paired. C activates the provisioned cluster or returns to solo at runtime. The six-page keyboard dashboard is described in [keyboard-ui.md](keyboard-ui.md), including pending hardware checks. See [solo-review.md](solo-review.md) for scan timing and limitations and [gnss.md](gnss.md) for live receiver support. Node ACK is volatile. BLE scan, recoverable journal and service export/upload are not implemented. Keep the cap antenna installed as required by M5Stack; LoRa CS is high and radio reset low, no driver starts it.

### Native build from a clean checkout

Prerequisites: Linux, Git, Python 3.12, compiler tools, host OpenSSL development headers for host tests. Install ESP-IDF's documented OS prerequisites. Firmware needs no Arduino or third-party managed component.

```sh
git clone --branch v5.5.3 --depth 1 --recursive --shallow-submodules https://github.com/espressif/esp-idf.git ../esp-idf
../esp-idf/install.sh esp32s3,esp32c5
. ../esp-idf/export.sh
python -m pip install -r tools/python-lock.txt
./tools/build.sh master
./tools/build.sh node-c5
./tests/run.sh
```

Run from project root. The Python 3.12 package snapshot is tools/python-lock.txt; IDF recursive submodule revisions are recorded in tools/idf-submodules.lock. The validated environment used CMake 3.30.5 and Ninja 1.11.1.1. build.sh checks IDF commit before building and sets the explicit target. Do not flash a binary built for the other target. Configure flash size only after reading physical board identity; current defaults assume documented 8 MB parts. No PSRAM use assumed. The fallback master has a single application slot. The C5 uses the custom OTA layout.

Flashing later, when boards arrive:

```sh
cd firmware/master
idf.py -p /dev/ttyACM0 flash monitor
# For a node, use firmware/node-c5 and that node's actual USB port.
```

Use the manufacturer G0/BOOT+reset procedure to enter bootloader if needed. An unconfigured master starts scanning immediately; an unconfigured node prints its station MAC and enters setup. On the master, press G0 during the printed two-second window to configure cluster peers. On a configured board, press G0 (master, GPIO0) or BOOT (C5, GPIO28) during that window after normal boot. Holding a boot button across reset instead enters the ROM flashing loader. Factory NVS errors halt rather than erasing keys silently.

## Local key setup

**Lab limitation: this build stores the PMK and LMKs in plaintext NVS. Use throwaway random keys, a trusted USB host and a terminal without logging/local echo. Hardware flash access can extract them. Production protected storage is pending.** Do not enter API keys; no service credentials are needed.

Use a password manager or OS cryptographic random generator for one random 16-byte PMK and four independent random 16-byte LMKs. Each key is represented by 32 hex digits. Never use example literals as keys or copy keys into the repository. The firmware rejects zero keys, duplicate node IDs/MACs/LMKs, multicast MACs and role/count mismatches. It cannot prove a user-entered nonzero key was generated randomly. MAC hex strings omit colons.

On master setup, enter these commands using real values; angle-bracket placeholders are explanatory:

```text
base <nonzero-cluster-decimal> 0 <pmk32hex>
peer 1 <node1-mac12hex> <node1-lmk32hex>
peer 2 <node2-mac12hex> <node2-lmk32hex>
peer 3 <node3-mac12hex> <node3-lmk32hex>
peer 4 <node4-mac12hex> <node4-lmk32hex>
save
```

On node 1 (repeat for IDs 2–4):

```text
base <same-cluster-decimal> 1 <same-pmk32hex>
peer 1 <master-mac12hex> <node1-lmk32hex>
save
```

Firmware emits OK/REJECTED, never key contents; saving commits and reboots. Provisioning replaces the full config only on valid save. If you mis-enter a peer, reboot and press the button during the setup window, then re-enter the complete config; there is no partial remove/edit command. Master may temporarily use fewer peers for the one-node experiment. Each node has exactly one master entry whose logical node ID is that node's own ID.

USB setup is the explicit physical trust action; automatic radio pairing does not exist. To revoke/rotate, provision a replacement full config with new keys on master and all retained nodes. Back up keys in a password manager, not SD or diagnostic logs. Ordinary firmware flashing does not intentionally erase NVS; confirm the IDF flash command addresses before restoring a backup. Do not erase full flash unless intentionally discarding lab configuration; no observation spool exists yet.

## First hardware checks

Master SESSION screen shows LOCAL AP (unique BSSIDs passively seen since boot, capped at 256), CH (current Wi-Fi channel), NODES (peers heard within 6 s), RX (volatile diagnostic batches) and ERR. USB gives raw beacon and error counters. In solo mode online nodes remain zero. Nodes report sync, pending batch, ACKs, rejects, send errors, queue drops, discarded pending telemetry and heap. Known peers are online after an authenticated HELLO, so online status alone is not proof of successful scanning or report delivery.

Check one node before four. Confirm radio home/scan timing with external capture; compare controlled beacons against scan dwell. Force wrong keys, node/master reboots and RF loss. Then run the tests in phase-0-plan.md. GNSS and SD now have basic bench evidence; full combined-load and power-loss testing remains outstanding. Native local logging is experimental and remote uploads are not implemented. Flush/eject SD before rebooting or removing the card.
