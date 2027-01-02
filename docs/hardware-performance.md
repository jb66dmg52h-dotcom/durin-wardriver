# Cardputer ADV and XIAO C5 performance

For everyday use, see the [1.2.1 quick guide](adv-120.md). The checks below
are optional bench procedures. Physical validation of ADV 1.2.1 on an
assembled cluster remains open.

## ADV 1.2.1 storage retest

Keep a copy of the original card. Use a spare card and update only the ADV.
On a stationary authorized bench, press **T** and check for **READY**. Start
with **R**. During a run lasting at least two minutes, switch between **1**
and **8** while totals change. Check response near 50 rows and beyond 150.
Press **S** once as the count changes. Verify **FINISHING** clears, compare
the two files as described below, then start again and check for zero totals.
If the ADV shows **WRITE ALERT**, record the first line of detail immediately,
then press **S** and record **8** before restarting. Keep the card intact.
Report any reset separately from a manual power cycle. A checkpoint can lag
the files. Share only the error text and aggregate counts.

## ADV 1.2 bench checks

Use a spare ADV and a backed-up
card with disposable settings and logs. Mark each step as passed, failed
or skipped. Do not send credentials, raw logs or card images.

1. **Reconcile a save.** On a controlled bench, use a fresh spare card.
   Check the local CSV and the cluster CSV separately after stopping,
   waiting for **FINISHING**, ejecting and backing up the card. Exclude
   the two header lines in each CSV. Count data records with a CSV reader.
   Compare the sum to **CSV ROWS**. Check **FILES** against CSVs with
   confirmed rows and **NODE AP** against the node total. Legacy peer
   rows can be stored locally. Mesh records are separate. Keep any
   unrenamed numbered CSV and record the exact error on **8**. Check
   the same totals again after a normal restart. On a slow card, record
   the maximum write time and check the response to Stop and page keys.
2. **Lock and sleep.** Press **Shift+L** on Home. Try S, Space, Opt, G0 and
   a page number. The trip state and page should stay put. Release Shift,
   sleep and wake, then unlock with **Shift+L**. Check a deliberate stop
   while unlocked. Test the first G0 press from sleep.
3. **Brightness.** Cycle Day, Dim and Night. Check readability, RGB off
   in both reduced levels, motion off in Night and readable alerts. Try
   sleep, wake, normal restart and a return to Day. Watch for flicker, a
   stuck display or loss of the configured LED mode.
4. **Restart review.** Test normal restart and an interrupted session
   with a saved checkpoint on the spare card. The latter should prompt
   for review and identify the latest verified checkpoint. Check **8**
   against the saved summary. G0 and R must stay blocked during review.
5. **Settings.** Use dummy credentials. Save a backup, change brightness,
   restore and restart. Try a valid older backup and an invalid value.
   With power off, stage a valid old setting as its `.bak` and an
   interrupted replacement under its original name. The old value should
   return. Test cancellation and expiry of **FORGET** before confirming it.
   Check the files and reboot. Preferences and pairing must stay intact.
6. **Cleanup.** Only on 1.2, use disposable logs with trusted test receipts.
   Include queued, incomplete, stale and unverifiable cases. Check **Shift+D**,
   browse names, cancel, let the prompt expire, then confirm a small batch.
   Verify the remaining file contents and trip summaries independently.
   Test **D** separately on an expendable file. Plain Enter must cancel it.
7. **C5 advice.** Check **I** with one paired node off and then powered.
   Confirm the selected row's status and advice. Opening and cancelling
   **U** must leave every board unchanged. No OTA update is required.
