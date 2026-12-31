# C5 updates after assembly

Each C5 must receive the OTA bootstrap once over USB **before its USB-C port becomes
inaccessible**. The bootstrap keeps the existing NVS pairing region at `0x9000`, adds
two OTA slots and rollback metadata, and installs a factory recovery image.

For PlatformIO USB uploads, the `factory_upload.py` post-build hook pins the
application address to `0x20000`. Do not remove that override: PlatformIO
otherwise selects OTA slot 0 at `0x220000` while initial OTA metadata is blank,
leaving a new node without a bootable factory application.

Flash the four files in `artifacts/node-c5-ota/` at the offsets in `flash_args`.
Do not erase the chip first and do not use a padded merged image; either action would
erase the node's pairing data. With esptool installed, the equivalent command is:

```sh
python -m esptool --chip esp32c5 --port PORT --baud 460800 \
  --before default-reset --after hard-reset write-flash \
  --flash-mode dio --flash-freq 80m --flash-size 8MB \
  0x2000 bootloader.bin 0x8000 partitions.bin \
  0xf000 ota_data_initial.bin 0x20000 node-c5.bin
```

After assembly, copy the new C5 application image to the ADV SD card as
`/node-c5.bin`. On the ADV, open **Nodes** and press `U`. DURIN stops capture and
updates each paired node sequentially over encrypted, application-authenticated
ESP-NOW. The screen shows the active node and byte progress.

For the v0.16 capture-scheduler release, flash the ADV application first. Its
embedded `/node-c5.bin` is C5 v0.3.0-scheduler, so the Nodes-page OTA action can
stage and install the matching image without removing the cluster from its case.
The capability handshake remains compatible with the preceding v0.15 node image.

The node writes only to its inactive slot, acknowledges the next committed offset,
checks the complete SHA-256 and ESP application image, then switches boot slots. A
bad or interrupted transfer keeps the current firmware. A new image must remain up
for ten seconds before it is marked valid; an early boot failure rolls back.

The protocol and both targets compile, but the complete radio update still requires
a powered ADV+C5 bench test before the nodes are enclosed.
