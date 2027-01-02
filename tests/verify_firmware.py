"""Check the output of a normal PlatformIO ADV build. No hardware required."""
from hashlib import sha256
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from prepare_handoff import adv_version, verify_versions

FIRMWARE = Path(__file__).resolve().parents[1] / "firmware"
ADV = FIRMWARE / "adv-wardriver/.pio/build/cardputer_adv"
C5 = FIRMWARE / "node-c5/.pio/build/seeed_xiao_esp32c5"


def check_layout(directory, expected):
    # ESP-IDF partition records end at the MD5 record or erased space.
    records = []
    data = (directory / "partitions.bin").read_bytes()
    for magic, kind, subtype, start, size, name, flags in struct.iter_unpack("<HBBII16sI", data):
        if magic in (0xEBEB, 0xFFFF):
            break
        if magic != 0x50AA or flags:
            raise ValueError(f"Invalid partition record in {directory}")
        records.append((name.rstrip(b"\0").decode(), kind, subtype, start, size))
    if records != expected:
        raise ValueError(f"Unexpected flash layout in {directory}: {records}")


def application(directory, chip, capacity):
    data = (directory / "firmware.bin").read_bytes()
    if not (4096 <= len(data) <= capacity and data[0] == 0xE9
            and int.from_bytes(data[12:14], "little") == chip
            and data[32:36] == b"\x32\x54\xcd\xab"):
        raise ValueError(f"Invalid or oversized application in {directory}")
    # Both pinned build profiles append the standard ESP image digest.
    if data[23] != 1 or sha256(data[:-32]).digest() != data[-32:]:
        raise ValueError(f"Bad ESP image digest in {directory}")
    return data


def verify_node_boot_report(node, directory):
    # ESP-IDF app descriptor starts at byte 32. The ADV relies on its version
    # and 32-byte ELF identifier when comparing a node with its embedded app.
    version, project, identity = struct.unpack_from("<32s32s64x32s", node, 48)
    if project.rstrip(b"\0") != b"cluster_node_c5" or not version[0] or b"\0" not in version:
        raise ValueError("Missing C5 application name or version")
    if identity != sha256((directory / "firmware.elf").read_bytes()).digest():
        raise ValueError("C5 OTA boot identifier does not match the built ELF")
    config = (directory / "config/sdkconfig.h").read_text(encoding="utf-8").splitlines()
    if "#define CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE 1" not in config:
        raise ValueError("C5 build must enable bootloader rollback")
    version = version.split(b"\0", 1)[0].decode("ascii")
    print(f"Verified C5 {version} boot ID and rollback config")


def main():
    nvs = ("nvs", 1, 2, 0x9000, 0x6000)
    check_layout(ADV, [
        nvs,
        ("phy_init", 1, 1, 0xF000, 0x1000),
        ("factory", 0, 0, 0x10000, 0x7F0000),
    ])
    check_layout(C5, [
        nvs,
        ("otadata", 1, 0, 0xF000, 0x2000),
        ("phy_init", 1, 1, 0x11000, 0x1000),
        ("factory", 0, 0, 0x20000, 0x200000),
        ("ota_0", 0, 0x10, 0x220000, 0x200000),
        ("ota_1", 0, 0x11, 0x420000, 0x200000),
    ])
    if (C5 / "ota_data_initial.bin").read_bytes() != b"\xff" * 0x2000:
        raise ValueError("C5 OTA metadata should be blank for the initial factory boot")
    for directory, limit in ((C5, 0x6000), (ADV, 0x8000)):
        if not 0 < (directory / "bootloader.bin").stat().st_size <= limit:
            raise ValueError(f"Invalid bootloader size in {directory}")
    node = application(C5, 23, 0x200000)
    verify_node_boot_report(node, C5)
    master = application(ADV, 9, 0x7F0000)
    # Inspect PlatformIO's flash offsets offline. Never write the padded images
    # to a paired device because the padding would overwrite NVS.
    for directory, app, offset in ((C5, node, 0x20000), (ADV, master, 0x10000)):
        flash = (directory / "firmware.factory.bin").read_bytes()
        if not flash.startswith(app, offset) or flash[0x9000:0xF000] != b"\xff" * 0x6000:
            raise ValueError(f"Wrong application offset or overlapping NVS in {directory}")
    if master.count(node) != 1:
        raise ValueError("Expected one byte-for-byte copy of the C5 app in the ADV app")
    version = adv_version()
    node_version = verify_versions(master, node, version)
    print(f"Verified both partition tables and bootloader sizes. "
          f"ADV {version} ({len(master):,} bytes) includes C5 {node_version} ({len(node):,} bytes).")
    for directory, app in ((ADV, master), (C5, node)):
        path = (directory / "firmware.bin").relative_to(FIRMWARE.parent)
        print(f"SHA-256  {sha256(app).hexdigest()}  {path}")


if __name__ == "__main__":
    main()
