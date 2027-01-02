"""Build one offline ADV installer from the checked release package. No port access."""
from base64 import b64encode
from hashlib import sha256, md5
from io import BytesIO
import json
from pathlib import Path
import re
import struct
import subprocess
from zipfile import ZipFile

from prepare_handoff import adv_version, is_link

ROOT = Path(__file__).resolve().parents[1]
NAME = "durin-cardputer-adv"
HTML = NAME + ".html"
BUNDLE = ROOT / "tools/installer"
LAYOUT = (
    ("bootloader.bin", 0, 0x8000),
    ("partitions.bin", 0x8000, 0x1000),
    ("firmware.bin", 0x10000, 0x7F0000),
)
ARGS = ("--flash-mode dio --flash-freq 80m --flash-size 8MB\n" +
        "".join(f"0x{address:04x} {name}\n" for name, address, _ in LAYOUT)).encode()


def load_package(folder, commit):
    """Read only the named ADV archive. Never extract a path supplied by the ZIP."""
    checks = (folder / "SHA256SUMS.txt").read_text("ascii")
    match = re.fullmatch(
        r"([0-9a-f]{64})  durin-cardputer-adv\.zip\n"
        r"[0-9a-f]{64}  durin-xiao-esp32c5\.zip\n?", checks)
    if not match:
        raise ValueError("Expected the original release checksum list")
    path = folder / (NAME + ".zip")
    if path.stat().st_size > 9 * 1024 * 1024:
        raise ValueError("Oversized ADV ZIP")
    raw = path.read_bytes()
    digest = sha256(raw).hexdigest()
    if digest != match[1]:
        raise ValueError("ADV ZIP checksum mismatch")

    limits = {"README.txt": 16384, "flash_args": 256, **{n: cap for n, _, cap in LAYOUT}}
    with ZipFile(BytesIO(raw)) as archive:
        if sorted(archive.namelist()) != sorted(f"{NAME}/{n}" for n in limits):
            raise ValueError("Unexpected or duplicate ADV ZIP members")
        files = {}
        for name, limit in limits.items():
            member = archive.getinfo(f"{NAME}/{name}")
            if not 0 < member.file_size <= limit:
                raise ValueError(f"Invalid size for {name}")
            files[name] = archive.read(member)
    readme = files["README.txt"].decode("utf-8")
    if (not re.fullmatch("[0-9a-f]{40}", commit) or
            not readme.startswith("Durin for M5Stack Cardputer ADV (8 MiB)\n") or
            re.findall(r"^Commit (.+)$", readme, re.M) != [commit] or
            '--chip esp32s3 --port PORT write-flash "@flash_args"' not in readme or
            files["flash_args"] != ARGS):
        raise ValueError("Wrong board, commit or write addresses")
    for name in ("bootloader.bin", "firmware.bin"):
        image = files[name]
        if (len(image) < 32 or image[0] != 0xE9 or image[12:14] != b"\x09\x00" or
                len(image) % 4 or b"DURIN_CI_INCREMENTAL_NODE" in image):
            raise ValueError(f"Invalid ESP32-S3 image in {name}")
    app = files["firmware.bin"]
    version = adv_version()
    if (len(app) < 4096 or app[32:36] != b"\x32\x54\xcd\xab" or app[23] != 1 or
            sha256(app[:-32]).digest() != app[-32:] or not re.fullmatch("[0-9.]+", version) or
            b"DURIN ADV " + version.encode("ascii") + b"\0" not in app):
        raise ValueError("Damaged or stale ADV application")
    # Confirm the table describes the same pairing and factory areas as the ADV CSV.
    records = b"".join(struct.pack("<HBBII16sI", 0x50AA, *entry, 0) for entry in (
        (1, 2, 0x9000, 0x6000, b"nvs"),
        (1, 1, 0xF000, 0x1000, b"phy_init"),
        (0, 0, 0x10000, 0x7F0000, b"factory"),
    ))
    table = files["partitions.bin"]
    if (len(table) != 0xC00 or not table.startswith(records + b"\xeb\xeb" + b"\xff" * 14)
            or table[112:128] != md5(records, usedforsecurity=False).digest()
            or table[128:] != b"\xff" * (len(table) - 128)):
        raise ValueError("Unexpected ADV partitions")
    return {
        "version": version, "commit": commit, "zipHash": digest,
        "parts": [{"address": addr, "sha256": sha256(files[name]).hexdigest(),
                   "data": b64encode(files[name]).decode("ascii")}
                  for name, addr, _ in LAYOUT],
    }


def build(folder, out, commit):
    payload = load_package(folder, commit)
    data = json.dumps(payload, separators=(",", ":"))
    html = subprocess.run(["node", "bundle.mjs"], cwd=BUNDLE, input=data.encode("ascii"),
                          stdout=subprocess.PIPE, check=True).stdout
    if not html.startswith(b"<!doctype html>") or not html.endswith(b"</html>\n"):
        raise ValueError("Installer generation failed")
    out.mkdir(parents=True, exist_ok=True)
    if is_link(out) or any(is_link(p) or not p.is_file() or p.name not in (HTML, "SHA256SUMS.txt")
                           for p in out.iterdir()):
        raise ValueError("Use a dedicated installer output directory")
    (out / HTML).write_bytes(html)
    (out / "SHA256SUMS.txt").write_bytes(f"{sha256(html).hexdigest()}  {HTML}\n".encode())
    print(f"Built {out / HTML} from ADV ZIP {payload['zipHash']}")


if __name__ == "__main__":
    head = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    build(ROOT / "artifacts/release", ROOT / "artifacts/installer", head)
