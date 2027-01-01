# SD storage

## Cardputer ADV application

The ADV uses `/wardrive` for logs and [WDG receipts](adv-051.md).
[ADV 0.52](adv-052.md) also keeps up to four pairs of 64-byte trip
summary files on the card root. These contain aggregate totals, an
ordering number and a checksum. The ADV verifies each new copy before
using it. Recovery reads the most recent valid copy and leaves the
device stopped. A damaged or missing checkpoint can lose recent totals.

## CSV save checks in 1.2

A local CSV is created exclusively. A new row is written at the last
confirmed end of the file. The ADV checks the write, sync and close
results. It then opens the file afresh, verifies its length and compares
the appended bytes. A failed check stops additional local appends to
that file. The ADV keeps its original name and flags the trip. After
Stop, **8** can show the failing stage during the same boot. A saved
summary preserves the warning across a restart.

The separate node journal already checks completion before counting a
saved row. The first successful row in a local or cluster CSV adds one
to **FILES**. Check all CSVs belonging to the same trip, excluding two
headers in each. Verification is a point-in-time filesystem check.
Back up the card if any warning appears.

## Cleanup in 1.2

Uploads leave the files and receipts on the card. To reclaim space on
**ADV 1.2**, use **4 Files → Shift+D** while stopped. Wait for indexing to finish.
The firmware finishes any pending journal recovery first. It then checks
one file at a time under `/wardrive`. The preview is limited to 96 eligible
logs or fewer if memory is tight. Browse the names before pressing **Enter**.
The displayed size is the total log size in KiB, excluding receipts and
filesystem overhead. **Backspace** cancels the preview or stops further
removals. Already removed files stay removed. Repeat for another batch.

- A CSV needs a file-bound, matching sent or duplicate receipt. WDG3 must
  have a valid final outcome or verified history result. A shared legacy
  marker blocks both files with that stem.
- An MCL needs a complete WDG3 journal. Every row must parse, the import
  or duplicate count must cover all rows and the batch count must match.
  Missing counts, mixed outcomes and legacy MCL receipts keep the file.
- The ADV rechecks both files against the preview immediately before removal.
  A changed file stays. It removes the log before its private receipt and
  stops on an actual removal error. **Receipts left** means the log was
  removed but a receipt still needs inspection. Back up the card first.
- Pending, queued, conflicted, rejected, incomplete, malformed and unverified
  evidence never qualifies for the batch. Local receipts cannot prove a score.
- **D** reviews one file. **Shift+Enter** intentionally discards it even if
  it was never uploaded. That file is rechecked against the preview. This
  action and batch cleanup leave trip summaries intact.

Older builds through 1.1 use **Shift+D** for **Delete All**. Check the
version before using a shortcut.

## Settings recovery

Settings live in small root files. For each edit the ADV writes and rereads
a staged copy, retains the previous value under `.bak`, installs and checks
the replacement, then removes the backup to commit the change. On mount
a valid backup takes precedence over a replacement whose commit was
interrupted. A lone temporary file is never trusted. Re-enter the setting
or check the card. Unresolved settings can open **RESTART REVIEW**.

Each file is handled separately. Back up the card before recovery. A damaged
filesystem or an interrupted group restore can still require manual work.
**CONFIG** saves `/ADV_CFG.TXT` including the SSID and display preference.
It excludes passwords and WDG keys. **FORGET** includes that backup and
the temporary and recovery copies of each sign-in file. It cannot securely
erase flash. See [the 1.2 guide](adv-120.md) for the exact controls.

Before sharing a card, check the root for the summary pairs and for
private settings. Removing a summary does not remove logs or settings.
See [trip history and safe removal](adv-052.md#how-recovery-works).

## Original native-IDF master

The ADV slot uses SPI3: CS12, MOSI14, CLK40, MISO39, 10 MHz. The display uses
SPI2. The LoRa cap shares the SD wires but its CS5 stays high and reset3 stays low.
The firmware mounts FAT media with formatting disabled. This build's FatFs has
exFAT disabled: a mount failure must not be interpreted as permission to format.

Each boot creates a new `/SCAN/XXXXXXXX.CSV` with an eight-hex-digit basename.
Creation uses O_EXCL; existing files are never overwritten or deleted. Files
rotate at roughly 8 MiB. Logging stops at less than 16 MiB free, checked every
ten seconds and at rotation. Mount/write failures stop logging until reboot.

Press 4 for Storage. It shows state, free MiB, successfully synced rows, queue
depth, drops, current filename and no-fix rows. Press E **on that page** to stop
enqueueing, drain the queue, flush, close and unmount. Wait for SAFE TO REMOVE SD
before removal. Reinsert and reboot to start another file. P/S stop local capture;
already queued rows still drain, and GNSS reception continues. R resumes capture.

The Wi-Fi callback makes a fixed-size copy into a 128-record queue without waiting
for SD. A separate writer flushes/requests fsync once per second or 64 records.
SAVED advances only after successful fflush/fsync, not after queue acceptance.
No-card, queue-overflow and write-failure losses are counted. A header write/read
comparison verifies a newly created file. Logs print status and filenames, not
BSSIDs, raw NMEA or coordinates.

CSV schema 1 stores one row per locally captured beacon (including repeats):
monotonic microseconds since boot, BSSID, receive channel, RSSI, fix validity,
fix receipt age in milliseconds, latitude, longitude, optional altitude/HDOP,
satellites and the fix's UTC time of day. The GNSS snapshot is copied at capture,
not looked up later during disk writing. A fix must predate capture by no more
than three seconds. Invalid/stale/missing fixes produce empty position fields;
these rows remain local. UTC date is not implemented, and filesystem timestamps
are not reliable observation timestamps. HDOP is not accuracy in metres.

This is a native local CSV, **not a WiGLE/WDGWars export**. SSID/security fields,
BLE, destination formatting, node observation storage, journal recovery and
durable node ACKs are not implemented. Node diagnostic ACKs remain volatile.
The RAM AP counter is capped at 256, but this disk stream does not have that cap.

Successful fsync is not proof of power-cut durability: the card may buffer writes,
FAT can be damaged by sudden removal, and the queue can hold unsaved records.
No destructive power-cut or full-card test has been performed. Use E before
removing the card. Check `tests/test_observation.c` for CSV field consistency,
stale/future-fix exclusion and bounded formatting tests.

## Bench evidence

The build and sanitizer tests passed, and the ADV flash hashes verified. The
inserted card mounted with 8175 MiB free. Session `719F3301.CSV` passed the header
write/read check and reached 428 synced rows with GNSS valid; 26 captures were
missed during initial mount, with no subsequent increase in drops during the
observation window. A subsequent boot opened `4E92F2D8.CSV` and reached 361 synced
rows, with five initial-mount drops and no-fix count zero. No existing file was
opened for truncation and no format operation was attempted. Physical E-key
flush/eject confirmation is still pending. Avoid restarting/monitor reconnections
while logging; use the on-device eject control first.
