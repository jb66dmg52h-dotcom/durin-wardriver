# Durin Wardriver

**Cardputer ADV 1.2.1 · XIAO ESP32-C5 0.4.2**

[Download the offline ADV installer](https://github.com/n30nex/durin-wardriver/releases/download/v1.2.1/durin-cardputer-adv.html) · [Other downloads](https://github.com/n30nex/durin-wardriver/releases/tag/v1.2.1) · [Quick guide](docs/adv-120.md)

**Already paired? Update only the ADV.** Back up the SD card and settings.
[Verify the download](https://github.com/n30nex/durin-wardriver/releases/download/v1.2.1/SHA256SUMS.txt)
and open the HTML file in desktop Chrome or Edge with a USB data cable.
Check the physical board before confirming. The installer is for an
8 MiB M5Stack Cardputer ADV with a matching or blank partition table.

- [ADV ZIP](https://github.com/n30nex/durin-wardriver/releases/download/v1.2.1/durin-cardputer-adv.zip) for manual USB installation with esptool
- [XIAO ESP32-C5 ZIP](https://github.com/n30nex/durin-wardriver/releases/download/v1.2.1/durin-xiao-esp32c5.zip) for first setup or recovery only. It resets OTA slot selection.
- [Install and back up](docs/releases.md) · [Offline instructions](https://github.com/n30nex/durin-wardriver/releases/download/v1.2.1/QUICK-START.txt) · [First-time pairing](docs/build-and-provision.md)

This release belongs to the n30nex fork. [PR #5](https://github.com/jb66dmg52h-dotcom/durin-wardriver/pull/5)
tracks upstream review. Physical 1.2.1 checks and live WDG confirmation remain open.

## What's new in 1.2.1

**Update the ADV only.** The keyboard and display can run while the SD worker
saves and verifies a small group of local rows. Totals update together.
**S** waits for pending writes before closing the trip. If **WRITE ALERT**
appears, note the bottom line, press **S**, wait for **FINISHING** to clear
and [check both CSVs](docs/storage.md#csv-save-checks-in-12) before restarting.

**FILES**
includes the cluster CSV. **R** starts a fresh trip at zero. **8** retains
previous trips. Open **2 Nodes** for saved rows per peer and
[N5 details](docs/node-ota.md#what-aux-and-lost-mean).

**Shift+L** locks Home. **6 Settings** has Day, Dim and Night modes.
After an interruption, **RESTART REVIEW** explains what to check.
**Check your version before cleanup.** In **4 Files**, **Shift+D** previews
verified uploads on 1.2. On 1.1 that shortcut can delete all logs.

## Everyday controls

![Simulated ADV recording, saved totals, fresh trip and N5 details](docs/durin-1.2-display.png)

[Download the interactive display preview](https://github.com/n30nex/durin-wardriver/releases/download/v1.2.1/durin-display.html)
and open it in a browser. It uses sample totals and works offline.

The ADV starts stopped. Check the card, nodes, GPS and battery on the
opening screen. If it flags the last trip, press **8** before starting another.

| Key | Action |
| --- | --- |
| **1** Home | See AP, node, BT, Mesh, duplicate, CSV and file totals plus GPS coverage. **T** checks storage while stopped. |
| **R** / **S** | Start a new trip or stop and see the final totals. Wait for **FINISHING** to clear. |
| **Shift+L** | Lock or unlock Home. Unlock before stopping. |
| **2** Nodes | See confirmed rows. Select a node and press **Enter** for details. |
| **6** Settings | Change **DISPLAY** or enable **TRIP BEEP** for optional warnings. |
| **5** WDG | Review upload results. **U** or **Enter** sends pending files. |
| **4** Files | Select a log and press **H** for its local receipt. **E** ejects the card. |

The activity line pulses when the CSV total rises. **8 Trip Stats** adds time, distance and the exact GPS row count.
AP totals include node rows. GPS coverage is the share of CSV rows
with a position. The WDG screen separates file results from row counts
the service returned. Only WDG can confirm your score.

**SAVED** requires a verified summary and no reported storage errors.
For **PARTIALLY SAVED**, **SAVE FAILED** or **INTERRUPTED**, keep the card
and [review the totals](docs/adv-120.md#what-was-saved). Use the controls while parked.

### Setup and support

- [Copy one trip into RCR Drive](docs/storage.md#copy-one-trip-into-rcr-drive) (ADV 1.1 through 1.2.1)
- [First-time pairing](docs/build-and-provision.md) and [C5 updates over the air](docs/node-ota.md)
- [Wi-Fi and WDG setup](firmware/adv-wardriver/README.md#upload-configuration) and [held uploads](docs/adv-051.md)
- [Trip recovery](docs/adv-052.md), [optional USB diagnostics](docs/adv-054.md) and [hardware checks](docs/hardware-performance.md)
- [ADV manual](firmware/adv-wardriver/README.md), [keyboard](docs/keyboard-ui.md) and [roadmap](docs/roadmap.md)

## Build the Cardputer ADV and C5 nodes

With Git and Python 3.12 installed, run this from the repository root.

```sh
python tools/build.py
```

This creates a local Python environment under `.pio/`, installs the pinned
PlatformIO Core, builds the C5, embeds it in the ADV and checks both images.
The first run requires internet access. No board, SD card, credentials or
prebuilt firmware is needed. The last two lines show the application paths
and SHA-256 checksums. Use `-j 2` to limit compiler jobs on smaller machines.

See the [build guide](docs/build-and-provision.md) for direct PlatformIO
commands and the [C5 update guide](docs/node-ota.md) for the one-time USB bootstrap.

<details>
<summary>Original port notes and native-IDF reference</summary>

## November 10 ZIP-based ADV port

The new [ADV wardriver](firmware/adv-wardriver/README.md) ports the supplied C6 application to ADV: WiGLE CSV, GNSS-gated AP/BLE capture, keyboard UI, SD file browser, verified HTTPS uploads, and simultaneous receive-only MeshCore capture through the Cap LoRa-1262. Updated C5 nodes send real AP observations to this master. The native-IDF master described below remains a fallback; its diagnostic-only node receiver is not the new observation receiver. Do not use C6 binaries or merged factory images on the ADV.

## Original native-IDF fallback

One standalone-first Cardputer ADV scanner, optionally expanded by four XIAO ESP32-C5 scanners (user SKU 100010048). The Cap LoRa-1262 supplies GNSS and passively receives MeshCore on the Canadian 910.525 MHz narrow preset while Wi-Fi scanning continues; clustered devices are co-located in Canada.

The Cardputer boots in solo mode even with paired nodes, sweeps 2.4 GHz channels 1–11 passively and displays unique APs and the current channel. Press C to activate locally provisioned encrypted ESP-NOW peers; the Cardputer then listens on home channel 6 while nodes 1–3 sweep Canadian 2.4 GHz channels 1–11 and node 4 sweeps the configured Canadian 5 GHz plan. Every node returns to 2.4 GHz channel 6 before reporting over ESP-NOW. Press C again to return to solo scanning. Local beacon observations are written to new native CSV files on SD with fresh GNSS snapshots when available. See [storage behavior and safe eject](docs/storage.md). The protocol includes authenticated session/challenge/replay checks, bounded diagnostic batches, volatile receipt ACKs and retries. Node batches are not yet saved as observations, power-cut recovery is untested, and keys use plaintext lab NVS.

- [Compatibility and pinned-source reuse audit](docs/compatibility-and-reuse.md)
- [Phase-0 hardware experiment plan](docs/phase-0-plan.md)
- [Architecture, wire protocol, threat model and phased plan](docs/architecture.md)
- [Build, flash, provisioning and recovery instructions](docs/build-and-provision.md)
- [C5 ESP-NOW updates after assembly](docs/node-ota.md)
- [v0.16 AP capture scheduler and node health](docs/ap-capture-scheduler.md)
- [Build and test results](docs/validation.md)

Run host checks with `./tests/run.sh`; build targets with `./tools/build.sh master` and `./tools/build.sh node-c5` after exporting the pinned ESP-IDF environment.

The ADV keyboard dashboard provides manual start/stop, page navigation, runtime solo/cluster switching, SD flush/eject, Upload All, and a live MeshCore reception page. GPS lock marks capture ready but never starts it. The same control starts and stops AP/BLE plus MeshCore reception; Upload All sends pending WiGLE CSV and signed MeshCore MCL batches in one Wi-Fi session. See [keyboard controls and validation status](docs/keyboard-ui.md). The [GNSS page](docs/gnss.md) receives checksummed position, satellite, UTC, altitude and HDOP data from the cap, with no-fix and stale-fix handling. Downloaded prior-art source stays in references/ with original licences, separate from firmware. Evidence snapshots have SHA256 inventories. Do not distribute reference sources as original code.

</details>
