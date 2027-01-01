#pragma once

#include <Arduino.h>

constexpr const char *PROJECT_NAME = "DURIN";
constexpr const char *PROJECT_TAGLINE = "WiFi / BLE / MESH / GNSS";
// Bump for every ADV firmware revision; the splash screen displays this value.
#define DURIN_ADV_VERSION "1.1"
constexpr const char *FIRMWARE_VERSION = DURIN_ADV_VERSION;
constexpr const char *ADV_LABEL = "DURIN ADV " DURIN_ADV_VERSION;

// Cardputer ADV: separate display (FSPI) and SD (HSPI) buses.
constexpr int PIN_LCD_MOSI = 35;
constexpr int PIN_LCD_SCLK = 36;
constexpr int PIN_LCD_CS = 37;
constexpr int PIN_LCD_DC = 34;
constexpr int PIN_LCD_RST = 33;
constexpr int PIN_LCD_BL = 38;
constexpr int PIN_KEYBOARD_INT = 11; // TCA8418, active low

constexpr int PIN_SD_MISO = 39;
constexpr int PIN_SD_MOSI = 14;
constexpr int PIN_SD_SCLK = 40;
constexpr int PIN_SD_CS = 12;

// Cap LoRa-1262 shares the SD SPI bus but has its own chip select.
constexpr int PIN_LORA_RST = 3;
constexpr int PIN_LORA_IRQ = 4;
constexpr int PIN_LORA_CS = 5;
constexpr int PIN_LORA_BUSY = 6;
constexpr uint32_t LORA_SPI_FREQUENCY_HZ = 2000000;
// The MeshCore Cardputer-ADV target and Meshtastic both use 1.8 V on this Cap;
// receive-only Durin builds previously used the M5 example's 3.0 V setting.
constexpr float LORA_TCXO_VOLTAGE = 1.8f;

// MeshCore USA/Canada recommended narrow preset.
constexpr float MESHCORE_FREQUENCY_MHZ = 910.525f;
constexpr float MESHCORE_BANDWIDTH_KHZ = 62.5f;
constexpr uint8_t MESHCORE_SPREADING_FACTOR = 7;
constexpr uint8_t MESHCORE_CODING_RATE = 5;
// Current MeshCore radios extend the preamble to 32 symbols at SF7/SF8.
constexpr uint16_t MESHCORE_PREAMBLE_SYMBOLS = 32;
constexpr int8_t MESHCORE_TX_POWER_DBM = 17;

constexpr int PIN_STATUS_RGB = 21;
constexpr int PIN_SPEAKER_BCLK = 41;
constexpr int PIN_SPEAKER_DATA = 42;
constexpr int PIN_SPEAKER_WS = 43;
constexpr int PIN_BATTERY_ADC = 10;
constexpr float BATTERY_ADC_DIVIDER = 2.0f;
constexpr uint16_t BATTERY_EMPTY_MV = 3300;
constexpr uint16_t BATTERY_FULL_MV = 4100;
constexpr uint32_t BATTERY_SAMPLE_MS = 1000;

// Pickup-to-wake requires a motion spike followed by a sustained pose change.
constexpr uint32_t IMU_PICKUP_POLL_MS = 50;
constexpr uint32_t IMU_PICKUP_MOTION_WINDOW_MS = 1200;
constexpr uint32_t IMU_PICKUP_HOLD_MS = 350;
constexpr float IMU_PICKUP_COS_SQUARED = 0.70f;  // About 33 degrees.
constexpr float IMU_PICKUP_ACCEL_MIN_SQUARED = 0.64f; // 0.8 g.
constexpr float IMU_PICKUP_ACCEL_MAX_SQUARED = 1.44f; // 1.2 g.
constexpr float IMU_PICKUP_GYRO_SQUARED = 2500.0f;    // 50 dps.

