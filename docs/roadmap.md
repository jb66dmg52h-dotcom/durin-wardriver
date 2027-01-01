# Durin roadmap

Status is tracked separately for software and physical tests. Use the
[hardware handoff](releases.md#hardware-handoff) with an accessible spare
C5 and SD card before relying on any build in an enclosure.

| Version | Software | Evidence still needed |
| --- | --- | --- |
| 0.49 | [Pre-drive checks and content-verified receipts](adv-049.md) | Missing and nearly full cards, journal recovery after interruption, real storage latency |
| 0.50 | [Inventory, health, per-node OTA](adv-050.md) and a local diagnostic viewer | Mixed versions, a single-node trial with powered peers, skipped retry, recovery, measured memory and supply stability |
| 0.51 | [Offline WDG history and optional CSV verification](adv-051.md) | Spare-card restart with an interrupted receipt, on-device history controls and redacted examples of final WDG replies for existing uploads. |
| 0.52 | [Four recent trip summaries, checkpoint recovery and USB totals](adv-052.md) | Verify saved totals after restart, stop with pending writes and fallback after an interruption on an expendable setup. |
| 0.53 | [Offline comparison of hardware and trip reports](adv-053.md) | Check readability on a phone, compare a known pair of ADV reports and verify that clearing the page removes the results. |
| 0.54 | [One-command USB snapshots and restart checks](adv-054.md) | Compare two reports from one boot, repeat after a normal restart and check the stopped ADV with no SD card. |
| 1.0 | Stable release candidate | Repeatable [bench results](hardware-performance.md), recovery procedure and operator sign-off |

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

An inventory response verifies only the running build on that node at
that time. It cannot establish sustained power, physical rollback or
end-to-end service acceptance. Do not merge a queued or uncertain WDG
result into a confirmed total. Leave source files and receipts together.
