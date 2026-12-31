"""Exercise both release ZIPs through esptool's offline merge command."""
from hashlib import sha256
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "artifacts/release"


def check(name, chip, build, layout):
    path = OUT / f"{name}.zip"
    expected = {"README.txt", "flash_args", *layout.values()}
    with TemporaryDirectory() as tmp, ZipFile(path) as archive:
        if sorted(archive.namelist()) != sorted(f"{name}/{file}" for file in expected):
            raise ValueError(f"Unexpected contents in {path.name}")
        archive.extractall(tmp)
        folder = Path(tmp) / name
        args = (folder / "flash_args").read_text().splitlines()
        if args[1:] != [f"0x{offset:04x} {file}" for offset, file in layout.items()]:
            raise ValueError(f"Unexpected flash addresses in {path.name}")
        if args[0] != "--flash-mode dio --flash-freq 80m --flash-size 8MB":
            raise ValueError(f"Unexpected flash options in {path.name}")
        if f'--chip {chip} --port PORT write-flash "@flash_args"' not in (folder / "README.txt").read_text():
            raise ValueError(f"Incorrect flashing instructions in {path.name}")
        # A padded image would hide an accidental write of 0xff to NVS. Check
        # every individual segment's sector range before comparing merged bytes.
        for address, file in layout.items():
            data = (folder / file).read_bytes()
            if address < 0xf000 and address + len(data) > 0x9000:
                raise ValueError(f"Write overlaps pairing data in {path.name}")
            if data != (ROOT / "firmware" / build / file).read_bytes():
                raise ValueError(f"Wrong {file} in {path.name}")
        subprocess.run(["esptool", "--chip", chip, "merge-bin", "-o", "offline.bin",
                        "@flash_args"], cwd=folder, check=True)
        reference = ROOT / "firmware" / build / "firmware.factory.bin"
        if (folder / "offline.bin").read_bytes() != reference.read_bytes():
            raise ValueError(f"Offline flash layout mismatch in {path.name}")
    return f"{sha256(path.read_bytes()).hexdigest()}  {path.name}\n"


if __name__ == "__main__":
    adv = check("durin-cardputer-adv", "esp32s3", "adv-wardriver/.pio/build/cardputer_adv",
                {0: "bootloader.bin", 0x8000: "partitions.bin", 0x10000: "firmware.bin"})
    c5 = check("durin-xiao-esp32c5", "esp32c5", "node-c5/.pio/build/seeed_xiao_esp32c5",
               {0x2000: "bootloader.bin", 0x8000: "partitions.bin",
                0xf000: "ota_data_initial.bin", 0x20000: "firmware.bin"})
    if (OUT / "SHA256SUMS.txt").read_bytes() != (adv + c5).encode("ascii"):
        raise ValueError("Release checksums differ from packaged files")
    print("Verified both flash plans and ZIP checksums offline")
