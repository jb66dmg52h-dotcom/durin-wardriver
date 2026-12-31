# Start here on your Mac

For a Git checkout, follow the [current build guide](docs/build-and-provision.md).
It builds the ADV and C5 from source. The instructions below apply only to
the original handoff ZIP and its bundled binaries.

## Original ZIP handoff

This package transfers the Cardputer cluster project out of its cloud workspace. It does not depend on the original chat syncing into your Mac app.

1. Download cardputer-mac-handoff.zip. If downloading on your iPhone, save it in Files, then Share > AirDrop > your Mac. iCloud Drive is another option.
2. On the Mac, double-click the ZIP in Finder. Keep the extracted cardputer-cluster folder somewhere permanent, such as Documents/Projects.
3. Start a local Codex chat with that extracted folder as the working directory. Ask it to read HANDOFF.md and docs/validation.md. Select that folder through the Mac app's folder/project controls; do not select the unrelated Login Snapshots folder.
4. You can also open this folder in VS Code. All firmware source, compiled test images and documentation are included.

Do not double-click a .bin file. Flash through esptool/ESP-IDF after confirming the physical board and USB port.

## Optional macOS flashing environment

In Terminal, change into the extracted project folder, then run:

```sh
python3 -m venv .venv-flash
source .venv-flash/bin/activate
python -m pip install esptool==4.13.0 pyserial
python -m serial.tools.list_ports
```

This installs flashing tools only, not ESP-IDF or compilers. If python3 is missing, install Python 3 first. The USB device port depends on the actual board; do not guess it.

For the master, change into artifacts/master and use:

```sh
python -m esptool --chip esp32s3 --port YOUR_USB_PORT write_flash @flash_args
```

For a C5 node, change into artifacts/node-c5 and use:

```sh
python -m esptool --chip esp32c5 --port YOUR_USB_PORT --no-stub write_flash @flash_args
```

The generated flash_args contain target-specific offsets. Do not exchange the master/node files. Use trusted local USB setup described in docs/build-and-provision.md after flashing. Blank/unconfigured devices enter setup automatically.

Important: the builds compiled in cloud, but have never run on physical boards. Key storage is lab-only plaintext NVS and ACKs mean received in RAM, not saved. Full keyboard UI, BLE, GNSS, SD journal, CSV and uploads are not implemented yet. Do not use these images for durable field collection.

To compile on macOS, follow docs/build-and-provision.md with ESP-IDF's macOS prerequisites. The included validation was performed on Linux, not macOS.
