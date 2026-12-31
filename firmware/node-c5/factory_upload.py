Import("env")

# The ESP-IDF PlatformIO integration otherwise selects ota_0 for this table.
env.Replace(ESP32_APP_OFFSET="0x20000")
