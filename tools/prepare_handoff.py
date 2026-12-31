"""Prepare the tester folder from the clean, offline-replayed ZIPs only."""
from hashlib import sha256
from pathlib import Path
import os
import re
import subprocess
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
ADV = "durin-cardputer-adv"
C5 = "durin-xiao-esp32c5"


def stage(source, out, sha, version, repo, run):
    checksums = ""
    for board in (ADV, C5):
        archive = source / f"{board}.zip"
        checksums += f"{sha256(archive.read_bytes()).hexdigest()}  {archive.name}\n"
    if (source / "SHA256SUMS.txt").read_bytes() != checksums.encode("ascii"):
        raise ValueError("Handoff requires the verified pair of ZIPs")

    files = {}
    # Extract just the ADV by allowlist. Leave the C5 factory install zipped
    # and clearly separated so it cannot be mistaken for an OTA payload.
    with ZipFile(source / f"{ADV}.zip") as adv, ZipFile(source / f"{C5}.zip") as node:
        for board, archive in ((ADV, adv), (C5, node)):
            readme = archive.read(f"{board}/README.txt").decode().splitlines()
            if f"Commit {sha}" not in readme:
                raise ValueError(f"Stale package for {board}")
        for filename in ("README.txt", "flash_args", "bootloader.bin", "partitions.bin", "firmware.bin"):
            key = f"{ADV}/{filename}"
            files[key] = adv.read(key)
        payload = node.read(f"{C5}/firmware.bin")
        image = files[f"{ADV}/firmware.bin"]
        if image.count(payload) != 1 or b"DURIN_CI_INCREMENTAL_NODE" in image:
            raise ValueError("Expected the original clean embedded C5 application")
        if version.encode("ascii") + b"\0" not in image:
            raise ValueError("Wrong ADV version")
        node_version = payload[48:80].split(b"\0", 1)[0].decode("ascii")
        if not node_version:
            raise ValueError("Missing C5 version")
    files[f"recovery-only/{C5}.zip"] = (source / f"{C5}.zip").read_bytes()
    base = f"https://github.com/{repo}"
    fields = {"ADV": version, "C5": node_version, "COMMIT": sha,
              "BUILD": f"{base}/actions/runs/{run}" if run else "local",
              "BASE": f"{base}/blob/{sha}"}
    for template, name in (("hardware-start.txt", "START-HERE.txt"),
                           ("hardware-report.txt", "REPORT.txt")):
        text = (ROOT / "docs" / template).read_text(encoding="utf-8")
        for key, value in fields.items():
            text = text.replace(f"@{key}@", value)
        if re.search(r"@[A-Z]+@", text):
            raise ValueError(f"Unfilled field in {name}")
        files[name] = text.encode("utf-8")

    # Refuse stale contents in a reused folder, especially unrelated SD files.
    out.mkdir(parents=True, exist_ok=True)
    allowed = set(files) | {"SHA256SUMS.txt"}
    for path in out.rglob("*"):
        if path.is_symlink() or (path.is_file() and path.relative_to(out).as_posix() not in allowed):
            raise ValueError("Use an empty handoff directory")
    manifest = ""
    for name, data in sorted(files.items()):
        path = out / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        if path.read_bytes() != data:
            raise ValueError(f"Failed to verify {name}")
        manifest += f"{sha256(data).hexdigest()}  {name}\n"
    (out / "SHA256SUMS.txt").write_bytes(manifest.encode("ascii"))
    print(f"Verified handoff for ADV {version} and C5 {node_version} at {sha}")


if __name__ == "__main__":
    head = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    config = (ROOT / "firmware/adv-wardriver/src/config.h").read_text(encoding="utf-8")
    version = re.search(r'FIRMWARE_VERSION = "([^"]+)"', config).group(1)
    stage(ROOT / "artifacts/release", ROOT / "artifacts/handoff", head, version,
          os.getenv("GITHUB_REPOSITORY", "jb66dmg52h-dotcom/durin-wardriver"),
          os.getenv("GITHUB_RUN_ID"))
