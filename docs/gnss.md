# ADV GNSS

Press 3 for the live GNSS page. The driver reads the Cap LoRa-1262 receiver on
UART1 RX GPIO15 at 115200 8N1, matching the [M5Stack manufacturer example](https://docs.m5stack.com/en/arduino/projects/cap/cap_lora868)
and [cap pin map](https://docs.m5stack.com/en/cap/Cap_LoRa-1262). TX is not routed;
no receiver configuration commands or LoRa transmissions are issued.

Checksummed GGA sentences provide latitude, longitude, fix quality, satellites,
UTC time of day, altitude in metres and HDOP. Any talker prefix is supported.
The receiver's UTC date is not yet parsed. Position is accepted only for quality
1–5; dead-reckoning/manual/simulated fixes are rejected. HDOP is dimensionless,
not measured accuracy in metres. Altitude and HDOP can independently be unavailable.

The display distinguishes UART error, no receiver bytes, searching, fresh fix,
and stale fix. A valid fix expires after three seconds without a new valid GGA.
A checksummed GGA reporting no fix or malformed coordinates immediately revokes
the position. Coordinates are shown only while fresh. UART errors clear fix and
partial-line state. Empty NMEA fields remain empty, invalid checksums never update
a fix, line buffers and per-iteration reads are bounded, and GNSS runs while scan
collection is paused so satellite acquisition can continue.

The Session page also reports GPS FIX or WAIT. Serial diagnostics contain byte,
sentence and error counts, fix status and satellite count, but no coordinates or
raw NMEA. The [SD writer](storage.md) now takes a snapshot of the current fix at
each local beacon observation, and saves it only when fresh at capture time.
Positions are not yet shared with nodes; node batches remain diagnostic telemetry.

Run `bash tests/run-ui.sh` for sanitizer-enabled checksum, coordinate range,
empty-field, UART fragmentation, overflow, no-fix and stale-fix tests, plus the
existing keyboard/scanning tests. The desktop GNSS preview uses explicitly
synthetic fixtures and is not evidence of satellite reception.

Hardware validation: ADV flash hashes verified; receiver reported fresh fixes
with 22 satellites and zero parser errors while solo Wi-Fi scanning continued.
Keyboard initialization and physical page navigation were also observed.
