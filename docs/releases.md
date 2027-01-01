# Installing a Durin release

**ADV 0.54** adds [one-command USB reports](adv-054.md). While stopped,
send `!REPORT` at 115200 baud and open **CLUSTER-HEALTH.html** from the
0.54 handoff to compare snapshots or check trip totals after a restart.
Only the ADV needs updating for this command. C5 stays at 0.4.2.

Already on ADV 0.52 or 0.53? The new viewer still accepts the
[individual diagnostic lines](adv-053.md) without a firmware update.

Open [GitHub Releases](https://github.com/jb66dmg52h-dotcom/durin-wardriver/releases)
and expand **Assets** on the release you want. Choose the ZIP for your board.
The automatic source archives contain code. The two downloads below contain
compiled firmware for 8 MiB boards.

| Board | Download | Use |
| --- | --- | --- |
| M5Stack Cardputer ADV (ESP32-S3) | `durin-cardputer-adv.zip` | Install the ADV and its matching C5 payload. |
| Seeed Studio XIAO ESP32-C5 | `durin-xiao-esp32c5.zip` | Set up each C5 over USB before assembly, or recover it. |

Already have paired C5s with the [OTA bootstrap](node-ota.md)? Install the
new ADV, stop recording and open **2 Nodes**. Use **I** for inventory.
From ADV 0.50 onward, **U** prompts for the selected C5 and **A** for
the whole base group. Confirm the target with **Enter**. Older ADV builds use U
for the entire group.
Keep all boards powered until **VERIFIED**. A full progress bar only confirms
that the ADV sent the bytes. Retry with **U** to skip confirmed builds.
Reinstalling the C5 USB package resets the active slot to the factory image.
The downloads contain no pairing keys. See the [provisioning guide](build-and-provision.md)
for initial setup.

ADV 0.52 and later support [trip summaries and recovery](adv-052.md).
Open **8 Trip Stats** for the latest totals or use `!TRIP` over USB.
The ADV still boots stopped. An interrupted summary shows only the last
valid checkpoint. Keep the SD card and its receipts.

Existing 0.4.1 nodes can stay installed. Install C5 0.4.2 over
the air to enable [read-only firmware and health reports](adv-050.md).
Use the [pre-drive checks](adv-049.md)
and the [0.51 upload history guide](adv-051.md). While stopped, open
**4 Files**, select a log and press **H** to read its history offline.
**V** checks a held CSV with a 0.51 or newer receipt online without
uploading the file again.

## Install over USB

1. Compare the ZIP's SHA-256 with the matching line in `SHA256SUMS.txt` on
   the same release. Use `Get-FileHash .\durin-cardputer-adv.zip` on Windows or
   `shasum -a 256 durin-cardputer-adv.zip` on macOS or Linux. Substitute the C5
   filename for a node.
2. Extract the ZIP and open **README.txt** in its board folder. Check the
   board, USB port, 8 MiB flash and existing layout. Back up settings first.
3. Get [Espressif's esptool 5](https://github.com/espressif/esptool/releases)
   or install it with `python -m pip install "esptool>=5,<6"`. No compiler,
   PlatformIO or ESP-IDF setup is needed.
4. From the folder containing `flash_args`, use the command in **README.txt**.
   Replace `PORT` with the board's actual serial port. Keep the quotes around
   `"@flash_args"` in PowerShell. Wait for verification to finish.

The USB commands write separate segments and skip the Durin pairing area
at `0x9000` through `0xefff`. A full erase, a padded factory image or an
incompatible existing layout can destroy pairing data. Never force a chip
mismatch. These checksums help detect damaged downloads.

## Hardware handoff

Open a successful **Firmware** run for the exact commit. Under **Artifacts**
download `durin-hardware-handoff-1` (the last number is the run attempt).
Sign in to GitHub if required. Push, pull request and manual runs retain this
artifact for seven days. Save a local copy before it expires. A handoff is a
pre-release. Only use it after the cluster, native and host jobs are green.

Extract the outer ZIP and read **START-HERE.txt**. The ADV folder is ready
for the installation procedure above. The C5 factory package stays zipped in
**recovery-only**. For an assembled cluster, use the ADV's built-in updater
when a C5 update is needed. **CLUSTER-HEALTH.html** compares diagnostic
lines locally in a browser. Return only the completed **REPORT.txt**.
Before editing it, verify the extracted files against **SHA256SUMS.txt**
from the root of the handoff, for example with `sha256sum -c SHA256SUMS.txt`.

Compare the stopped summary on **8 Trip Stats** before and after a normal
restart. In **REPORT.txt**, put the two full `!REPORT` blocks under
**Before** and **After** in the hardware section. Leave the first pair of
headings empty when using full blocks. For the upload history check,
use **H** only. No account or live WDG request is needed. Leave job IDs,
filenames and raw replies out of the report.

For a local handoff run `python tools/prepare_handoff.py` after the three
packaging checks below. It reads the clean, verified ZIPs from
`artifacts/release/` and writes `artifacts/handoff/`. It checks the commit
and both firmware versions. It refuses stale files and preserves edited
reports. Rename an old handoff folder before staging a different build.
Run `python tests/test_handoff.py` for the synthetic packaging tests.

## Publishing for maintainers

1. Tag a commit containing the Firmware workflow. To preview the packages,
   choose **Actions → Firmware → Run workflow** on the desired ref.
   A manual run provides a seven-day Actions artifact without editing a release.
2. Publish a GitHub Release or pre-release for that tag. The workflow builds
   the event commit, verifies the embedded C5, then tests both ZIPs offline
   with esptool. Packaging precedes the temporary node change used by CI.
3. Wait for **Firmware → publish** to complete. It adds the two ZIPs and
   `SHA256SUMS.txt` to that release after all three checks pass. The GitHub
   source archives may appear several minutes earlier.

Only the publish job requests `contents: write` through the built-in token.
Pushes, pull requests and manual previews never edit a release. If uploading
is interrupted, rerun **failed jobs** while the artifact is available so
the publisher reuses the same files. Matching assets are skipped. A moved
tag or conflicting download stops publication. Use a new tag for changed
firmware. Builds from the same source can have different timestamps.

This flow needs a release that allows post-publication uploads. With
[immutable releases](https://docs.github.com/en/code-security/concepts/supply-chain-security/immutable-releases),
prepare the files using a manual run on the tag and attach them to the draft
before publishing. A workflow that creates releases with its own
`GITHUB_TOKEN` will [not trigger another release workflow](https://docs.github.com/en/actions/how-tos/write-workflows/choose-when-workflows-run/trigger-a-workflow).

To reproduce the packaging checks locally, run the following from a clean
checkout with Python 3.12, Git and esptool 5.3.0 on the path.

```sh
python tools/build.py
python tools/package_firmware.py
python tests/test_release.py
```

The files are written to `artifacts/release/`. These commands neither access
a board nor upload files.
