# Arduino's default boot_app0 at 0xe000 overlaps this project's preserved NVS.
# Factory app partitions do not need OTA initialization data.
Import("env")
env.Replace(FLASH_EXTRA_IMAGES=[
    (offset, path) for offset, path in env.get("FLASH_EXTRA_IMAGES", [])
    if int(str(offset), 0) != 0xe000
])

# Newer pioarduino releases copy the extra images into UPLOADERFLAGS before
# post-scripts run, so changing FLASH_EXTRA_IMAGES alone is too late.
flags = list(env.get("UPLOADERFLAGS", []))
safe_flags = []
skip_path = False
for flag in flags:
    if skip_path:
        skip_path = False
        continue
    try:
        is_boot_app_offset = int(str(flag), 0) == 0xe000
    except ValueError:
        is_boot_app_offset = False
    if is_boot_app_offset:
        skip_path = True
        continue
    safe_flags.append(flag)
env.Replace(UPLOADERFLAGS=safe_flags)
