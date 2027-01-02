# Cardputer ADV 1.2.1 and C5 nodes

[1.2.1 guide](../../docs/adv-120.md) · [Install 1.2.1](../../docs/releases.md) · [First-time pairing](../../docs/build-and-provision.md)

Use the [offline installer](../../docs/installer.md) or the ADV ZIP from
[the 1.2.1 release](https://github.com/n30nex/durin-wardriver/releases/tag/v1.2.1). Working C5 0.4.2 nodes can stay
in place. Back up the card and board before updating.

## Operation

On 1.2.1, **RESTART REVIEW** appears for an interrupted trip, a problematic
stored summary, an unresolved settings recovery or a detected fault reset.
Use **8** to review totals, **T** for a storage check or **1** to dismiss.
The ADV stays stopped until you deliberately start a new trip.

**Shift+L** locks Home, including G0. Release Shift and press the same
combination to unlock. The lock clears on restart. In **6 Settings**,
**DISPLAY** cycles Day, Dim and Night. Night keeps the totals visible
without animation. Dim and Night suspend RGB. Day restores the LED choice.
Use **CONFIG** for a settings backup and **Shift+Enter** to restore. On
**FORGET**, review the affected SD files and use **Shift+Enter** only
to confirm removal of sign-in details and the backup. Read the
[settings recovery notes](../../docs/storage.md#settings-recovery).

On **1 Home**, the large counter is the current trip while recording.
After a clean stop, review the result on **8**. Home shows **STOPPED**
with zeroes for the next trip. A save problem keeps **LAST** totals and
the warning visible. A successful **R** from Trip Stats or Home resets the
live dashboard, per-peer totals and USB trip counters together. It preserves
the earlier trip in history. A failed storage check leaves the totals alone.
**INCL NODE AP** is part of the AP total. The other column shows the
other mode, logged MeshCore messages, local duplicates, total CSV rows,
GPS coverage and CSVs with confirmed rows. The cluster CSV counts once
even when the first node write finishes after Stop. Mesh logs are separate. The moving line pulses on increases
in the CSV total. It stays still during write warnings or when the
buffered display is unavailable. Counts remain exact. On Home, **GPS ROWS** measures
position coverage across all saved CSV rows. **GPS FIX** shows the current
status. **PAIRED** shows configured boards while the link is idle.
**2 Nodes** shows each peer's link and confirmed trip rows. **Enter** shows
reports and transport counters. See [AUX and LOST](../../docs/node-ota.md#what-aux-and-lost-mean)
for the optional fifth peer. C5 remains at 0.4.2.

The ADV boots stopped and shows the existing SD mount result, paired or
online nodes, GPS, power and any recent trip warning. Press **1** to
close that panel. Press **T** on the dashboard to check the SD card,
journal and node storage, or send `!CHECK` over USB. **R** repeats the test
and starts on success. R works before GNSS lock. Position-dependent rows
still require a fresh fix. See the [0.49 field guide](../../docs/adv-049.md).
Passive Wi-Fi channels 1–11; M switches to passive
BLE. AP and BLE capture are exclusive. CSVs are WiGLE 1.6 with 14 columns, under
/wardrive; records deduplicate per file, rolling at 6,144 rows. Accuracy is blank
because HDOP is not a distance. Uploads never automatically delete local CSVs.
While AP recording is active, a provisioned ADV checks channel 6 for three
seconds every 30 seconds. An authenticated paired node keeps cluster mode active;
otherwise the ADV immediately resumes solo scanning. Unknown nodes cannot join.
The **C** key toggles the cluster link. Turning it off disables auto-detect
until you re-enable it or reboot. Opening Nodes only changes pages.
See the [cluster health guide](../../docs/adv-050.md) for inventory and
per-node diagnostics.

The Cap LoRa-1262 runs a bare native MeshCore client on the current recommended
USA/Canada narrow preset: 910.525 MHz, SF7, 62.5 kHz, CR 4/5, private sync word.
It receives/decrypts the standard Public channel and can send keyboard-composed
Public messages at 17 dBm. Durin intentionally has no MeshCore Bluetooth phone
interface, private-message/contact UI, or repeater forwarding. Its generated
MeshCore identity persists in NVS and GNSS UTC corrects message timestamps. The
SX1262 and microSD share SPI pins, so all radio/SD transactions remain serialized
in the main loop with separate chip selects. The cap's PI4IOE5V6408 P0 antenna
switch is enabled at boot.

MeshCore receive starts and stops with the dashboard's AP/BLE Start/Stop control.
Every CRC-valid MeshCore packet received while capture is running increments RX.
WDGWars can use only node ADVERTs
that include a full public key, a recognized role, and a valid claimed position;
those increment the separate WDG counter. All decoded adverts are stored under
`/wardrive/MESH_###.MCL`, so every WDG-eligible sighting received during a scan
is retained. Messages, ACKs, requests, and group traffic
still count as RX but are not stored because they cannot form a WDG node record.
Each row retains the full raw packet, full public key, node role/name and claimed
position, route hops, RSSI/SNR, and the ADV's observation time/position. These
files appear in the Files screen and serial dump. Upload All sends pending WiGLE
CSV files and converts eligible MCL rows into signed `meshcore_nodes` batches in
the same Wi-Fi session. Each upload first saves a verified `.WDG` intent.
The files and their receipts remain on the card by default. Selecting Upload on an
individual MCL file uses that same signed path. The Nodes screen shows paired
C5 health. The MeshCore screen shows radio activity.

Use 1 for Home, 2 for Nodes, 3 for GPS, 4 for Files, 5 for WDG,
6 for settings, 7 for MeshCore and 8 for trip stats. Tab opens the next page. The MeshCore page shows radio RX, public-message and TX
totals plus the three latest Public messages with direction, hops and age. Press
Enter to compose, use the normal keyboard and Shift, Enter to queue the message,
Backspace to edit, or backtick to cancel. Mesh radio receive/transmit follows the
wardrive Start/Stop state; start a scan before sending. Incoming Public messages
play a short speaker beep; outgoing messages do not.
On the dashboard use T to check, R to start, S to stop and P or Space to
toggle. M and C remain mode shortcuts.
The dashboard top bar shows a smoothed battery estimate from the ADV's GPIO10
ADC and 2:1 divider. Empty/full calibration defaults are 3.30/4.10 V in config.h.
On **8 Trip Stats**, **GPS ROWS** gives the exact count alongside the
other trip totals, with coverage shown next to the timer and distance.
Press **S** to stop and wait for **FINISHING** to
clear. Use **;** or **,** for older summaries and **.** or **/** for newer
ones. **Enter** returns home. For support, see the optional
[USB diagnostics](../../docs/adv-054.md).

The last four saved trips are kept on the SD card. The ADV saves totals
at start, about every 30 seconds when storage is available, and after
pending node writes finish at stop. **INTERRUPTED** marks a recovered
checkpoint. **SAVED** requires a verified final summary and clear write
and history flags. **PARTIALLY SAVED** and **SAVE FAILED** flag a log
or summary failure with or without successful row writes respectively.
If the summary is unconfirmed, copy the totals before restarting. A
**CHECK HISTORY** warning can relate to an older archive entry.
[USB reports](../../docs/adv-052.md#copy-totals-over-usb) keep their original
field names. Each local CSV append checks its starting offset, write,
sync, close, final length and exact appended bytes. The ADV reopens local
CSV and MeshCore logs to check final size again on close. Any ambiguous
local CSV write freezes the file until Stop. There is no blind retry.
File or media damage after verification remains possible.

In **6 Settings**, toggle **TRIP BEEP** with **Enter**. It defaults off
and replaces the immediate disconnect sound. It uses `/trip_beep.txt`
and is included in configuration backups. A backup without this field
preserves the current setting. With sound enabled, storage faults may
chirp immediately. Low battery requires 10 seconds at or below 15%.
A drop in the online count must last 10 seconds after an 8-second stable
count. Each warning sounds at most once per trip. MeshCore and Axon
sounds use their existing controls.

On **4 Files**, use **;** or **,** for the previous item and **.** or
**/** for the next. **U**, then **Enter**, uploads one file. **D**, then
**Shift+Enter**, removes one file even if unsent. **Shift+D** previews
[verified cleanup](../../docs/storage.md#cleanup-in-12) on 1.2.1. **Enter**
removes the batch. **Backspace** cancels the prompt. On 1.1 the same
shortcut opens Delete All. **E** flushes and unmounts. Always eject
before removing the card.

While stopped, press **H** to open the selected file's history. **V** checks
an eligible held CSV online. **S** cancels the check. Press **H** to go back.

C enables encrypted ESP-NOW using the existing cluster/lab_v1 NVS pairing.
Without pairing it stays solo. ADV listens on home channel 6 in cluster mode;
nodes sweep channels 1,6,11,36. Use the updated firmware/node-c5 firmware for
actual observations; old nodes only report diagnostic counters. Switching to BLE
or uploading disables cluster mode; re-enable C afterward.

Node batches carry up to three AP observations, authenticated by the existing
HMAC/session protocol in addition to ESP-NOW encryption. Bounded queues, retries,
and duplicate suppression are retained. ACK means received, not SD-durable.
Node timestamps are mapped to ADV monotonic time from SYNC; a small GNSS history
selects an estimated position within one second. Records older than five seconds
or without a suitable fix are skipped. Nodes must travel alongside the ADV;
this does not provide geographically separate nodes with their own GNSS.
The privacy bit alone cannot distinguish WPA variants, so protected node APs
are truthfully marked UNKNOWN. Node BLE collection is not implemented.

## Upload configuration

Put these plaintext files at the SD root, one value per file:
wifi_ssid.txt, wifi_password.txt, wdg_api_key.txt.
They are intentionally not supplied. Formatting erases them too.
Keep the card private; these are not encrypted.

Page 6 edits the Wi-Fi name and password directly with the ADV keyboard. Use
the arrows to select, Enter to edit/save, Shift for uppercase or symbols, and
backtick to cancel. Passwords remain masked. The same page selects Neon, Amber,
or Matrix colors; Status, Off, or Rainbow for the built-in StampS3 RGB LED; and
an Off, 30-second, one-minute, or five-minute screen saver. The screen saver
only turns off the display and does not stop scanning or logging. These choices
are saved as small verified files at the SD root. The WDG API key remains USB
provisioned so it is not exposed in the on-screen editor.

Wi-Fi credentials and the WDG key can also be provisioned over USB serial without compiling them into the
firmware. Send newline-terminated `!SET_SSID=...`, `!SET_PASSWORD=...`, and
`!SET_WDG_KEY=...` commands. Responses report only the field name and saved
length, never the value. The files are written through a verified temporary
file before replacement.

### Reading WDG file results

Opening **5 WDG** only displays status. **U** or **Enter** processes up to
96 pending files per pass. Retained files with receipts do not use these
slots. **More files remain** indicates another pass is available. Capture
stays stopped until the next start.

The screen separates file results from row counts. WDG may return imported,
captured, duplicate and rejected row totals. A **?** means that field was
absent. Counts can be partial, including successful batches before another
batch failed. Check your WDG account for points.

When **Queued at WDG**, **Review needed** or **Files on hold** appears,
check **4 Files → H** for the selected file's receipt before retrying.
The table below uses the short receipt and status codes.

An immediate success requires HTTP 200 or 201 and a complete JSON object
with top-level `ok: true` or `success: true`, no pending job and no
contradictory flags. A duplicate requires an explicit
`duplicate_upload` code or flag with HTTP 409. Unknown, incomplete or
oversized replies (over 8 KiB) do not mark files as sent. Check your
[upload history](https://wdgwars.pl/changelog) before resubmitting.

| Result | Meaning |
| --- | --- |
| SENT | The service acknowledged the file. For MCL, at least one batch was new and the others were acknowledged or already known. |
| DUP | The service reported a duplicate file or all its batches were duplicates. |
| SKIP | No eligible MCL records were found. No upload was made. |
| QUEUED | Processing is deferred. The hold survives a restart. Check WDG before retrying. |
| LEGACY / CHANGED | Old receipt or different local contents. Check the original and WDG history. |
| UNCHECKED | Verification deferred while recording. Pause and reopen Files. |
| REVIEW | An upload started without a conclusive reply. Check history before any retry. |
| REVIEW FILES | At least one file has been held for review. |
| SERVER BUSY | The service asked the client to slow down. The pass stopped. Wait before trying again. |
| CHECK SD | A path or receipt could not be safely processed. Keep the original and compare the file with your WDG history before changing any marker. |
| FAILED | The file did not get a confirmed result. Check the device status and WDG history before retrying. |

The ADV reads `.CSV.WDG` and `.MCL.WDG` markers back and verifies the
source SHA-256 before trusting a receipt. Connection failures before the
first POST can retry. A lost reply, rate limit or rejection after POST
leaves a hold. Keep both files. A history check sends no observations and
never deletes the source. A single reply cannot confirm a multi-batch MCL.
See [history and recovery](../../docs/adv-051.md) for older cards, uncertain
outcomes and verification requirements.

The HTTPS client verifies the hostname and trust chain using an embedded
128-root bundle generated from this Mac's public CA store. It needs network
time for certificate validity checks. There is no insecure TLS fallback.
No live upload was authorized as part of the flash test.

## Build / flash safety

Run `pio run` in this folder with PlatformIO Core 6.1.19. The
[clean checkout instructions](../../docs/build-and-provision.md) include
installation and an offline verification command. The build creates the
C5 application from the sibling project, stages it under `.pio/` and checks
that the ADV image contains it. Both projects include their partition CSVs.
No manual binary copy is needed.

Pinned platform 55.03.39, Arduino 3.3.9, GFX 1.6.7, TinyGPSPlus 1.1.0,
NeoPixel 1.12.3, RadioLib 7.7.1, and MeshCore commit `81dbae5`.
ESP32-S3, 8 MB flash, no PSRAM requirement. The MeshCore Bluetooth companion
stack is not compiled or instantiated.
For initial C5 installation, see [node bootstrap](../../docs/node-ota.md).

Use the separate bootloader at 0x0, partition table at 0x8000, application at
0x10000. NVS remains at 0x9000, length 0x6000. The upload hook removes Arduino's
default 0xe000 boot_app0 write because that overlaps NVS. NEVER flash a merged
factory image or erase the chip when preserving pairing: its padding can
overwrite NVS even without boot_app0. C6 binaries must never be flashed to ADV.
For initial pairing, the existing native master/node USB provisioning console
remains the provisioning path; then flash this master without touching NVS.

## Maintenance / destructive format

Stop first. **2 Nodes → I** requests read-only inventory. **U** prompts
for [one selected OTA update](../../docs/node-ota.md). **A** prompts for
the entire base group. Each transfer needs confirmation on the ADV.
Use `!NODE_INFO` for inventory and `!NODE_STATUS` for the latest result.
A raw serial R reboots to remount SD and is refused while recording or
while node writes are pending.
Send `!HW` over USB at 115200 with a newline for [hardware counters](../../docs/hardware-performance.md).
It leaves the active screen alone.

USB at 115200 accepts newline-terminated !STATUS, !PAUSE, !RUN, !EJECT,
!AP, !BT, !NODES. The exact command !FORMAT_SD erases the ADV's inserted
SD card as FAT32, then remounts and verifies a 4 KiB write/read. It works on
an unmountable FAT volume through an explicit recovery format. It is never
called at boot or by a normal remount. Formatting leaves capture paused.
An interrupted format may require another explicit format. This is not a secure
erase and does not make old data forensically unrecoverable.

## Verification / limits

Run bash tests/run.sh, bash tests/run-node-observations.sh, and
bash tests/run-ui.sh from the repository root. Also run `bash tests/run-hardware.sh`
for the ADV node manager, boot, writer, display and keypad. Protocol tests cover HMAC
tampering, replay, challenge/session changes and lossy receipt simulations.
The observation codec and malformed-beacon parser have 100,000 fuzz cases.

The WDG host tests use C++17, pkg-config and the cJSON and OpenSSL development packages.
Run `bash tests/run-wdg.sh` from the root. The board uses the SDK copy of
cJSON. Run `python3 tests/test_private_files.py` to check the SD ignore rules.
Neither check needs a board, a live account or any collected observations.

The handoff uses compact 32-bit address hashes for deduplication, so rare hash
collisions may suppress records. Storage browser shows at most 64 files and the
upload queue 96 pending files per pass. Capture is best effort, not a lossless survey.
MeshCore advert signatures are retained in the raw MCL packet but not yet
cryptographically verified on-device. Physical screen/keyboard interaction,
LoRa reception, multi-node RF behavior and live HTTPS upload require bench
verification beyond compilation and host tests.

Hardware reference: https://docs.m5stack.com/en/core/Cardputer-Adv
GNSS reference: https://docs.m5stack.com/en/cap/Cap_LoRa-1262
MeshCore packet reference: https://github.com/meshcore-dev/MeshCore/blob/main/docs/packet_format.md
MeshCore payload reference: https://github.com/meshcore-dev/MeshCore/blob/main/docs/payloads.md
