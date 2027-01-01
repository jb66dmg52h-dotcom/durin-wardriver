# SD storage

## Cardputer ADV application

The ADV uses `/wardrive` for logs and [WDG receipts](adv-051.md).
[ADV 0.52](adv-052.md) also keeps up to four pairs of 64-byte trip
summary files on the card root. These contain aggregate totals, an
ordering number and a checksum. The ADV verifies each new copy before
using it. Recovery reads the most recent valid copy and leaves the
device stopped. A damaged or missing checkpoint can lose recent totals.

**Delete All** on the Files screen leaves these summaries in place.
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
