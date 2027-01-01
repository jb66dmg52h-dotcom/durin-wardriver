# Updating a paired C5 cluster

## Routine updates over the air

If you already use Durin OTA, install **only** `durin-cardputer-adv.zip`
from the [release](releases.md) on the ADV. Leave the C5s assembled. The
matching application is embedded in the ADV. No SD file or C5 USB flash
is needed. ADV 0.50 through [0.53](adv-053.md) use C5 0.4.2 and
can update earlier Durin OTA builds. If your C5s already run 0.4.2,
leave them in place. The 0.53 viewer works with ADV 0.52 reports
without an ADV update. The optional auxiliary node 5 is always excluded.

1. Stop with **S**. Use steady power on every board. Open **2 Nodes**.
   Press **I** for [read-only inventory](adv-050.md). Select one accessible
   C5 with **;** or **.**, press **U** and verify the ID and bundled version.
   **Enter** confirms. **Back** cancels. After validating one C5, use **A**
   for a separate all-base-nodes prompt if desired. A low or unknown
   battery reading is a warning. Connect power before confirming.
2. **Checking** waits for a fresh reply. A node running the identical,
   validated build is counted as verified and skipped. A legacy C5 using
   Durin's original OTA protocol receives the new application normally.
3. **Updating** shows the transfer. A full bar means all bytes were sent.
   Keep power connected through **Verifying**, including the reboot and
   ten-second startup check. The ADV allows 35 seconds for a validated reply.
4. Wait for **VERIFIED**. For example, `4/4 VERIFIED  3 SKIPPED` means all
   four are current and only one needed a write. Recording stays paused.

| Result | What to do |
| --- | --- |
| Boot unconfirmed (E254) | The ADV could not confirm the build. Allow startup to finish, check power and repeat **I** before deciding to retry **U**. A missing reply alone does not prove a rollback. |
| Update failed (E128) | Check the paired node's power and availability. Initial contact times out after 30 seconds. A transfer can also time out. |
| E129–E132 | Partition, flash write, offset or file checksum error. Check the build and installed layout before retrying. |
| E133 | The node rejected the image or came back with a different validated build. Check the update and boot logs before retrying. |

The summary shows the first error. Inspect individual node rows and the
ADV's USB log for other failures. **U** retries the selected node. **A** checks all base nodes. Reuse the same ADV binary for a retry. A separate compile can change
the build identifier even with the same version label.

## What the checks mean

The existing paired ESP-NOW transfer still checks offsets, the complete
application SHA-256 and the ESP image before selecting the inactive slot.
A failed transfer leaves the previous boot selection in place. With the
Durin rollback-enabled bootloader, an early reset while the new image is
pending causes a rollback on the next boot. Keep a known-good recovery
image. See [Espressif's OTA states](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32c5/api-reference/system/ota.html).

The optional `CL_CAP_BOOT_REPORT` flag in HELLO advertises support.
A normal update requests a report in SYNC only from its current target.
A 33-byte OTA_STATUS echoes that SYNC sequence and carries one state byte
and the 32-byte [ELF build ID](https://github.com/espressif/esp-idf/blob/v5.5.4/components/esp_app_format/include/esp_app_desc.h).
This identifies the compiled application. It complements the full transfer
digest. Standard five-byte transfer acknowledgements are unchanged.
After a transfer, verification requires a different boot ID, a matching
session and build ID, and a valid running image. A matching factory image
also qualifies. A peer that advertises reports but stays silent is left
alone. An ADV that predates support for boot reports never requests them.

C5 0.4.2 also advertises `CL_CAP_BOOT_INFO`. When requested, its 78-byte
response extends the same 33-byte prefix with a zero-padded 32-byte
version, uptime in seconds, current and minimum free heap in bytes and one
reset reason byte. The three counters use little-endian 32-bit integers.
ADV 0.49 still receives the original boot report. The read-only inventory
sets `CL_SYNC_INFO_ONLY` and both report flags only for capable nodes.
The C5 consumes the challenge without starting or extending a session.
Earlier nodes receive no inventory SYNC and appear as LEGACY. Only a
fresh, matching, validated report can establish MATCH.

The update path accepts a partial-image offset at BEGIN. Each DATA reply
must acknowledge precisely the end of the last chunk. An inconsistent
offset stops that transfer with E131. A retry with the same ADV image
can resume a compatible transfer while the C5 still has it open.

## Initial C5 USB setup or recovery

Only use the following steps for boards that need the Durin OTA layout
or intentional recovery. The USB package resets boot selection to factory.
OTA updates cannot replace a bootloader or change a partition table.

Install the bootstrap on new C5s while the USB port is accessible. The bootstrap keeps the existing NVS pairing region at `0x9000`, adds
two OTA slots and rollback metadata, and installs a factory recovery image.

For PlatformIO USB uploads, the `factory_upload.py` post-build hook pins the
application address to `0x20000`. Do not remove that override. PlatformIO
otherwise selects OTA slot 0 at `0x220000` while initial OTA metadata is blank,
leaving a new node without a bootable factory application.

Follow the [build guide](build-and-provision.md). For the initial USB
bootstrap, use the four separate files in
`firmware/node-c5/.pio/build/seeed_xiao_esp32c5/`. Verify the device, its
flash size and NVS layout before writing. A full erase or padded merged image
can destroy pairing data. For a fresh node, run this command from the C5
output directory with esptool 5 installed.

```sh
python -m esptool --chip esp32c5 --port PORT --baud 460800 \
  --before default-reset --after hard-reset write-flash \
  --flash-mode dio --flash-freq 80m --flash-size 8MB \
  0x2000 bootloader.bin 0x8000 partitions.bin \
  0xf000 ota_data_initial.bin 0x20000 firmware.bin
```

See the [hardware checks](hardware-performance.md) for the bench procedure.
Host tests and firmware builds cannot verify a live reboot or rollback.