8. **Auxiliary peer.** If N5 is configured, check **AUX**, last contact
   time, reports and saved rows in Details. Check that a quiet peer
   changes to **LOST** without erasing saved totals. Check that the next
   Start clears the per-trip values. Compare the [C6 and ADV screens](node-ota.md#what-aux-and-lost-mean)
   during recording and again after Stop. Note the last local result.
   Leave the C6 firmware unchanged.
9. **Two trips without rebooting.** After a clean save, press Enter.
   Home should be stopped at zero. Start directly from Trip Stats with
   **R** and check Home, USB status and per-node counters before new rows.
   Stop again and use **8** to confirm both summaries. Repeat with a
   failed storage check. The warning and previous totals must survive.
10. **Offline installer.** Use the [installer steps](installer.md) with a
   compatible, backed-up spare. Check port cancellation and disconnect
   before confirming. On success check boot version, pairing and settings.
   Do not install on an unknown partition layout.

## ADV 1.1 screen checks

Use a spare card and a controlled bench setup. No live upload is needed.

1. Check the startup panel for SD, node status, GPS and battery. Check
   any last-trip warning with **8**. **1** returns home. Press **T**.
   Confirm that **STORAGE READY** leaves the ADV
   stopped. Press **R** and check that the AP dashboard shows the current
   trip. **AP ROWS** includes **INCL NODE AP**. Check that CSV rows
   equal AP plus BT. With a buffered display the small line moves while
   recording and pulses on a row increase. Values should update directly.
   Check that sleep and wake restore live values and no scrolling is
   required for the other counters. **GPS FIX** or **GPS WAIT**
   describes the current position status. **GPS ROWS** shows the share
   of CSV rows with a position. With no rows, coverage is unknown.
2. Press **S** and let pending writes settle. **Trip Stats** opens
   automatically. Compare the totals with the dashboard, allowing for
   node writes that finished after stop. Trip Stats shows the exact
   GPS row count, duration, distance and coverage. Look for readable storage
   warnings and fresh counters at the start of the next trip. Expect
   **SAVED** after a clean stop. If any write fails, preserve the card and
   note **PARTIALLY SAVED** or **SAVE FAILED**. A damaged archive can show
   **CHECK HISTORY**. Never remove the card during a write.
3. Open **5 WDG** and review existing file results and any reported row
   counts. A **?** means WDG did not supply that count. File duplicates
   and duplicate rows are separate figures.
   Use **4 Files → H** for a saved receipt. Keep queued or uncertain
   files and receipts together. The counts cannot establish WDG points.

4. With a spare SD card, toggle **6 Settings → TRIP BEEP** and check
   that it persists across a normal reboot. At the bench, check that
   boot and a planned shutdown stay quiet. After a stable connection
   with two or more nodes, switch off one idle node while the ADV is
   recording. A sustained drop should chirp once with sound enabled.
   A brief drop or a muted trip should stay quiet. Restore the node and
   confirm recovery. Leave power stable during any firmware update.

## Optional storage and diagnostic checks

Power off before changing cards. With no card, expect **NO SD CARD**
and a blocked start. Refit the spare and repeat **T**. With less than
16 MiB free, expect **NEED 16 MIB FREE**. If a suitable spare is
unavailable, skip that case. See the [storage checks](adv-049.md).

For comparisons use [USB diagnostics](adv-054.md) and the
[offline viewer](adv-053.md). On a configured cluster, check for
`writer=1` and `inbox=1` in `ADV_HW`. Keep full terminal logs private.

## Evidence behind the measurements

The display and keypad figures below come from deterministic host tests
for ADV 0.48 and C5 0.4.1. Measure current draw, real SPI latency, OTA
reliability and temperature on the assembled cluster before drawing
conclusions about battery runtime or field performance.

## First upgrade on an assembled cluster

Use the [OTA guide](node-ota.md). The factory and two 2 MiB C5 slots stay
in place. An already current C5 answers a short status check, avoiding
another full transfer and flash write. A legacy Durin node needs one
normal transfer before it can report its running build. For an image of
480,784 bytes, the previous Windows build, that saves 2,796 DATA packets
per skipped node before retries. Each holds up to 172 bytes. The C5 now
logs transfer milestones near 64 KiB boundaries and every error, and only
writes its status LED when the requested level changes.

[Seeed's board guide](https://wiki.seeedstudio.com/xiao_esp32c5_getting_started/)
identifies the 8 MiB XIAO ESP32-C5. The existing build uses a 240 MHz CPU,
brownout detection, rollback and an 8 KiB main task stack. External RAM
is disabled in the inspected C5 configuration. These changes do not require
it. The release check compares the application descriptor with the SHA-256
of the actual C5 ELF, checks rollback configuration and checks the complete
C5 application against its embedded copy in the ADV.

## Display and keypad

The [Cardputer ADV pinout](https://docs.m5stack.com/en/core/Cardputer-Adv)
places a 240 × 135 LCD on a separate SPI bus and shares GPIO38 between
backlight control and RGB power. Keep the existing 20 MHz display clock.
Stop LED writes with the screen asleep and avoid repeating a steady color.
On 1.2, Day keeps the existing steady output. Dim and
Night use the [M5GFX ADV backlight frequency](https://github.com/m5stack/M5GFX/blob/master/src/board_detect/m5/generated/esp32s3_board_data.hpp#L948-L975)
of 256 Hz with 8-bit duties of 112 and 32. The firmware blanks RGB before
switching to PWM and returns to steady full brightness if setup fails.
Verify the shared supply on an actual board before release.

The pinned [Arduino_GFX indexed canvas](https://github.com/moononournation/Arduino_GFX/blob/00dcd6842c4fe10026468dee83511a4e8bfff50a/src/canvas/Arduino_Canvas_Indexed.cpp)
sends the whole image on flush. That is 64,800 RGB565 pixel bytes per
refresh, at least 25.92 ms on the 20 MHz wire, excluding commands and gaps.
The existing 32,400-byte canvas now has a 72-byte change cache. It checks
15 nine-row bands and the palette, then sends adjacent changed bands in
one [indexed bitmap call](https://github.com/moononournation/Arduino_GFX/blob/00dcd6842c4fe10026468dee83511a4e8bfff50a/src/Arduino_TFT.cpp).
A forced refresh, palette change, wake or canvas replacement invalidates
the cache. The five-second redraw bounds stale pixels after a CRC collision
or a missed write. Direct drawing remains available under memory pressure.

| Ten seconds at 4 Hz, first frame included | Pixel bytes | Reduction |
| --- | ---: | ---: |
| Previous full refresh × 40 | 2,592,000 | — |
| Static canvas, full redraws at 0 and 5 s | 129,600 | 95.0% |
| One nine-row band changes each time | 293,760 | 88.7% |

The test also compares every output pixel against the reference canvas
across 400 mixed frames, including palette changes. A continuously changing
full screen still needs the full payload and incurs the CRC cost. Drawing
into the canvas still happens every refresh.

The [M5Stack keypad driver](https://github.com/m5stack/M5Cardputer/blob/master/src/utility/Keyboard/KeyboardReader/TCA8418.cpp)
uses the interrupt line. Durin checks active-low GPIO11, keeps I²C outside
interrupts, drains one key per poll and has a 200 ms fallback. The
[TI TCA8418 datasheet](https://www.ti.com/lit/ds/symlink/tca8418.pdf)
describes the ten-entry FIFO, overflow and write-one-to-clear status. With
a healthy idle pin, the host test counts 50 reads and zero clears in ten
seconds. The old 20 ms loop would request 500 reads and 500 clears in the
same ideal schedule. A FIFO overflow or three successive I/O errors starts
two-second retries of the keypad alone. Lost keys cancel Shift and pending
delete, upload and OTA confirmations.

## Read measurements on the ADV

At 115200 baud on USB, send `!HW` and a newline. The single `ADV_HW` line
omits network names, identifiers and positions. Counters are cumulative
since boot and may wrap. Subtract two samples from the same boot. Other
serial output can contain private information.

| Output | How to use it |
| --- | --- |
| `reset`, `battery_mv` | ESP reset reason code and smoothed battery ADC estimate. Verify rail dips with an instrument. |
| `heap`, `largest`, `minimum`, `canvas` | Internal byte-addressable heap in bytes, largest block, low-water mark and whether the canvas is allocated. Compare against the [ESP-IDF heap metrics](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32s3/api-reference/system/heap_debug.html). |
| `frames`, `skipped`, `rows`, `present_max_us` | Buffered UI refreshes, ones with no transfer, rows sent and peak comparison plus transfer time. Pixel bytes equal the row delta × 480. Boot, screen blanking and direct drawing are excluded. |
| `sd_hz`, `flushes`, `flush_max_us` | Selected SD mount clock, completed local block attempts and peak worker time for one block including readback. Queue wait is excluded. This does not measure every filesystem operation or guarantee power-loss durability. |
| `keypad`, `polls`, `errors`, `overflows`, `recoveries` | Ready state, serviced polls, runtime I/O errors, FIFO overflows and successful reinitializations. |
| `writer`, `inbox` | ADV 0.49 node writer task and receive queue initialization. Use `!CHECK` while stopped to test storage. |

## ADV 0.54 USB snapshot check

Use the [USB report guide](adv-054.md) and a terminal at 115200 baud.
These checks require no live service or deliberate power loss.

1. While stopped and idle, send `!REPORT` twice with a short interval.
   End each command with a newline. Check that each block has matching
   opening and closing lines, a common boot marker and an increasing
   sequence. Compare the two blocks in **CLUSTER-HEALTH.html**. With
   unchanged version and reset code and no falling counters, expect
   automatic ADV counter differences.
2. During the existing missing-card check, repeat `!REPORT` while stopped.
   Expect a complete block even with no card. Check that the command
   leaves the screen alone and starts no inventory, storage test or upload.
   Use `!CHECK` separately for the storage result.
3. During the normal restart trial below, use `!REPORT` on the same trip
   before and after reboot. Choose **Compare**, then **Restart check**.
   Expect matching **COMPLETE** totals, clear storage flags and no ADV
   counter differences across boots for cumulative values. Agreement
   alone cannot establish a restart.
4. If you see `ADV_REPORT error=...`, record the reason separately and
   retry while stopped and idle. Keep only complete blocks in the form.

Run `bash tests/run-hardware.sh` and `node tests/test_usb_report.mjs`
for the offline checks. Record actual board results separately.

## ADV 0.53 offline comparison check

Extract **CLUSTER-HEALTH.html** and open it locally. The
[comparison guide](adv-053.md) also applies to ADV 0.52 reports. The
page needs no board, account or internet connection.

1. Choose **Try sample** on a phone or desktop. Check that labels, units,
   warnings and both values remain legible. Use **Clear** and check that
   the sample disappears.
2. Compare two `ADV_HW` lines from the same boot, or use a single snapshot
   for review. Choose **Same ADV boot** only if the ADV ran uninterrupted
   between measurements. Keep the interval and test conditions in your
   notes. A lower counter after a restart cannot establish an improvement.
3. If you have a completed **REPORT.txt**, use **Open report**. Compare
   the two `ADV_TRIP` entries from the normal restart check below. Leave
   **Same ADV boot** off. Verify the fields against the original lines.
   Record the actual ADV version and browser in your notes. Keep raw logs out of the handoff.

Run `node tests/test_cluster_health.mjs` and `node tests/test_report_comparison.mjs`
for the offline viewer tests.
Run `python tests/test_handoff.py` to verify the handoff includes the
same HTML file.

## ADV 0.52 trip summary check

Use the controlled bench setup, a spare SD card and stable power. No
account, upload or intentional interruption is required.

1. During the normal start and stop check, open **8 Trip Stats**. Expect
   **RECORDING** and an advancing timer. Allow at least 30 seconds with storage
   available. Press **S** and time how long it takes to show **SAVED**.
   Let **FINISHING** clear before switching off. On a save warning,
   copy the totals before restarting and record the failure.
2. Compare `!TRIP` before and after a normal restart with the same card.
   Expect a stopped boot, the same final totals and no storage warnings
   on a healthy card. Record `write_error` and `history_error` separately.
   A saved summary alone cannot certify that every log write succeeded.
3. If several trips are available, browse older and newer summaries.
   Check that `!TRIP` follows the selection, then reports the newest
   after **Enter**. With five completed trips, only the newest four
   should remain. See the [field definitions](adv-052.md).

**Optional recovery trial on an expendable setup only.** Use a card with
no valuable data and a known recovery path. After a checkpoint, simulate
loss of power during a trip, away from any firmware update. Confirm a
stopped boot and **INTERRUPTED** with the last valid totals. A busy card
can leave a larger gap than the nominal 30 seconds. Record the displayed
state and aggregate totals only. Skip this trial for routine handoffs.

## ADV 0.51 upload history check

Use a spare SD card. While stopped, open **4 Files** and press **H** on
the same log before and after restarting the ADV. Compare the status
and whether the history page opens and closes cleanly. Do not send a
log during this test. For a held CSV, leave **V** for a separate online
check with the account owner. Record only status labels and any screen
or storage problems. See the [history guide](adv-051.md).

## Cluster check from ADV 0.50 onward

Use **2 Nodes → I** before any update. Compare the [node detail
screen](adv-050.md) with `!NODE_STATUS` before and after each test.
Record the actual version, error code, uptime and memory readings.
A legacy or missing report leaves those fields unavailable. Establish
the first measurement on one accessible C5 with **U** and confirm the
other peers stay unchanged before using **A**.

## Bench priorities

1. **Validate OTA with one accessible spare.** Start with a paired older
   C5. Confirm its first upgrade verifies after reboot. Retry the same ADV
   image and check for one skip without another transfer. With a spare and
   known-good recovery path, test interrupted transfer, early boot reset
   and an unavailable node. Compare running versions and pairing after each.
   Then retry a partial four-node update. See [Espressif rollback behavior](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32c5/api-reference/system/ota.html).
2. **Check responsiveness and memory.** Compare two one-minute samples on
   a quiet settings page and then an animated page. Try key bursts, sleep,
   pickup wake and repeated canvas release/restore. Look for stuck modifiers,
   stale pixels, lost keys or a shrinking largest block. Use identical
   power, brightness and page timing for a USB current-meter comparison.
3. **Check shared storage.** The [LoRa-1262 cap](https://docs.m5stack.com/en/cap/Cap_LoRa-1262)
   and SD share G14, G40 and G39, with G5 and G12 as their respective chip
   selects. Keep other selects inactive while initializing SD, per
   [Espressif's shared SPI guidance](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32s3/api-reference/peripherals/sdspi_share.html).
   Compare peak flush time and read-back errors on two known-good cards with
   expendable data. Keep the 4 MHz ceiling and slower fallbacks until wiring
   and signal quality are verified. Do not trade durability for a faster
   benchmark by disabling flushes.
4. **Check supply under load.** Measure voltage at the farthest C5 during
   startup, SD writes and OTA. Compare one node and four, powered from the
   same source, and check reset reasons on both ends before changing power
   settings. A USB input meter alone cannot see short dips at each node.

Run `bash tests/run-hardware.sh` for the simulated display, keypad and boot
decisions and trip recovery tests. Run `python tools/build.py` for the
real image and layout checks.
Neither command needs a connected board.
