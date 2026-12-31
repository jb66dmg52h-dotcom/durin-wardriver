# C5 updates after assembly

Each C5 must receive the OTA bootstrap once over USB **before its USB-C port becomes
inaccessible**. The bootstrap keeps the existing NVS pairing region at `0x9000`, adds
two OTA slots and rollback metadata, and installs a factory recovery image.

For PlatformIO USB uploads, the `factory_upload.py` post-build hook pins the
application address to `0x20000`. Do not remove that override: PlatformIO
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

For later updates, install the newly built ADV application on the Cardputer.
The build has already embedded the matching C5 `firmware.bin`. The updater
uses that embedded image and ignores SD card copies. Open **Nodes** and
press `U` on the ADV. DURIN stops capture and updates each paired node
sequentially over encrypted, application-authenticated ESP-NOW. The screen
shows the active node and byte progress.

The node writes only to its inactive slot, acknowledges the next committed offset,
checks the complete SHA-256 and ESP application image, then switches boot slots. A
bad or interrupted transfer keeps the current firmware. A new image must remain up
for ten seconds before it is marked valid; an early boot failure rolls back.

The protocol and both targets compile, but the complete radio update still requires
a powered ADV+C5 bench test before the nodes are enclosed.
