# SD storage

## Cardputer ADV application

The ADV uses `/wardrive` for logs and [WDG receipts](adv-051.md).
[ADV 0.52](adv-052.md) also keeps up to four pairs of 64-byte trip
summary files on the card root. These contain aggregate totals, an
ordering number and a checksum. The ADV verifies each new copy before
using it. Recovery reads the most recent valid copy and leaves the
device stopped. A damaged or missing checkpoint can lose recent totals.

## CSV save checks in 1.2

In 1.2.1 the ADV shares one SD worker between five peer slots and one
local block. The controls hand off up to eight rows in 1,280 bytes at a
time. When full, the loop leaves the next result in place until the
worker returns. The first block creates the file exclusively and includes
both headers. Each block starts at the last confirmed length. The worker
checks the write, sync and close, reopens the CSV and compares every new
byte. The ADV counts only confirmed rows. A failed check freezes that
local file under its original name. Never append to an uncertain tail.

The node journal still syncs the intent, CSV and receipt separately. The
worker reads the journal from disk on each active request. When it matches
the exact intent just completed, the worker skips the redundant check of
the preceding receipt. It still reads the incoming peer's receipt. Stop
waits for both paths before finalizing the trip. The trip archive and CSV
formats are unchanged.

On **WRITE ALERT**, photograph the lower line before rebooting. Press **S**
and leave power connected through **FINISHING**. Check **8** for the first
failure during that boot. **INTERRUPTED** shows a recovered checkpoint
that may omit later writes. A saved checkpoint carries only the error flag.
Use **4 Files → E** and wait for **SAFE TO REMOVE SD**. Back up the whole
card with receipts. Count data records after the two header lines in each
local and cluster CSV for that trip. **NODE AP** is included in **AP ROWS**.
Each CSV contributes to **FILES** once it has a confirmed row. Mesh logs
are separate. A successful readback checks the file at that moment.

## Copy one trip into RCR Drive

ADV 1.1 through 1.2.1 use the same WiGLE 1.6 CSV format. Use an RCR Drive build
with multi-file import. Choosing **Cardputer ADV + C5** in the app leaves
Start and Stop on the ADV. No live phone link or node update is required.

1. While parked, press **S** and wait for **FINISHING** to clear. Check
   **8 Trip Stats** and note **CSV ROWS**. **AP ROWS** already includes
   **NODE AP**. In **4 Files**, select each file and press **H** to
   review its WDG history. Press **H** again to return.
2. Press **E** in Files. Wait for **SAFE TO REMOVE SD**, then back up the
   card privately. Copy the trip's CSVs from `/wardrive` without editing them.
   Keep both header lines in each file.
3. In RCR, open **Drives → Import CSV**. Select **one trip**.
   Include all its local segments and the cluster file if present in the
   same selection. Check the time range inside the files when in doubt.
   The filenames alone cannot identify a trip.
   Grouping all parts lets RCR apply opt-outs across the whole selection.
4. Review the result on the phone. Compare the ADV total with the sum
   of data rows across the originals. Unique counts can be smaller due to
   repeats, missing GPS or time, invalid rows and privacy exclusions.

| Example from the card | Contents |
| --- | --- |
| `AP000026.CSV` | Local Wi-Fi rows with type `WIFI` |
| `CL0000000a.CSV` | Wi-Fi rows saved by the cluster writer, also `WIFI` |
| `BT000003.CSV` | Bluetooth rows with type `BLE` |
| `WD_001.CSV` | Original local filename. Check for a failed write, interrupted trip or rename issue before including a copy. |

If a file is incomplete, the totals disagree or the whole trip exceeds
the app's import limits, keep the originals together for review. Avoid
splitting the trip into separate submissions. Leave Mesh logs, settings,
journals, summaries and receipts out of the file picker.

**Choose one uploader per trip.** A CSV does not carry its WDG receipt.
RCR cannot tell from the file that the ADV already sent it. Keep
**QUEUED**, **REVIEW**, **SENT** and **DUP** trips local in RCR.
If a receipt is missing or the status is unclear, check
[WDG history](adv-051.md) first. Removing names still leaves addresses,
times and locations in a CSV. Keep it private.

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
