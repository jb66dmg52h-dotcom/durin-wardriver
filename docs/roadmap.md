# Durin roadmap

[Durin 1.2.1](https://github.com/n30nex/durin-wardriver/releases/tag/v1.2.1) is available on the n30nex fork.
[Upstream PR #5](https://github.com/jb66dmg52h-dotcom/durin-wardriver/pull/5)
tracks the changes. C5 stays at 0.4.2. See the [installation guide](releases.md).

## ADV 1.2.1

The ADV moves local CSV writes and readback off the keyboard loop, reuses
verified journal work and shows the first failing storage step. A
[physical retest](hardware-performance.md#adv-121-storage-retest) is still
needed to confirm responsiveness and reconcile both CSVs after Stop.

## ADV 1.2

The [1.2 guide](adv-120.md) covers restart review, recoverable SD settings, sign-in removal,
a Home key lock, three brightness levels, reduced motion, C5 guidance and a
preview of verified files for cleanup. The [desktop installer](installer.md)
bundles the checked ADV image for offline installation.

The 1.1 field report included a local CSV discrepancy, a quiet auxiliary
peer and totals that appeared to carry over. The ADV verifies local
rows, includes the cluster CSV in **FILES**, and starts a new trip at zero.
The ESP32-C6 standalone uses the existing N5 delivery format. Its status and
the ADV's [N5 details](node-ota.md#what-aux-and-lost-mean) can help identify
where contact or storage stopped. The physical causes remain unconfirmed.

Next, run the [1.2 bench checks](hardware-performance.md#adv-12-bench-checks)
on a spare setup, including two trips without a reboot, an interrupted
write, N5 contact and CSV totals. Verify a multi-file
[RCR Drive import](storage.md#copy-one-trip-into-rcr-drive) on a phone
with a synthetic trip. Keep the import local.

## What still needs hardware testing

Check the startup panel, final save label, restart and optional alerts.
Use the [short handoff](releases.md#hardware-handoff) with a spare SD
card. Check that the dashboard is legible, the AP total includes node
rows and the GPS display makes sense with and without position data.
Compare the final totals on **8 Trip Stats** and review
**5 WDG** without initiating an upload.

The [extended bench checks](hardware-performance.md) cover the remaining
hardware questions. Record actual results for storage and restart recovery,
mixed C5 versions, single-node OTA, power stability and responsiveness.
A passing build alone cannot establish these results or WDG credit.

## Earlier features

| ADV | Guide |
| --- | --- |
| 1.1 | [Save labels, controls and WDG results](adv-110.md) |
| 1.0 | [Trip dashboard and WDG basics](adv-100.md) |
| 0.54 | [USB snapshots and restart checks](adv-054.md) |
| 0.53 | [Compare reports offline](adv-053.md) |
| 0.52 | [Saved trip summaries and recovery](adv-052.md) |
| 0.51 | [Upload history and optional CSV verification](adv-051.md) |
| 0.50 | [Node inventory and per-node updates](adv-050.md) |
| 0.49 | [Storage checks and receipts](adv-049.md) |

## How to test the next change

Run `bash tests/run-hardware.sh` for simulated node transport, storage
startup, trip recovery, keypad and screen checks. Run `bash tests/run-ui.sh`
for keyboard behavior, `bash tests/run.sh` for protocol tests and
`bash tests/run-wdg.sh` for offline receipts and history matching.
Run `python tests/test_handoff.py` for synthetic handoffs and
`node tests/test_cluster_health.mjs` for the local reader. Run
`node tests/test_report_comparison.mjs` to check the comparison, text
export and import of the actual handoff form. Run
`node tests/test_usb_report.mjs` for USB snapshot and restart checks.
After the hardware suite, pass `tests/build/usb-report.txt` as the first
argument to that Node test to check the actual C++ output in the viewer.

The Firmware workflow also builds the original master and standalone C5,
checks the paired build, replays flash plans without a board and confirms
a changed node application replaces the embedded copy.

See [node status definitions](adv-050.md) and [upload history](adv-051.md)
for help interpreting a result.
