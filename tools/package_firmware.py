"""Package only the verified, separate Durin images. Never ship padded factory files."""
from hashlib import sha256
import os
from pathlib import Path
import subprocess
import sys
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "artifacts/release"


def package(name, board, chip, build, segments, notes, version):
    base = ROOT / "firmware" / build
    files = {filename: (base / filename).read_bytes() for _, filename in segments}
    if b"DURIN_CI_INCREMENTAL_NODE" in files["firmware.bin"]:
        raise ValueError("Refusing to package the incremental test fixture")
    layout = "".join(f"0x{offset:04x} {file}\n" for offset, file in segments)
    files["flash_args"] = (
        "--flash-mode dio --flash-freq 80m --flash-size 8MB\n" + layout
    ).encode()
    files["README.txt"] = f"""Durin for {board} (8 MiB)
{version}

{notes}

Before writing, confirm the board model, flash size and USB port. Back up
existing settings. These addresses skip Durin's pairing area at 0x9000-0xefff.
A device with a different layout may lose data. Never use full-chip erase or
force a chip mismatch. Close any serial monitor first.

1. Get esptool 5 from https://github.com/espressif/esptool/releases
   or install it with Python using python -m pip install "esptool>=5,<6".
2. Extract this ZIP. Open a terminal in the folder containing flash_args.
3. Replace PORT below with your serial port, such as COM5 or /dev/ttyACM0.
   Keep the quotes around "@flash_args" in PowerShell.

   esptool --chip {chip} --port PORT write-flash "@flash_args"

   With a Python install you can use python -m esptool in place of esptool.
   Keep power connected until verification completes. Reset the board if needed.

Files and flash addresses
{layout}""".encode()

    archive = OUT / f"{name}.zip"
    with ZipFile(archive, "w") as bundle:
        for filename, data in files.items():
            # Stable metadata and a board-specific folder even when extracting both ZIPs.
            bundle.writestr(ZipInfo(f"{name}/{filename}"), data, compress_type=ZIP_DEFLATED)
    return f"{sha256(archive.read_bytes()).hexdigest()}  {archive.name}\n"


def main():
    subprocess.run([sys.executable, "tests/verify_firmware.py"], cwd=ROOT, check=True)
    sha = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    if os.environ.get("GITHUB_SHA", sha) != sha:
        raise ValueError("Checkout does not match the triggering commit")
    version = f"Commit {sha}"
    if os.environ.get("RELEASE_TAG"):
        version = f"Release {os.environ['RELEASE_TAG']}\n{version}"
    OUT.mkdir(parents=True, exist_ok=True)
    adv = package(
        "durin-cardputer-adv", "M5Stack Cardputer ADV", "esp32s3",
        "adv-wardriver/.pio/build/cardputer_adv",
        [(0, "bootloader.bin"), (0x8000, "partitions.bin"), (0x10000, "firmware.bin")],
        "Update only the ADV on an existing cluster. Working C5 0.4.2 nodes\n"
        "can stay installed. The ADV already carries the node firmware.\n\n"
        "The ADV starts stopped. Press T for a storage check. STORAGE READY\n"
        "leaves recording stopped. Press 1 for Home. Check any previous trip\n"
        "warning with 8. On stop, keep power on until FINISHING clears.\n"
        "SAVED means no storage fault was reported. If you see PARTIALLY SAVED\n"
        "or SAVE FAILED, keep the files and copy the totals before restarting.\n"
        "R starts at zero. Use 8 for history and Shift+L to lock or unlock Home.\n"
        "On 2 Nodes, Enter shows per-node activity. The optional N5 AUX cannot\n"
        "receive the bundled C5 image. Check 4 Files then H for WDG receipts.\n"
        "On 5 WDG, U or Enter sends files. Use one uploader per trip.\n\n"
        "For paired OTA nodes, stop recording and open Nodes. Press I to check\n"
        "versions without updating. Use semicolon or period to select. Press U for\n"
        "that node, or A for all paired base nodes (1-4). Check the target and\n"
        "press Enter to confirm or Back to cancel. Keep stable power through\n"
        "VERIFIED even after 100%. Confirmed builds are skipped.",
        version,
    )
    node = package(
        "durin-xiao-esp32c5", "Seeed Studio XIAO ESP32-C5", "esp32c5",
        "node-c5/.pio/build/seeed_xiao_esp32c5",
        [(0x2000, "bootloader.bin"), (0x8000, "partitions.bin"),
         (0xf000, "ota_data_initial.bin"), (0x20000, "firmware.bin")],
        "USB bootstrap or recovery. This resets OTA slot selection to the factory\n"
        "app. For routine updates on paired nodes, use the ADV Nodes menu instead.",
        version,
    )
    (OUT / "SHA256SUMS.txt").write_bytes((adv + node).encode("ascii"))
    print(f"Release files in {OUT}\n{adv}{node}", end="")


if __name__ == "__main__":
    main()