// Cap LoRa-1262 GNSS receive-only; do not transmit configuration commands.
constexpr int PIN_GPS_RX = 15;
constexpr int PIN_GPS_TX = -1;
constexpr uint32_t GPS_FALLBACK_BAUD = 115200;

// Top-edge G0 button starts a GPS-locked wardrive.
constexpr int PIN_BUTTON_START_STOP = 0;
constexpr uint32_t BUTTON_DEBOUNCE_MS = 20;

constexpr uint16_t TFT_NATIVE_W = 135;
constexpr uint16_t TFT_NATIVE_H = 240;

// Moderate backlight brightness.
constexpr uint8_t DISPLAY_BRIGHTNESS = 128;

constexpr bool REQUIRE_GPS_FIX_TO_LOG = true;
constexpr bool WIFI_PASSIVE_SCAN = true;
constexpr uint32_t WIFI_MAX_MS_PER_CHANNEL = 125;
constexpr uint32_t SCAN_RESTART_DELAY_MS = 5;
constexpr uint32_t WIFI_SCAN_WATCHDOG_MS = 2000;
constexpr uint8_t WIFI_RESULTS_PER_LOOP = 8;
constexpr uint32_t WIFI_RESULT_SLICE_BUDGET_US = 4000;
constexpr uint32_t NODE_AUTO_PROBE_MS = 3000;
constexpr uint32_t NODE_AUTO_RETRY_MS = 30000;
constexpr bool BLE_ACTIVE_SCAN = false;
constexpr uint16_t BLE_SCAN_INTERVAL_MS = 160;
constexpr uint16_t BLE_SCAN_WINDOW_MS = 160;
constexpr uint32_t BLE_SCAN_DURATION_SECONDS = 4;
constexpr uint32_t BLE_SCAN_RESTART_DELAY_MS = 20;
constexpr uint32_t BLE_SCAN_WATCHDOG_MS = (BLE_SCAN_DURATION_SECONDS + 3) * 1000;
constexpr uint8_t BLE_RESULTS_PER_LOOP = 6;
constexpr uint32_t BLE_RESULT_SLICE_BUDGET_US = 4000;
// Idle Axon checks run only while wardriving and ESP-NOW are stopped.
constexpr uint16_t AXON_BLE_SCAN_INTERVAL_MS = 320;
constexpr uint16_t AXON_BLE_SCAN_WINDOW_MS = 24;
constexpr uint32_t AXON_BLE_SCAN_DURATION_SECONDS = 1;
constexpr uint32_t AXON_BLE_SCAN_PERIOD_MS = 10000;
constexpr uint32_t AXON_REPEAT_ALERT_MS = 60000;
static_assert(AXON_BLE_SCAN_WINDOW_MS < AXON_BLE_SCAN_INTERVAL_MS,
              "Axon scanning must remain low duty");
constexpr uint32_t SD_SPI_FREQUENCY_HZ = 4000000;
constexpr uint32_t SD_POWER_SETTLE_MS = 650;
constexpr uint8_t SD_INIT_ATTEMPTS_PER_SPEED = 3;
constexpr uint32_t SD_VERIFY_BYTES = 4096;
constexpr uint32_t LOG_FLUSH_INTERVAL_MS = 1000;
constexpr uint16_t LOG_FLUSH_ROW_BATCH = 32;
constexpr uint32_t DENSITY_GAUGE_MAX_COUNT = 30000;
constexpr uint32_t UI_REFRESH_MS = 250;
constexpr uint32_t DASHBOARD_ANIMATION_MS = 125;
constexpr uint32_t DISCO_LED_INTERVAL_MS = 45;
constexpr uint32_t GPS_STALE_MS = 5000;
constexpr uint32_t GPS_BAUD_PROBE_MS = 1400;
constexpr size_t GPS_UART_RX_BUFFER_BYTES = 2048;

