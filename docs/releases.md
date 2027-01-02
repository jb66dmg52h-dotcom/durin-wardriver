# Install Durin 1.2.1

**Already paired? Update only the M5Stack Cardputer ADV.** The ADV includes
the XIAO ESP32-C5 application. Leave working 0.4.2 nodes and the optional
standalone ESP32-C6 in place.

Open [v1.2.1 on the n30nex fork](https://github.com/n30nex/durin-wardriver/releases/tag/v1.2.1). Back up the card and settings,
confirm the 8 MiB board and check the [SHA-256 list](https://github.com/n30nex/durin-wardriver/releases/download/v1.2.1/SHA256SUMS.txt).
On Windows use `Get-FileHash .\durin-cardputer-adv.html`. On macOS or Linux
use `shasum -a 256 durin-cardputer-adv.html`. Substitute the name of the
download you chose. Check against the same release.

| Download | When to use it |
| --- | --- |
| [Offline ADV installer](https://github.com/n30nex/durin-wardriver/releases/download/v1.2.1/durin-cardputer-adv.html) | Open the downloaded HTML in desktop Chrome or Edge. Choose the ADV port and check the board before confirming. [Installer guide](installer.md) |
| [ADV ZIP](https://github.com/n30nex/durin-wardriver/releases/download/v1.2.1/durin-cardputer-adv.zip) | Install over USB with esptool. See below. |
| [XIAO ESP32-C5 ZIP](https://github.com/n30nex/durin-wardriver/releases/download/v1.2.1/durin-xiao-esp32c5.zip) | First setup or USB recovery. Resets OTA slot selection. |
| [Quick start](https://github.com/n30nex/durin-wardriver/releases/download/v1.2.1/QUICK-START.txt) | Save these controls and recovery steps for offline use. |
| [Simulated display](https://github.com/n30nex/durin-wardriver/releases/download/v1.2.1/durin-display.html) | Explore six screens with sample data. Requires no board. |

The [upstream review](https://github.com/jb66dmg52h-dotcom/durin-wardriver/pull/5)
is separate. Physical 1.2.1 validation and live WDG confirmation remain open.
For an older installation, see [1.1 downloads](https://github.com/n30nex/durin-wardriver/releases/tag/v1.1)
and the [1.1 guide](adv-110.md). **Shift+D** can delete all logs on 1.1.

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

## First start

With a spare SD card installed, the ADV should start stopped. Press **T**
to check storage. The [1.2.1 quick guide](adv-120.md) covers **R** to
record, **S** to stop, **8 Trip Stats** for totals and **5 WDG** for
file results. Keep your card and receipts. For a held upload, see the
[history guide](adv-051.md).

For a new cluster, follow [initial provisioning](build-and-provision.md).
Existing paired C5s with the [OTA bootstrap](node-ota.md) can stay
installed. If you need to check a node, open **2 Nodes** while stopped
and press **I**. See [node controls](adv-050.md) before updating.

## Hardware handoff

For a bench check, open a successful **Firmware** run for the exact
commit. Under **Artifacts**, download `durin-hardware-handoff-1` (the last
number is the run attempt). Sign in to GitHub if required. Push, pull
request and manual runs retain this bench artifact for seven days.
Check that the cluster, native and host jobs passed.

Extract the ZIP. Verify **SHA256SUMS.txt** in the handoff folder before
editing any files, for example with `sha256sum -c SHA256SUMS.txt`.
Read **START-HERE.txt** and leave the C5 recovery package zipped.
Record the basic checks in **REPORT.txt**. No live WDG submission,
USB diagnostic session or C5 update is needed.

If support requests more detail, see the [USB report guide](adv-054.md),
[offline viewer](adv-053.md) and [bench tests](hardware-performance.md).
Return only the requested report. Leave out private logs and credentials.

### Installer builds

Non-release runs also retain `durin-adv-installer-1` for seven days.
Verify the extracted HTML against the checksum in that artifact. For
a published release, use the installer and checksum list on the release
itself. See [the installer guide](installer.md).

### Prepare a handoff locally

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
3. Wait for **Firmware → publish** to complete. After all three checks pass,
   it adds both ZIPs, the offline installer, the display walkthrough, the
   quick start and `SHA256SUMS.txt` to the triggering release. The GitHub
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

The two verified USB packages are written to `artifacts/release/`.
Follow the [installer build steps](installer.md#build-and-check-the-installer),
then run `python tools/stage_downloads.py` to prepare the complete set
under `artifacts/downloads/`. These checks run without a board or uploads.
