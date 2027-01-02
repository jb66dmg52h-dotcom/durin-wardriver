"""Prepare the tester folder from the clean, offline-replayed ZIPs only."""
from hashlib import sha256
from io import BytesIO
from pathlib import Path
import os
import re
import subprocess
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
ADV = "durin-cardputer-adv"
C5 = "durin-xiao-esp32c5"


def adv_version():
    config = (ROOT / "firmware/adv-wardriver/src/config.h").read_text(encoding="utf-8")
    versions = re.findall(r'^#define DURIN_ADV_VERSION "([^"]+)"', config, re.MULTILINE)
    if len(versions) != 1:
        raise ValueError("Expected one configured ADV version")
    return versions[0]


def c5_version():
    config = (ROOT / "firmware/node-c5/CMakeLists.txt").read_text(encoding="utf-8")
    match = re.search(r'^\s*set\s*\(\s*PROJECT_VER\s+"([^"]+)"\s*\)', config, re.MULTILINE)
    if not match:
        raise ValueError("Cannot determine the configured C5 version")
    return match.group(1)


def verify_versions(image, payload, version):
    # A version string in the embedded node cannot identify the ADV.
    label = b"DURIN ADV " + version.encode("ascii") + b"\0"
    if image.count(label) <= payload.count(label):
        raise ValueError("Wrong ADV version")
    node_version = c5_version()
    if not payload[48:80].startswith(node_version.encode("ascii") + b"\0"):
        raise ValueError("Wrong C5 version")
    return node_version


def is_link(path):
    # Python 3.12+ also exposes Windows junctions.
    return path.is_symlink() or (hasattr(path, "is_junction") and path.is_junction())


def stage(source, out, sha, version, repo, run):
    packages = {}
    checksums = ""
    for board in (ADV, C5):
        archive = source / f"{board}.zip"
        packages[board] = archive.read_bytes()
        checksums += f"{sha256(packages[board]).hexdigest()}  {archive.name}\n"
    if (source / "SHA256SUMS.txt").read_bytes() != checksums.encode("ascii"):
        raise ValueError("Handoff requires the verified pair of ZIPs")

    files = {}
    # Extract just the ADV by allowlist. Leave the C5 factory install zipped
    # and clearly separated so it cannot be mistaken for an OTA payload.
    common = {"README.txt", "flash_args", "bootloader.bin", "partitions.bin", "firmware.bin"}
    with ZipFile(BytesIO(packages[ADV])) as adv, ZipFile(BytesIO(packages[C5])) as node:
        for board, archive in ((ADV, adv), (C5, node)):
            expected = common if board == ADV else common | {"ota_data_initial.bin"}
            if sorted(archive.namelist()) != sorted(f"{board}/{name}" for name in expected):
                raise ValueError(f"Unexpected contents in {board}.zip")
            readme = archive.read(f"{board}/README.txt").decode().splitlines()
            if f"Commit {sha}" not in readme:
                raise ValueError(f"Stale package for {board}")
        for filename in common:
            key = f"{ADV}/{filename}"
            files[key] = adv.read(key)
        payload = node.read(f"{C5}/firmware.bin")
        image = files[f"{ADV}/firmware.bin"]
        if image.count(payload) != 1 or b"DURIN_CI_INCREMENTAL_NODE" in image:
            raise ValueError("Expected the original clean embedded C5 application")
        node_version = verify_versions(image, payload, version)
    files[f"recovery-only/{C5}.zip"] = packages[C5]
    files["CLUSTER-HEALTH.html"] = (ROOT / "tools" / "cluster-health.html").read_bytes()
    base = f"https://github.com/{repo}"
    fields = {"ADV": version, "C5": node_version, "COMMIT": sha,
              "BUILD": f"{base}/actions/runs/{run}" if run else "local",
              "BASE": f"{base}/blob/{sha}"}
    for template, name in (("hardware-start.txt", "START-HERE.txt"),
                           ("hardware-report.txt", "REPORT.txt")):
        text = (ROOT / "docs" / template).read_text(encoding="utf-8")
        for key, value in fields.items():
            text = text.replace(f"@{key}@", value)
        if re.search(r"@[A-Z][A-Z_0-9]*@", text):
            raise ValueError(f"Unfilled field in {name}")
        files[name] = text.encode("utf-8")

    manifest = "".join(f"{sha256(data).hexdigest()}  {name}\n"
                       for name, data in sorted(files.items()))
    files["SHA256SUMS.txt"] = manifest.encode("ascii")

    # An identical retry is safe. Never overwrite a completed tester report
    # or mix an old handoff with a different build.
    out.mkdir(parents=True, exist_ok=True)
    if is_link(out):
        raise ValueError("Use a real handoff directory")
    for path in out.rglob("*"):
        key = path.relative_to(out).as_posix()
        if not is_link(path):
            if key in (ADV, "recovery-only") and path.is_dir():
                continue
            if key in files and path.is_file() and path.read_bytes() == files[key]:
                continue
        raise ValueError(f"Preserve {key} and use an empty handoff directory")
    for name, data in files.items():
        path = out / name
        path.parent.mkdir(parents=True, exist_ok=True)
        if not path.exists():
            with path.open("xb") as stream:
                stream.write(data)
        if path.read_bytes() != data:
            raise ValueError(f"Failed to verify {name}")
    print(f"Verified handoff for ADV {version} and C5 {node_version} at {sha}")


if __name__ == "__main__":
    head = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    stage(ROOT / "artifacts/release", ROOT / "artifacts/handoff", head, adv_version(),
          os.getenv("GITHUB_REPOSITORY", "jb66dmg52h-dotcom/durin-wardriver"),
          os.getenv("GITHUB_RUN_ID"))
