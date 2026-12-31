"""Build the companion application before PlatformIO resolves ADV embedded files."""
from hashlib import sha256
from pathlib import Path
import os
import subprocess

from SCons.Script import COMMAND_LINE_TARGETS, Import

Import("env")

NODE_ENV = "seeed_xiao_esp32c5"
ADV = Path(env.subst("$PROJECT_DIR"))
NODE = ADV.parent / "node-c5"
STAGED = ADV / ".pio" / "node-c5.bin"


def build_node():
    # Use the same PlatformIO installation as the parent, including in an IDE.
    # The node is a separate ESP-IDF project. Never forward ADV upload targets.
    build = NODE / ".pio" / "build"
    child = os.environ.copy()
    child["PLATFORMIO_BUILD_DIR"] = str(build)
    print("Checking the Durin C5 application for the ADV...")
    subprocess.run(
        [env.subst("$PYTHONEXE"), "-m", "platformio", "run", "-e", NODE_ENV,
         "-j", str(env.GetOption("num_jobs"))],
        cwd=NODE, env=child, check=True,
    )
    image = (build / NODE_ENV / "firmware.bin").read_bytes()
    # esp_image_header_t.chip_id and esp_app_desc_t.magic_word. A bootloader
    # or merged flash image must never become the OTA payload.
    if not (4096 <= len(image) <= 0x200000 and image[0] == 0xE9 and
            image[12:14] == b"\x17\x00" and image[32:36] == b"\x32\x54\xcd\xab"):
        raise ValueError("Expected a Durin ESP32-C5 application that fits a 2 MiB slot")
    if image[23] != 1 or sha256(image[:-32]).digest() != image[-32:]:
        raise ValueError("The C5 application is incomplete or its ESP image digest is invalid")
    if not STAGED.is_file() or STAGED.read_bytes() != image:
        STAGED.parent.mkdir(parents=True, exist_ok=True)
        tmp = STAGED.with_suffix(".tmp")
        tmp.write_bytes(image)
        tmp.replace(STAGED)


def verify_embedding(source, target, env):
    image = STAGED.read_bytes()
    if image not in Path(target[0].get_abspath()).read_bytes():
        raise ValueError("ADV image does not contain the C5 application from this build")
    print("Verified embedded C5 application (%d bytes)" % len(image))


if not env.IsCleanTarget() and not env.IsIntegrationDump() and "nobuild" not in COMMAND_LINE_TARGETS:
    build_node()
    # The platform sets PROGNAME to firmware only after pre-scripts run.
    env.AddPostAction("$BUILD_DIR/firmware.bin", verify_embedding)
