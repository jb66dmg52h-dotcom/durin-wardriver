# Durin Wardriver

Public source for the Durin standalone-first passive wardriver: Cardputer ADV
master, ESP32-C5 nodes, GNSS, SD logging, Wi-Fi/BLE capture, ESP-NOW clustering,
and receive-only MeshCore support.

## ADV 0.54 and C5 0.4.2

**Take one USB snapshot.** Stop with **S** and let writes finish.
Send `!REPORT` with a newline at 115200 baud. The ADV prints the
selected trip, hardware readings and cached node results in one block.
Copy from `ADV_REPORT` through `ADV_END`.

**Compare reports offline.** Open **CLUSTER-HEALTH.html** from the
[hardware handoff](docs/releases.md#hardware-handoff) and choose
**Try sample** or paste a block on each side. For a normal restart,
select the same saved trip before and after. Choose **Compare**, then
**Restart check** to check all ten totals and any storage warnings.

Only the ADV needs the firmware update for `!REPORT`. C5 stays at 0.4.2.
The [viewer](tools/cluster-health.html) still reads individual lines from
0.52 and 0.53. See the [0.54 guide](docs/adv-054.md) for complete blocks,
older reports, counter resets and privacy.

### Trip Stats

**Trip Stats now survives a restart.** Press **8** to see live totals or
review the last four saved trips. While stopped, **;** opens an older
trip and **.** opens a newer one. Send `!TRIP` over USB for a single
line of totals without coordinates, filenames, device IDs or credentials.

If the power fails, the ADV stays stopped. **INTERRUPTED** shows the
last valid checkpoint. Newer rows may be missing from the summary.
See the [0.52 trip guide](docs/adv-052.md) for storage warnings and recovery.

### WDG upload history

**Check an upload without sending it again.** Stop with **S**, open
**4 Files**, select the log and press **H** for local receipt history.
For an eligible held CSV, **V** checks the latest five WDG uploads online.
A missing or uncertain match leaves the file on hold. Keep the log and
its `.WDG` marker together. Read the [0.51 guide](docs/adv-051.md)
before retrying an interrupted upload.

### Cluster maintenance

The C5 version is unchanged from ADV 0.50. No node update is needed for
trip summaries or upload history.

Install the ADV first. Stop with **S**, open **2 Nodes** and press **I**
for a read-only inventory. Select a node with **;** or **.** and press
**Enter** for details. An older C5 can still update over the air. It
shows **LEGACY** until it supports the new report.

**U now prompts for one selected C5.** Confirm the displayed ID before
pressing Enter. After one node passes, **A** can check and update the
base group. Peer 5 stays untouched. See the [cluster guide](docs/adv-050.md)
and [roadmap](docs/roadmap.md).

### Storage and upload receipts

While stopped, press **T** on the dashboard to check storage before a
drive. Every start repeats the test. Use **!CHECK** over USB for the
same check. New WDG receipts identify the exact file contents. Leave
older markers on the SD card for review. See the [0.49 field guide](docs/adv-049.md)
for the result labels, upgrade behavior and recovery steps.

For a hardware check before release, use a successful **Firmware** run's
[hardware handoff](docs/releases.md#hardware-handoff). The download includes
an installation guide, the compiled ADV with embedded C5, a separate recovery
ZIP, an offline **CLUSTER-HEALTH.html** viewer and a report form.

## Flash without compiling

For a paired cluster that already uses OTA, take **durin-cardputer-adv.zip**
from [GitHub Releases](https://github.com/jb66dmg52h-dotcom/durin-wardriver/releases).
Install the ADV. To update one C5, use **Nodes → U**. Keep boards powered until the
ADV confirms each running C5 build. See the [OTA guide](docs/node-ota.md).

Use **durin-xiao-esp32c5.zip** for a new node or deliberate USB recovery.
See the [release guide](docs/releases.md) and the README in the ZIP.
For display, keypad, memory and storage measurements, see
[hardware performance and bench checks](docs/hardware-performance.md).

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

## Collaboration

This repository is public. Your friend can clone it, open issues, and submit
pull requests without any account changes. Direct push access can be granted
later from GitHub if needed; never share credentials in issues or source files.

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