constexpr const char *WIFI_SSID_PATH = "/wifi_ssid.txt";
constexpr const char *WIFI_PASSWORD_PATH = "/wifi_password.txt";
constexpr const char *WDG_API_KEY_PATH = "/wdg_api_key.txt";
constexpr const char *UI_THEME_PATH = "/adv_theme.txt";
constexpr const char *LED_MODE_PATH = "/adv_led.txt";
constexpr const char *SCREEN_SAVER_PATH = "/adv_saver.txt";
constexpr const char *PICKUP_WAKE_PATH = "/pickup_wake.txt";
constexpr const char *MESH_BEEP_PATH = "/mesh_beep.txt";
constexpr const char *TRIP_BEEP_PATH = "/trip_beep.txt";
constexpr const char *AXON_DETECT_PATH = "/axon_detect.txt";
constexpr const char *CONFIG_BACKUP_PATH = "/ADV_CFG.TXT";
constexpr bool ALLOW_SD_LINK_CONFIG = true;
// Public-source defaults are intentionally empty. Provision credentials locally
// through the ADV settings screen, SD files, or trusted USB maintenance
// commands; never place real credentials in this header.
constexpr const char *WIFI_SSID_FALLBACK = "";
constexpr const char *WIFI_PASSWORD_FALLBACK = "";
constexpr const char *WDG_API_KEY_FALLBACK = "";
constexpr const char *WDG_UPLOAD_HOST = "wdgwars.pl";
constexpr const char *WDG_UPLOAD_PATH = "/api/upload-csv";
constexpr const char *WDG_MESH_UPLOAD_PATH = "/endpoint/upload/";
constexpr uint16_t WDG_UPLOAD_PORT = 443;
constexpr uint32_t WIFI_CONNECT_TIMEOUT_MS = 12000;
constexpr uint32_t WIFI_FALLBACK_CONNECT_TIMEOUT_MS = 7000;
constexpr uint32_t WIFI_LINK_SCAN_DWELL_MS = 120;
constexpr uint32_t WIFI_LINK_SCAN_TIMEOUT_MS = 5000;
constexpr size_t MAX_LINK_TARGETS = 8;
constexpr uint32_t WDG_UPLOAD_TIMEOUT_MS = 60000;
constexpr uint32_t WDG_TLS_CONNECT_TIMEOUT_MS = 10000;
constexpr uint32_t WDG_TLS_TASK_STACK_BYTES = 6144;
constexpr UBaseType_t WDG_TLS_TASK_PRIORITY = 1;
constexpr uint32_t WDG_SOCKET_IO_TIMEOUT_MS = 750;
constexpr uint32_t WDG_WRITE_STALL_TIMEOUT_MS = 8000;
constexpr size_t WDG_UPLOAD_BUFFER_BYTES = 1024;
constexpr uint8_t WDG_MESH_BATCH_RECORDS = 12;
constexpr uint8_t WDG_UPLOAD_MAX_ATTEMPTS = 3;
constexpr uint32_t WDG_UPLOAD_RETRY_SECONDS = 5;
constexpr uint32_t WDG_UPLOAD_MAX_RETRY_SECONDS = 60;
constexpr bool AUTO_DELETE_UPLOADED_CSV = false;
constexpr uint32_t WIGLE_HEADER_ONLY_BYTES = 308;
constexpr size_t MAX_STORAGE_FILE_ITEMS = 64;
constexpr uint8_t STORAGE_VISIBLE_ROWS = 4;
constexpr uint8_t STORAGE_INDEX_ENTRIES_PER_LOOP = 8;
constexpr uint32_t STORAGE_INDEX_SLICE_BUDGET_US = 6000;
constexpr size_t MAX_PENDING_UPLOAD_FILES = 96;
constexpr size_t MAX_EMPTY_CLEANUP_FILES = 160;

// Power-of-two signature table used to de-dupe the active capture file.
// It stores compact address hashes, not full MAC strings.
constexpr size_t CAPTURE_SIGNATURE_SLOTS = 8192;
constexpr uint32_t LOG_ROLLOVER_COUNT = 6144;
