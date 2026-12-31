"""Build and check both Durin applications without changing system Python."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import venv

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / ".pio"
PLATFORMIO = "platformio==6.1.19"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("-j", "--jobs", type=int, help="maximum parallel compiler jobs")
    args = parser.parse_args()
    if args.jobs is not None and args.jobs < 1:
        parser.error("jobs must be positive")
    if not shutil.which("git"):
        parser.error("Install Git and make it available on PATH before building.")

    # Keep the pinned Core separate from the user's global PlatformIO and IDE.
    home = WORK / "venv"
    python = home / ("Scripts/python.exe" if os.name == "nt" else "bin/python")
    if not python.is_file():
        print("Creating a local Python environment under .pio/ ...", flush=True)
        venv.EnvBuilder(with_pip=True).create(home)
    env = os.environ.copy()
    env["PATH"] = str(python.parent) + os.pathsep + env["PATH"]
    env["VIRTUAL_ENV"] = str(home)
    env.setdefault("UV_CACHE_DIR", str(WORK / "uv-cache"))

    def run(*command):
        subprocess.run([str(python), *command], cwd=ROOT, env=env, check=True)

    run("-m", "pip", "install", "--disable-pip-version-check", "--quiet", PLATFORMIO)
    jobs = ["-j", str(args.jobs)] if args.jobs else []
    run("-m", "platformio", "run", "-d", "firmware/adv-wardriver", *jobs)
    run("tests/verify_firmware.py")


if __name__ == "__main__":
    try:
        main()
    except subprocess.CalledProcessError as error:
        sys.exit(error.returncode)
