"""Check the linked application after PlatformIO has defined its binary target."""
from pathlib import Path

Import("env")


def verify_embedding(source, target, env):
    image = Path(env["DURIN_NODE_IMAGE"]).read_bytes()
    if Path(target[0].get_abspath()).read_bytes().count(image) != 1:
        raise ValueError("Expected exactly one copy of the current C5 application in the ADV")
    print("Verified embedded C5 application (%d bytes)" % len(image))


# A pre-script can lose its action when the binary already exists and SCons
# subsequently creates the linker targets. Register after the builders instead.
if "DURIN_NODE_IMAGE" in env:
    env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", verify_embedding)
