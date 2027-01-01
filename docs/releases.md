# Install Durin 1.1

**1.2 is under review.** Keep the 1.1 cluster test on this release.
Keep 1.2 unpublished during the 1.1 hardware follow-up and 1.2 bench checks. For branch checks, use the [1.2 guide](adv-120.md).

Open [Durin v1.1 downloads on n30nex’s fork](https://github.com/n30nex/durin-wardriver/releases/tag/v1.1).
For an assembled cluster with paired C5s, download the **Cardputer ADV**
package and [checksums](https://github.com/n30nex/durin-wardriver/releases/download/v1.1/SHA256SUMS.txt).
The ADV includes the matching C5 application. C5 remains at 0.4.2.
No node update is required for the new screens.

For a walkthrough without a board, download the
[offline preview](https://github.com/n30nex/durin-wardriver/releases/download/v1.1/Durin-1.1-display.html) and open it in a
browser. It plays simulated trips. The [offline guide](https://github.com/n30nex/durin-wardriver/releases/download/v1.1/QUICK-START.txt)
fits on the SD card. Neither file is needed to flash the board.

| Download for an 8 MiB board | When to use it |
| --- | --- |
| [durin-cardputer-adv.zip](https://github.com/n30nex/durin-wardriver/releases/download/v1.1/durin-cardputer-adv.zip) | Install ADV 1.1 on an M5Stack Cardputer ADV. |
| [durin-xiao-esp32c5.zip](https://github.com/n30nex/durin-wardriver/releases/download/v1.1/durin-xiao-esp32c5.zip) | Set up or recover a Seeed Studio XIAO ESP32-C5 over USB. This resets slot selection. |

The v1.1 tag belongs to the fork. Follow [upstream PR #5](https://github.com/jb66dmg52h-dotcom/durin-wardriver/pull/5)
for review. [Upstream releases](https://github.com/jb66dmg52h-dotcom/durin-wardriver/releases)
are separate. Use packages and checksums from the same release.

If you need the previous release, use [v1.0](https://github.com/n30nex/durin-wardriver/releases/tag/v1.0)
and the [1.0 guide](adv-100.md).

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
to check storage. The [1.1 quick guide](adv-110.md) covers **R** to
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
request and manual runs retain this pre-release artifact for seven days.
Check that the cluster, native and host jobs passed.

Extract the ZIP. Verify **SHA256SUMS.txt** in the handoff folder before
editing any files, for example with `sha256sum -c SHA256SUMS.txt`.
Read **START-HERE.txt** and leave the C5 recovery package zipped.
Record the basic checks in **REPORT.txt**. No live WDG submission,
USB diagnostic session or C5 update is needed.

If support requests more detail, see the [USB report guide](adv-054.md),
[offline viewer](adv-053.md) and [bench tests](hardware-performance.md).
Return only the requested report. Leave out private logs and credentials.

### ADV installer preview

Non-release builds also produce `durin-adv-installer-1`, with the same
run-attempt suffix and seven-day retention. It is a separate offline
installer for the ADV. Its contents and checksums are separate from the
hardware handoff and release downloads. See the [installer guide](installer.md)
for device checks, browser support and offline build steps.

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
