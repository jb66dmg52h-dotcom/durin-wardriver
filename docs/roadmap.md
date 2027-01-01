# Durin roadmap

**ADV 1.0** simplifies the AP dashboard, trip summary and WDG results.
Start with the [quick guide](adv-100.md) or [download the fork release](releases.md).
C5 stays at 0.4.2. The screens use the same controls and upload process.
WDG still determines points.

## What still needs hardware testing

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
