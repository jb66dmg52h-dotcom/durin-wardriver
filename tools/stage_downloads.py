"""Assemble exactly the offline-checked downloads before the incremental rebuild."""
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import subprocess

from build_installer import HTML, load_package
from prepare_handoff import ADV, C5, ROOT, is_link


def manifest(files):
    return "".join(f"{sha256(data).hexdigest()}  {name}\n" for name, data in files.items()).encode("ascii")


def stage(source, installer, out, commit, repo):
    # Preserve the two-ZIP manifest used by the USB and hardware handoff checks.
    files = {board + ".zip": (source / (board + ".zip")).read_bytes() for board in (ADV, C5)}
    if (source / "SHA256SUMS.txt").read_bytes() != manifest(files):
        raise ValueError("Firmware archive checksum mismatch")
    expected = load_package(source, commit)
    page = (installer / HTML).read_bytes()
    if (installer / "SHA256SUMS.txt").read_bytes() != manifest({HTML: page}):
        raise ValueError("Installer checksum mismatch")
    payload = re.findall(rb'<script type="application/json" id="payload">([^<]+)</script>', page)
    if len(payload) != 1 or json.loads(payload[0]) != expected:
        raise ValueError("Installer and USB package differ")
    if not re.fullmatch(r"[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+", repo):
        raise ValueError("Unexpected repository name")
    files[HTML] = page
    docs = ROOT / "docs"
    demo = (docs / "durin-display.html").read_text(encoding="utf8")
    quick = (docs / "quick-start.txt").read_text(encoding="utf8")
    title = "DURIN " + expected["version"]
    if (f"<p>{title}</p>" not in demo or not quick.startswith(title + " ") or
            "@BASE@" not in quick or "__DATA__" in demo):
        raise ValueError("Display or guide is stale")
    files["durin-display.html"] = demo.encode("utf8")
    files["QUICK-START.txt"] = quick.replace("@BASE@", f"https://github.com/{repo}/blob/{commit}").encode("utf8")
    files["SHA256SUMS.txt"] = manifest(files)

    out.mkdir(parents=True, exist_ok=True)
    if is_link(out) or any(is_link(p) or p.name not in files or not p.is_file() for p in out.iterdir()):
        raise ValueError("Use a dedicated downloads directory")
    for name, data in files.items():
        (out / name).write_bytes(data)
    print(f"Verified installer and complete downloads for ADV {expected['version']} at {commit}")


if __name__ == "__main__":
    head = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    stage(ROOT / "artifacts/release", ROOT / "artifacts/installer", ROOT / "artifacts/downloads",
          head, os.environ.get("GITHUB_REPOSITORY", "n30nex/durin-wardriver"))
