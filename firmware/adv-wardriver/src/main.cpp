#include <Adafruit_NeoPixel.h>
#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <BLEDevice.h>
#include <ESP_I2S.h>
#include <HWCDC.h>
#include <SD.h>
#include <SPI.h>
#include <SparkFun_BMI270_Arduino_Library.h>
#include <TinyGPSPlus.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_arduino_version.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <esp_log.h>
#include <esp_random.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <mbedtls/base64.h>
#include <mbedtls/md.h>
#include <new>
#include <memory>

#include "adv_nodes.h"
#include "node_panel.h"
#include "display_bands.h"
#include "adv_keypad.h"
#include "drive_check.h"
#include "controls.h"
#include "device_settings.h"
#include "settings_store.h"
#include "drive_panel.h"
#include "drive_alerts.h"
#include "trip_archive.h"
#include "trip_session.h"
#include "csv_batch.h"
#include "usb_report.h"
#include "axon_detector.h"
#include "config.h"
#include "node_writer.h"
#include "wdg_http.h"
#include "wdg_history.h"
#include "wdg_receipt.h"
#include "safe_cleanup.h"
#include "wdg_panel.h"
static uint32_t nodeDrive;
#include "../../common/node_auto.h"
#include "mesh_radio.h"
#include <Wire.h>
#include <sys/time.h>
extern "C" {
#include "../../common/mesh_upload.h"
#include "../../common/ui.h"
}
extern const uint8_t trustRoots[] asm("_binary_certs_x509_crt_bundle_start");
extern const uint8_t trustRootsEnd[] asm("_binary_certs_x509_crt_bundle_end");
extern const uint8_t nodeC5Bin[] asm("_binary__pio_node_c5_bin_start");
extern const uint8_t nodeC5BinEnd[] asm("_binary__pio_node_c5_bin_end");

#if SOC_USB_SERIAL_JTAG_SUPPORTED
#define USB_CONSOLE HWCDCSerial
#else
#define USB_CONSOLE Serial
#endif

class WardriverSecureClient : public WiFiClientSecure {
  public:
    void setIoTimeout(uint32_t timeoutMs) {
        setTimeout(timeoutMs);
        if (sslclient) {
            sslclient->socket_timeout = timeoutMs;
        }
    }
};

SPIClass sharedSpi(HSPI);
SPIClass displaySpi(FSPI);
Arduino_DataBus *displayBus = new Arduino_HWSPI(PIN_LCD_DC, PIN_LCD_CS, PIN_LCD_SCLK, PIN_LCD_MOSI,
                                                GFX_NOT_DEFINED, &displaySpi, true);
class AdvST7789 final : public Arduino_ST7789 {
  public:
    using Arduino_ST7789::Arduino_ST7789;
    bool begin(int32_t speed = GFX_NOT_DEFINED) override {
        _override_datamode = SPI_MODE0; // ADV works in mode 0; generic ESP32 ST7789 forces mode 3.
        return Arduino_TFT::begin(speed);
    }
};
Arduino_GFX *lcd =
    new AdvST7789(displayBus, PIN_LCD_RST, 1, true, TFT_NATIVE_W, TFT_NATIVE_H, 52, 40, 52, 40);
Arduino_Canvas_Indexed *uiCanvas = nullptr;
Arduino_GFX *gfx = lcd;
DisplayBands displayBands;
struct HardwareStats {
    uint32_t frames, skipped, rows, maxPresentUs, flushes, maxFlushUs;
} hardwareStats;
Adafruit_NeoPixel rgb(1, PIN_STATUS_RGB, NEO_GRB + NEO_KHZ800);
TinyGPSPlus gps;
HardwareSerial gpsSerial(1);
I2SClass speakerI2s(I2S_NUM_1);
bool speakerReady = false;

bool localLogActive = false;
verifiedCsv::Error localLogError = verifiedCsv::Error::None;
verifiedCsv::Batch localBatch;
const char *firstWriteIssue = nullptr;
String logPath;
String captureRowBuffer;

enum CaptureMode : uint8_t { CAPTURE_AP, CAPTURE_BT };

CaptureMode captureMode = CAPTURE_AP;
CaptureMode activeLogCaptureMode = CAPTURE_AP;
CaptureMode requestedCaptureMode = CAPTURE_AP;
bool captureChangePending = false;
uint32_t seenCaptureHashes[CAPTURE_SIGNATURE_SLOTS] = {};
uint8_t durableSignatures[(CAPTURE_SIGNATURE_SLOTS + 7) / 8] = {};
uint32_t observationCount = 0;
uint32_t scanCount = 0;
uint32_t bleScanCount = 0;
uint32_t lastUiMs = 0;
uint32_t lastScanStartedMs = 0;
uint32_t lastScanFinishedMs = 0;
uint32_t lastBleScanStartedMs = 0;
uint32_t lastBleScanFinishedMs = 0;
uint32_t lastDiscoLedMs = 0;
uint32_t lastSerialHelpMs = 0;
uint32_t lastBatterySampleMs = 0;
uint32_t lastValidBatteryMs = 0;
uint16_t batteryMillivolts = 0;
uint32_t lastWifiProgressLogMs = 0;
uint8_t discoHue = 0;
bool scanRunning = false;
volatile bool bleScanRunning = false;
volatile bool bleResultsReady = false;
volatile bool bleScanCancelled = false;
bool sdReady = false;
struct SdCapacity {
    uint64_t total = 0;
    uint64_t used = 0;
};

bool readSdCapacity(SdCapacity &capacity) {
    if (!sdReady) {
        capacity = {};
        return false;
    }
    for (uint8_t attempt = 0; attempt < 3; ++attempt) {
        uint64_t total = SD.totalBytes();
        uint64_t used = SD.usedBytes();
        if (total && used <= total) {
            capacity.total = total;
            capacity.used = used;
            return true;
        }
        delay(5);
    }
    capacity = {};
    return false;
}
bool gpsPortReady = false;
bool uploadMode = false;
bool sdWriteBusy = false;
bool sdWriteError = false;
drive::Check lastCheck = drive::Check::Ready;
bool showDriveCheck = false;
bool bootCheck = false;
uint32_t checkedFreeMiB;
bool wardriveStarted = false;
bool serialDumpLockout = false;
bool wardriveManualPaused = false;
controls::KeyLock keyLock;
controls::Reset resetCause = controls::Reset::Normal;
bool showRecovery = false;
bool settingsRecoveryError = false;
controls::Prompt forgetPrompt;
controls::Prompt filePrompt;
bool uploadRequested = false;
bool uploadRunning = false;
bool uploadCancelRequested = false;
uint32_t sdInitFrequencyHz = 0;
drivePanel::Motion dashboardMotion;
bool displaySleeping = false;
BMI270 imu;
bool imuReady = false;
bool sleepAccelValid = false;
float sleepAccelX = 0, sleepAccelY = 0, sleepAccelZ = 0;
uint32_t lastImuPickupPollMs = 0;
uint32_t pickupMotionMs = 0;
uint32_t pickupPoseMs = 0;
int latestNetworkCount = 0;
int latestBleDeviceCount = 0;
uint32_t totalApCount = 0;
uint32_t interpolatedNodeRows = 0;
uint32_t totalBtCount = 0;
uint32_t currentLogObservationCount = 0;
size_t expectedLogBytes = 0;
uint32_t dedupeSignatureCount = 0;
uint32_t duplicateApCount = 0;
uint32_t duplicateBtCount = 0;
uint32_t scanStartFailureCount = 0;
uint32_t bleScanStartFailureCount = 0;
uint32_t bleScanTimeoutCount = 0;
uint32_t bleResultProcessingStartedMs = 0;
uint32_t lastBleResultProcessingMs = 0;
uint32_t maxBleResultProcessingMs = 0;
uint32_t activeGpsBaud = GPS_FALLBACK_BAUD;
uint32_t activeLogFileOrdinal = 0;
using WdgResult = wdg::Result;
wdg::Totals uploadTotals;
int uploadLastHttpStatus = 0;
uint8_t lastWifiDisconnectReason = 0;
uint32_t lastWifiDisconnectMs = 0;
uint8_t firstWifiJoinFailureReason = 0;
uint32_t firstWifiJoinFailureMs = 0;
bool sawWifiDisconnect = false;
bool wifiJoinActive = false;
uint8_t captureChannelPlanIndex = 0;
uint8_t currentScanChannel = 0;
uint32_t lastClusterScanEpoch = UINT32_MAX;
uint8_t channelNetworkCounts[11] = {};
uint32_t channelNewHitMs[11] = {};
bool wifiResultsProcessing = false;
int wifiPendingNetworkCount = 0;
int wifiPendingResultIndex = 0;
uint8_t wifiPendingChannel = 0;
uint32_t wifiPendingNewCount = 0;
BLEScan *bleScan = nullptr;
bool bleReady = false;
BLEScanResults *blePendingResults = nullptr;
int blePendingResultIndex = 0;
uint32_t blePendingNewCount = 0;
bool bleResultsProcessing = false;
bool bleLowDutyProfile = false;
bool axonScanCycle = false;
uint32_t lastAxonScanFinishedMs = 0;
uint32_t axonScanCount = 0;
uint32_t axonDetectionCount = 0;

enum LedMode : uint8_t { LED_STATUS, LED_OFF, LED_RAINBOW, LED_MODE_COUNT };

enum SettingsRow : uint8_t {
    SETTINGS_WIFI,
    SETTINGS_PASSWORD,
    SETTINGS_DISPLAY,
    SETTINGS_THEME,
    SETTINGS_LED,
    SETTINGS_SAVER,
    SETTINGS_PICKUP_WAKE,
    SETTINGS_MESH_BEEP,
    SETTINGS_TRIP_BEEP,
    SETTINGS_AXON_DETECT,
    SETTINGS_CONFIG,
    SETTINGS_FORGET,
    SETTINGS_ROW_COUNT
};

uint8_t uiTheme = 0;
constexpr uint8_t UI_THEME_COUNT = deviceSettings::themeCount;
static_assert(LED_MODE_COUNT == deviceSettings::ledCount, "Check LED backup values");
uint8_t displayMode = 0;
bool backlightPwm = false;
bool backlightFallback = false;
LedMode ledMode = LED_RAINBOW;
uint8_t screenSaverOption = 0;
bool pickupWakeEnabled = true;
bool meshMessageBeeps = true;
bool tripBeeps = false;
driveAlerts::Policy tripAlerts;
driveAlerts::Warning tripWarning = driveAlerts::Warning::None;
bool axonDetectionEnabled = true;
uint8_t settingsSelection = 0;
bool settingsEditing = false;
bool keyboardShiftPressed = false;
uint32_t lastUserInputMs = 0;
String settingsSsid;
String settingsPassword;
String settingsEditValue;
String settingsNotice;

// Raw track points live only in RAM while a trip is active.
struct TripTrack {
    uint32_t startedMs = 0, lastTrackMs = 0;
    double distanceMeters = 0, lastLatitude = 0, lastLongitude = 0;
    bool hasTrackPoint = false;
} trip;

triplog::Session<triplog::Archive> trips;

void failTripWrite(const char *reason) {
    if (!trips.live() && !trips.finishing()) return;
    if (!firstWriteIssue) {
        firstWriteIssue = reason;
        Serial.printf("ADV_WRITE first=%s\n", reason);
    }
    trips.writeFailed();
}

uint64_t tripTimeMs() { return uint64_t(esp_timer_get_time()) / 1000; }

triplog::Sample tripSample() {
    uint32_t distance = trip.distanceMeters >= UINT32_MAX ? UINT32_MAX :
                        uint32_t(trip.distanceMeters + 0.5);
    return {tripTimeMs(), meshRadioStatus().logged,
            duplicateApCount + duplicateBtCount + advNodesStatus().duplicates, distance};
}

// Revisit the three non-overlapping 2.4 GHz channels more often while still
// sweeping every North American channel. This is tuned for a moving receiver.
constexpr uint8_t CAPTURE_CHANNEL_PLAN[] = {
    1, 2, 6, 3, 11, 4, 1, 5, 6, 7, 11, 8, 1, 9, 6, 10, 11,
};

enum UploadState : uint8_t {
    UPLOAD_IDLE,
    UPLOAD_CONNECTING,
    UPLOAD_SENDING,
    UPLOAD_DONE,
    UPLOAD_ERROR
};

UploadState uploadState = UPLOAD_IDLE;
String uploadStatusText = "IDLE";

struct CsvStats {
    bool ok = false;
    uint32_t bytes = 0;
    uint32_t lines = 0;
    uint32_t rows = 0;
    uint32_t rowsWithCoords = 0;
};

struct LogStats {
    bool sdOk = false;
    bool dirOk = false;
    uint32_t files = 0;
    uint32_t bytes = 0;
    uint32_t rows = 0;
    uint32_t rowsWithCoords = 0;
    String largestPath;
    CsvStats largestFile;
};

struct ButtonState {
    const char *name = "";
    int pin = -1;
    bool lastRawPressed = false;
    bool pressed = false;
    bool longReported = false;
    bool releasedEvent = false;
    uint32_t rawChangedMs = 0;
    uint32_t pressedMs = 0;
    uint32_t releasedHoldMs = 0;
};

struct LinkConfig {
    String ssid;
    String password;
    String apiKey;
};

struct LinkTarget {
    bool found = false;
    int rssi = -127;
    int channel = 0;
    wifi_auth_mode_t auth = WIFI_AUTH_OPEN;
    uint8_t bssid[6] = {};
};

struct TlsConnectJob {
    NetworkClientSecure *client = nullptr;
    const char *host = nullptr;
    uint16_t port = 0;
    uint32_t timeoutMs = 0;
    volatile bool done = false;
    volatile int result = 0;
    volatile UBaseType_t stackHighWater = 0;
};

LinkTarget linkTargets[MAX_LINK_TARGETS];
size_t linkTargetCount = 0;
TlsConnectJob tlsConnectJob;

struct StorageFileItem {
    String path;
    String name;
    uint32_t bytes = 0;
    WdgResult receipt = WdgResult::Pending;
};

struct HistoryPanel {
    bool open = false;
    String path;
    WdgResult state = WdgResult::Pending;
    wdg::UploadRecord record;
    const char *message = nullptr;
    bool verifiable() const { return path.endsWith(".CSV") && record.canVerify(); }
} historyPanel;

using UploadCandidate = wdg::Candidate;
using UploadQueueStats = wdg::QueueStats;

enum StorageAction : uint8_t { STORAGE_ACTION_UPLOAD, STORAGE_ACTION_DELETE };

struct Cleanup {
    enum Step { Idle, Scanning, Preview, Removing, Done } step = Idle;
    File dir;
    std::unique_ptr<safeCleanup::Candidate[]> items;
    controls::Prompt prompt;
    size_t capacity = 0, count = 0, processed = 0;
    uint32_t checked = 0, removed = 0, receiptsLeft = 0, failed = 0;
    uint64_t bytes = 0;
    bool cancel = false;
    bool active() const { return step != Idle; }
    bool working() const { return step == Scanning || step == Removing; }
} cleanup;

StorageFileItem storageFiles[MAX_STORAGE_FILE_ITEMS];
UploadCandidate uploadCandidates[MAX_PENDING_UPLOAD_FILES];
File storageIndexDir;
size_t storageFileCount = 0;
size_t storageSelectedIndex = 0;
size_t storageTopIndex = 0;
size_t storageUploadedMarkerCount = 0;
uint32_t storageIndexEntries = 0;
uint32_t storageIndexHeaderOnly = 0;
uint32_t storageIndexStartedMs = 0;
bool storageIndexRunning = false;
bool storageIndexStartPending = false;
bool storageListDirty = true;
String filePromptPath;
uint32_t filePromptBytes = 0;
wdg::FileId filePromptId;
StorageAction storageAction = STORAGE_ACTION_UPLOAD;
String storageNotice = "";
uint32_t storageNoticeMs = 0;

constexpr uint16_t COLOR_BLACK = 0x0000;
uint16_t COLOR_BLUE = 0x029F;
uint16_t COLOR_DARK_GRAY = 0x18E3;
constexpr uint16_t COLOR_RED = 0xF900;
constexpr uint16_t COLOR_GREEN = 0x66E7;
uint16_t COLOR_CYAN = 0x05FF;
uint16_t COLOR_MAGENTA = 0xF81F;
constexpr uint16_t COLOR_ORANGE = 0xFC60;
constexpr uint16_t COLOR_YELLOW = 0xFEE0;
constexpr uint16_t COLOR_WHITE = 0xFFFF;
uint16_t COLOR_PANEL = 0x1082;
constexpr uint16_t COLOR_FIELD_BG = 0x0000;
constexpr uint16_t COLOR_FIELD_LINE = 0x0808;
constexpr uint16_t COLOR_TILE_BG = 0x0004;
constexpr uint16_t COLOR_TILE_EDGE = 0x1011;
constexpr uint16_t COLOR_TEXT_WARM = 0xEFFF;
uint16_t COLOR_TEXT_MUTED = 0x535F;
uint16_t COLOR_AP_ACCENT = 0x97E0;
uint16_t COLOR_BT_ACCENT = 0x4D7F;
constexpr uint16_t COLOR_SAT_ACCENT = 0xF0B5;
constexpr uint16_t COLOR_GPS_ACCENT = 0xAFE0;
constexpr uint16_t COLOR_SD_ACCENT = 0x981F;
constexpr uint16_t COLOR_REC_ACCENT = 0xF81F;
constexpr uint16_t COLOR_ALERT_ACCENT = 0xF800;

char SD_TEST_PATH[40];

enum StatusIcon : uint8_t {
    STATUS_REC,
    STATUS_SD,
    STATUS_GPS,
    STATUS_WIFI,
    STATUS_UPLOAD,
    STATUS_ERROR
};

enum UiScreen : uint8_t {
    SCREEN_DASHBOARD,
    SCREEN_NODES,
    SCREEN_GPS,
    SCREEN_STORAGE,
    SCREEN_UPLOADS,
    SCREEN_SETTINGS,
    SCREEN_MESH,
    SCREEN_TRIP_STATS,
    SCREEN_MODES,
    SCREEN_AXON
};

struct AxonRecent {
    char name[19] = {};
    char mac[18] = {};
    int16_t rssi = -127;
    uint8_t evidence = AXON_EVIDENCE_NONE;
    uint16_t hits = 0;
    uint32_t seenMs = 0;
};

AxonRecent axonRecent[3] = {};
uint8_t axonRecentCount = 0;

struct MeshRecent {
    char name[19];
    char id[9];
    char role;
    int16_t rssi;
    float snr;
    uint8_t hops;
    bool wdgEligible;
    uint32_t seenMs;
};

MeshRecent meshRecent[3] = {};
uint8_t meshRecentCount = 0;

struct MeshChatRecent {
    char text[97];
    char channel[32];
    uint32_t timestamp;
    uint8_t hops;
    uint8_t repeatersHeard;
    uint8_t channelIndex;
    bool outgoing;
};

MeshChatRecent meshChatRecent[3] = {};
uint8_t meshChatRecentCount = 0;
constexpr uint8_t meshLineCount(size_t length) {
    return (length + 38) / 39;
}
static_assert(meshLineCount(39) == 1 && meshLineCount(40) == 2,
              "Mesh text must wrap after 39 characters");
bool meshEditing = false;
bool meshJoiningChannel = false;
uint8_t meshSelectedChannel = 0;
String meshDraft;
String meshNotice;

ButtonState startStopButton = {"START_STOP", PIN_BUTTON_START_STOP};
UiScreen activeScreen = SCREEN_DASHBOARD;
uint8_t modesSelection = 0;
bool pageMenuOpen = false;
bool confirmNodeUpdate = false;
bool showNodeDetail = false, releaseNodeLink = false;
uint8_t selectedNodeRow = 0, pendingNode = 0;
uint32_t nodePromptMs = 0, nodeNoticeMs = 0;
const char *nodeNotice = nullptr;
uint8_t pageMenuSelection = 0;
node_auto_state nodeAutoState = {};
LogStats cachedLogStats;
uint32_t cachedLogStatsMs = 0;
bool cachedLogStatsValid = false;

String entryPath(const char *dirPath, const char *name);
bool ensureLogFile();

void refreshUi(bool force = false);
void invalidateUi();
void updateBattery();
void initStorage();
void feedGps();
drive::Check checkDrive(bool preview);
void startWardrive();
void serviceTrip();
void stopWardrive(bool manual);
LogStats readLogStats();
void printSdLogSummary();
void handleScanResults(int networkCount);
void serviceWifiResults();
void serviceUploadRequest();
void serviceBusyWork(bool refreshDisplay = true);
void serviceMeshRadio();
void testWifiLink();
LinkConfig loadLinkConfig();
bool connectUploadWifi(const String &ssid, const String &password);
bool connectUploadWifi(const String &ssid, const String &password, const LinkTarget &target);
const char *wifiReasonName(uint8_t reason);
uint8_t meaningfulWifiFailureReason();
LinkTarget scanForLinkSsid(const String &ssid);
void invalidateStorageList();
void setStorageNotice(const String &notice);
String fileNameFromPath(const String &path);
void openUploadHistory();
void verifyUploadHistory();
void loadStorageFileList(bool force = false);
void serviceStorageFileIndex();
void moveStorageSelection(int delta);
void askFileAction(StorageAction action);
void handleFilePrompt(char key);
bool maintenanceReady();
void beginCleanup();
void handleCleanupKey(char key);
void serviceCleanup();
void drawCleanup();
void uploadSelectedStorageFile();
void deleteSelectedStorageFile();
size_t collectPendingWdgFiles(UploadQueueStats &stats);
void printUploadQueueSummary();
void prepareForUpload();
WdgResult uploadCsvToWdg(const String &csvPath, const String &apiKey);
WdgResult uploadMeshToWdg(const String &meshPath, const String &apiKey);
void setDisplayAwake(bool awake);
void finalizeActiveLogFile();
void stopCaptureScan();
void initWifiScanner();
void initBleScanner();
void shutdownBleScanner();
void restoreCaptureRadio();
void releaseUiFramebuffer();
void restoreUiFramebuffer();
void toggleCaptureMode();
bool toggleNodeMode();
void serviceNodeAutoDetect();
void serviceBleResults();
void serviceBleWatchdog();
void serviceAxonDetector();
void printBleStatus();
void loadUiSettings();
void clearSettingsCache();
void recoverSettings();
void handleForget(char key);
void applyTheme();
void serviceScreenSaver();
bool handleSettingsKey(char key);
bool saveConfigBackup();
bool restoreConfigBackup();
void updateTripTrack();
void drawBootScreen(const char *status);
const char *themeName();
const char *ledModeName();
const char *screenSaverName();
bool provisionSdCredential(const char *name, const char *path, const String &value,
                           size_t maxLength, bool allowEmpty = false);

const char *captureModeName(CaptureMode mode) {
    return mode == CAPTURE_BT ? "BT" : "AP";
}

uint32_t fnv1aSignature(const uint8_t *value, size_t length, uint32_t seed) {
    uint32_t hash = 2166136261UL ^ seed;
    for (size_t i = 0; i < length; ++i) {
        hash ^= value[i];
        hash *= 16777619UL;
    }

    // Zero marks an empty slot in the signature table.
    return hash == 0 ? 1 : hash;
}

bool signatureKnown(const uint32_t *table, size_t slots, uint32_t hash) {
    if (localBatch.contains(hash)) return true;
    size_t index = hash & (slots - 1);
    for (size_t probe = 0; probe < slots; ++probe) {
        uint32_t current = table[index];
        if (current == hash) {
            return true;
        }
        if (current == 0) {
            return false;
        }
        index = (index + 1) & (slots - 1);
    }

    return true;
}

bool commitSignature(uint32_t *table, size_t slots, uint32_t hash) {
    size_t index = hash & (slots - 1);
    for (size_t probe = 0; probe < slots; ++probe) {
        if (table[index] == hash) {
            return true;
        }
        if (table[index] == 0) {
            table[index] = hash;
            return true;
        }
        index = (index + 1) & (slots - 1);
    }

    return false;
}

uint32_t apSignature(const uint8_t *bssid) {
    return fnv1aSignature(bssid, 6, 0xA911B551UL);
}

uint32_t btSignature(const uint8_t *address) {
    return fnv1aSignature(address, ESP_BD_ADDR_LEN, 0xB1E70000UL);
}

void resetCaptureDedupe() {
    memset(durableSignatures, 0, sizeof(durableSignatures));
    memset(seenCaptureHashes, 0, sizeof(seenCaptureHashes));
    dedupeSignatureCount = 0;
}

void appendCsvEscapedSanitized(String &target, const char *value, size_t valueLength,
                               size_t maxLength) {
    bool quote = false;
    size_t outputLength = 0;
    bool replacedLast = false;
    for (size_t i = 0; i < valueLength && outputLength < maxLength; ++i) {
        uint8_t c = static_cast<uint8_t>(value[i]);
        if (c == 0) {
            break;
        }
        if (c >= 0x20 && c <= 0x7E) {
            quote = quote || c == ',' || c == '"';
            ++outputLength;
            replacedLast = false;
        } else if (!replacedLast) {
            ++outputLength;
            replacedLast = true;
        }
    }

    if (quote) {
        target += '"';
    }
    outputLength = 0;
    replacedLast = false;
    for (size_t i = 0; i < valueLength && outputLength < maxLength; ++i) {
        uint8_t c = static_cast<uint8_t>(value[i]);
        if (c == 0) {
            break;
        }
        if (c >= 0x20 && c <= 0x7E) {
            if (c == '"') {
                target += '"';
            }
            target += static_cast<char>(c);
            ++outputLength;
            replacedLast = false;
        } else if (!replacedLast) {
            target += '?';
            ++outputLength;
            replacedLast = true;
        }
    }
    if (quote) {
        target += '"';
    }
}

void appendCsvEscapedSanitized(String &target, const String &value, size_t maxLength) {
    appendCsvEscapedSanitized(target, value.c_str(), value.length(), maxLength);
}

String authModeName(wifi_auth_mode_t auth) {
    switch (auth) {
    case WIFI_AUTH_OPEN:
        return "OPEN";
    case WIFI_AUTH_WEP:
        return "WEP";
    case WIFI_AUTH_WPA_PSK:
        return "WPA";
    case WIFI_AUTH_WPA2_PSK:
        return "WPA2";
    case WIFI_AUTH_WPA_WPA2_PSK:
        return "WPA/WPA2";
    case WIFI_AUTH_WPA2_ENTERPRISE:
        return "WPA2-EAP";
    case WIFI_AUTH_WPA3_PSK:
        return "WPA3";
    case WIFI_AUTH_WPA2_WPA3_PSK:
        return "WPA2/WPA3";
    default:
        return "UNKNOWN";
    }
}

const char *wigleAuthMode(wifi_auth_mode_t auth) {
    switch (auth) {
    case WIFI_AUTH_OPEN:
        return "[OPEN]";
    case WIFI_AUTH_WEP:
        return "[WEP]";
    case WIFI_AUTH_WPA_PSK:
        return "[WPA_PSK]";
    case WIFI_AUTH_WPA2_PSK:
        return "[WPA2_PSK]";
    case WIFI_AUTH_WPA_WPA2_PSK:
        return "[WPA_WPA2_PSK]";
    case WIFI_AUTH_WPA2_ENTERPRISE:
        return "[WPA2_ENTERPRISE]";
    case WIFI_AUTH_WPA3_PSK:
        return "[WPA3_PSK]";
    case WIFI_AUTH_WPA2_WPA3_PSK:
        return "[WPA2_WPA3_PSK]";
    default:
        return "[UNKNOWN]";
    }
}

int wifiFrequencyMhz(int channel) {
    if (channel == 14) {
        return 2484;
    }
    if (channel >= 1 && channel <= 13) {
        return 2407 + channel * 5;
    }
    if (channel >= 32 && channel <= 177)
        return 5000 + channel * 5;
    return 0;
}

bool gpsHasFreshFix() {
    return gps.location.isValid() && gps.location.age() < GPS_STALE_MS && gps.date.isValid() &&
           gps.date.age() < GPS_STALE_MS && gps.time.isValid() && gps.time.age() < GPS_STALE_MS;
}

uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

uint16_t blendColor(uint16_t a, uint16_t b, float t) {
    t = constrain(t, 0.0f, 1.0f);
    uint8_t ar = ((a >> 11) & 0x1F) << 3;
    uint8_t ag = ((a >> 5) & 0x3F) << 2;
    uint8_t ab = (a & 0x1F) << 3;
    uint8_t br = ((b >> 11) & 0x1F) << 3;
    uint8_t bg = ((b >> 5) & 0x3F) << 2;
    uint8_t bb = (b & 0x1F) << 3;
    return rgb565(ar + (br - ar) * t, ag + (bg - ag) * t, ab + (bb - ab) * t);
}

String displayCount(uint32_t value) {
    if (value < 100) {
        char text[4];
        snprintf(text, sizeof(text), "%02lu", static_cast<unsigned long>(value));
        return String(text);
    }

    char text[12];
    snprintf(text, sizeof(text), "%lu", static_cast<unsigned long>(value));
    return String(text);
}

int satelliteCount() {
    if (!gps.satellites.isValid()) {
        return 0;
    }
    return static_cast<int>(gps.satellites.value());
}

void appendTimestampUtc(String &target) {
    char stamp[24];
    if (gps.date.isValid() && gps.time.isValid()) {
        snprintf(stamp, sizeof(stamp), "%04d-%02d-%02d %02d:%02d:%02d", gps.date.year(),
                 gps.date.month(), gps.date.day(), gps.time.hour(), gps.time.minute(),
                 gps.time.second());
    } else {
        uint32_t seconds = millis() / 1000;
        snprintf(stamp, sizeof(stamp), "uptime:%lu", static_cast<unsigned long>(seconds));
    }
    target += stamp;
}

uint32_t gpsEpochUtc() {
    if (!gps.date.isValid() || !gps.time.isValid())
        return 0;
    int year = gps.date.year();
    unsigned month = gps.date.month();
    unsigned day = gps.date.day();
    year -= month <= 2;
    int era = (year >= 0 ? year : year - 399) / 400;
    unsigned yearOfEra = static_cast<unsigned>(year - era * 400);
    unsigned dayOfYear = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    unsigned dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
    int64_t days = static_cast<int64_t>(era) * 146097 + dayOfEra - 719468;
    if (days < 0)
        return 0;
    return static_cast<uint32_t>(days * 86400 + gps.time.hour() * 3600 + gps.time.minute() * 60 +
                                 gps.time.second());
}

void applyTheme() {
    if (uiTheme == 1) { // Amber
        COLOR_BLUE = 0x6A00;
        COLOR_DARK_GRAY = 0x4208;
        COLOR_CYAN = 0xFEC0;
        COLOR_MAGENTA = 0xFD20;
        COLOR_PANEL = 0x20E0;
        COLOR_TEXT_MUTED = 0x8C40;
        COLOR_AP_ACCENT = 0xFFE0;
        COLOR_BT_ACCENT = 0xFBE0;
    } else if (uiTheme == 2) { // Matrix
        COLOR_BLUE = 0x0320;
        COLOR_DARK_GRAY = 0x0200;
        COLOR_CYAN = 0x07E0;
        COLOR_MAGENTA = 0xAFE5;
        COLOR_PANEL = 0x0100;
        COLOR_TEXT_MUTED = 0x0360;
        COLOR_AP_ACCENT = 0x87F0;
        COLOR_BT_ACCENT = 0x05A0;
    } else if (uiTheme == 3) { // Ocean
        COLOR_BLUE = 0x0252;
        COLOR_DARK_GRAY = 0x08E6;
        COLOR_CYAN = 0x06BF;
        COLOR_MAGENTA = 0xA2DF;
        COLOR_PANEL = 0x00E7;
        COLOR_TEXT_MUTED = 0x6CB5;
        COLOR_AP_ACCENT = 0x3FB7;
        COLOR_BT_ACCENT = 0x939F;
    } else if (uiTheme == 4) { // Sunset
        COLOR_BLUE = 0x80E9;
        COLOR_DARK_GRAY = 0x30A4;
        COLOR_CYAN = 0xFDA6;
        COLOR_MAGENTA = 0xFA90;
        COLOR_PANEL = 0x2864;
        COLOR_TEXT_MUTED = 0xC3CF;
        COLOR_AP_ACCENT = 0xFEEB;
        COLOR_BT_ACCENT = 0xFB6B;
    } else { // Neon
        COLOR_BLUE = 0x029F;
        COLOR_DARK_GRAY = 0x18E3;
        COLOR_CYAN = 0x05FF;
        COLOR_MAGENTA = 0xF81F;
        COLOR_PANEL = 0x1082;
        COLOR_TEXT_MUTED = 0x535F;
        COLOR_AP_ACCENT = 0x97E0;
        COLOR_BT_ACCENT = 0x4D7F;
    }
    invalidateUi();
}

uint32_t lastRgb = UINT32_MAX;
void writeRgb(uint32_t color) {
    if (displaySleeping || lastRgb == color) return;
    rgb.setPixelColor(0, color);
    rgb.show();
    lastRgb = color;
}
void setRgb(uint8_t r, uint8_t g, uint8_t b) {
    writeRgb(rgb.Color(r, g, b));
}

uint32_t colorWheel(uint8_t pos) {
    struct LedColor {
        uint8_t r;
        uint8_t g;
        uint8_t b;
    };
    constexpr LedColor palette[] = {
        {236, 0, 142},
        {150, 255, 0},
        {0, 156, 255},
        {160, 0, 255},
    };
    constexpr uint8_t steps = 64;
    uint8_t segment = (pos / steps) % 4;
    uint8_t next = (segment + 1) % 4;
    uint8_t local = pos % steps;
    uint8_t r =
        palette[segment].r + ((int16_t)palette[next].r - palette[segment].r) * local / steps;
    uint8_t g =
        palette[segment].g + ((int16_t)palette[next].g - palette[segment].g) * local / steps;
    uint8_t b =
        palette[segment].b + ((int16_t)palette[next].b - palette[segment].b) * local / steps;
    return rgb.Color(r, g, b);
}

void updateDiscoLed() {
    if (displaySleeping) return; // GPIO38 also powers the RGB LED.
    uint32_t now = millis();
    if (lastDiscoLedMs && now - lastDiscoLedMs < DISCO_LED_INTERVAL_MS) {
        return;
    }

    lastDiscoLedMs = now;
    if (displayMode || ledMode == LED_OFF) {
        setRgb(0, 0, 0);
    } else if (ledMode == LED_STATUS) {
        if (sdWriteError || (wardriveStarted && tripWarning == driveAlerts::Warning::Storage))
            setRgb(48, 0, 0);
        else if (wardriveStarted && tripWarning != driveAlerts::Warning::None)
            setRgb(36, 14, 0);
        else if (uploadRunning)
            setRgb(0, 20, 48);
        else if (wardriveStarted)
            setRgb(0, 48, 6);
        else
            setRgb(32, 10, 0);
    } else {
        writeRgb(colorWheel(discoHue++));
    }
}

void setupBacklight() {
    pinMode(PIN_LCD_BL, OUTPUT);
    digitalWrite(PIN_LCD_BL, HIGH);
    setDisplayAwake(true);
}

void writeBacklight(uint8_t brightness) {
    // GPIO38 also powers the RGB indicator. Blank the LED first, retain
    // its saved mode and restore it only after returning to steady power.
    if (brightness && brightness < 255) {
        setRgb(0, 0, 0);
        // Match the ADV backlight frequency used by M5GFX.
        if (!backlightPwm) backlightPwm = ledcAttach(PIN_LCD_BL, 256, 8);
        if (backlightPwm && ledcWrite(PIN_LCD_BL, brightness)) {
            backlightFallback = false;
            return;
        }
    }
    if (backlightPwm) {
        ledcDetach(PIN_LCD_BL);
        backlightPwm = false;
        lastRgb = UINT32_MAX;
    }
    pinMode(PIN_LCD_BL, OUTPUT);
    digitalWrite(PIN_LCD_BL, brightness ? HIGH : LOW);
    backlightFallback = brightness && brightness < 255;
}

bool readImu(float &ax, float &ay, float &az, float &gx, float &gy, float &gz) {
    if (!imuReady || imu.getSensorData() != BMI2_OK)
        return false;
    ax = imu.data.accelX;
    ay = imu.data.accelY;
    az = imu.data.accelZ;
    gx = imu.data.gyroX;
    gy = imu.data.gyroY;
    gz = imu.data.gyroZ;
    return isfinite(ax) && isfinite(ay) && isfinite(az) && isfinite(gx) && isfinite(gy) &&
           isfinite(gz);
}

void initImu() {
    uint8_t address = 0;
    for (uint8_t candidate : {BMI2_I2C_PRIM_ADDR, BMI2_I2C_SEC_ADDR}) {
        Wire.beginTransmission(candidate);
        if (Wire.endTransmission() == 0) {
            address = candidate;
            break;
        }
    }
    imuReady = address && imu.beginI2C(address, Wire) == BMI2_OK;
    Serial.printf("ADV IMU=%s address=0x%02x\n", imuReady ? "ready" : "unavailable", address);
}

void setDisplayAwake(bool awake) {
    if (awake) {
        if (displaySleeping) {
            lastRgb = UINT32_MAX;
            displayBands.invalidate();
        }
        writeBacklight(controls::brightness(displayMode));
        displaySleeping = false;
        sleepAccelValid = false;
        pickupMotionMs = pickupPoseMs = 0;
        return;
    }

    if (!displaySleeping) {
        gfx->fillScreen(COLOR_BLACK);
        gfx->flush();
        setRgb(0, 0, 0);
        writeBacklight(0);
        displaySleeping = true;
        float gx, gy, gz;
        sleepAccelValid = readImu(sleepAccelX, sleepAccelY, sleepAccelZ, gx, gy, gz);
        pickupMotionMs = pickupPoseMs = 0;
        dashboardMotion = {};
    }
}

void servicePickupWake() {
    uint32_t now = millis();
    if (!ui_pickup_wake_active(pickupWakeEnabled, displaySleeping, imuReady) ||
        now - lastImuPickupPollMs < IMU_PICKUP_POLL_MS)
        return;
    lastImuPickupPollMs = now;
    float ax, ay, az, gx, gy, gz;
    if (!readImu(ax, ay, az, gx, gy, gz))
        return;
    if (!sleepAccelValid) {
        sleepAccelX = ax;
        sleepAccelY = ay;
        sleepAccelZ = az;
        sleepAccelValid = true;
        return;
    }
    if (ui_pickup_motion_detected(ax, ay, az, gx, gy, gz, IMU_PICKUP_ACCEL_MIN_SQUARED,
                                  IMU_PICKUP_ACCEL_MAX_SQUARED, IMU_PICKUP_GYRO_SQUARED)) {
        pickupMotionMs = now;
    }
    bool armed = pickupMotionMs && now - pickupMotionMs <= IMU_PICKUP_MOTION_WINDOW_MS;
    bool changed = ui_pickup_pose_changed(sleepAccelX, sleepAccelY, sleepAccelZ, ax, ay, az,
                                          IMU_PICKUP_COS_SQUARED);
    if (!armed || !changed)
        pickupPoseMs = 0;
    else if (!pickupPoseMs)
        pickupPoseMs = now;
    else if (now - pickupPoseMs >= IMU_PICKUP_HOLD_MS) {
        lastUserInputMs = now;
        setDisplayAwake(true);
        refreshUi(true);
        Serial.println("Display wake: sustained pickup motion");
    }
}

void serviceScreenSaver() {
    if (advNodesUpdateStatus().active) {
        lastUserInputMs = millis();
        if (displaySleeping) setDisplayAwake(true);
        return;
    }
    servicePickupWake();
    uint32_t timeout = ui_saver_timeout_ms(screenSaverOption);
    if (!displaySleeping && !uploadRunning && timeout && millis() - lastUserInputMs >= timeout) {
        setDisplayAwake(false);
    }
}

AdvKeypad keypad;
bool keyboardRegister(uint8_t reg, uint8_t value) {
    Wire.beginTransmission(0x34);
    Wire.write(reg);
    Wire.write(value);
    return Wire.endTransmission() == 0;
}
int keyboardRead(uint8_t reg) {
    Wire.beginTransmission(0x34);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0 || Wire.requestFrom(0x34, 1) != 1)
        return -1;
    return Wire.read();
}
void initButtons() {
    pinMode(startStopButton.pin, INPUT_PULLUP);
    startStopButton.pressed = startStopButton.lastRawPressed =
        digitalRead(startStopButton.pin) == LOW;
    startStopButton.rawChangedMs = millis();
    Wire.begin(8, 9, 100000);
    Wire.setTimeOut(10);
    pinMode(PIN_KEYBOARD_INT, INPUT_PULLUP);
    keypad.begin(millis(), keyboardRead, keyboardRegister);
    Serial.printf("ADV keyboard=%s\n", keypad.ready ? "ready" : "unavailable");
}

void serviceG0Button() {
    bool rawPressed = digitalRead(startStopButton.pin) == LOW;
    uint32_t now = millis();
    if (rawPressed != startStopButton.lastRawPressed) {
        startStopButton.lastRawPressed = rawPressed;
        startStopButton.rawChangedMs = now;
    }
    if (rawPressed == startStopButton.pressed ||
        now - startStopButton.rawChangedMs < BUTTON_DEBOUNCE_MS)
        return;
    startStopButton.pressed = rawPressed;
    if (!rawPressed)
        return;

    lastUserInputMs = now;
    if (displaySleeping) {
        setDisplayAwake(true);
        refreshUi(true);
        return;
    }
    if (keyLock.locked || keyLock.latched || showRecovery || forgetPrompt.open || filePrompt.open ||
        cleanup.active() || pageMenuOpen || settingsEditing || meshEditing ||
        advNodesUpdateStatus().active || confirmNodeUpdate) return;
    if (ui_go_starts_wardrive(gpsHasFreshFix(), wardriveStarted)) {
        startWardrive();
    } else {
        refreshUi(true);
    }
}

bool speakerRegister(uint8_t reg, uint8_t value) {
    Wire.beginTransmission(0x18);
    Wire.write(reg);
    Wire.write(value);
    return Wire.endTransmission() == 0;
}

void initSpeaker() {
    static const uint8_t codec[][2] = {
        {0x00, 0x80}, {0x01, 0xB5}, {0x02, 0x18}, {0x0D, 0x01},
        {0x12, 0x00}, {0x13, 0x10}, {0x32, 0xBF}, {0x37, 0x08},
    };
    speakerI2s.setPins(PIN_SPEAKER_BCLK, PIN_SPEAKER_WS, PIN_SPEAKER_DATA);
    speakerReady =
        speakerI2s.begin(I2S_MODE_STD, 16000, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
    for (auto &entry : codec)
        speakerReady &= speakerRegister(entry[0], entry[1]);
    Serial.printf("ADV speaker=%s\n", speakerReady ? "ready" : "unavailable");
}

void beepShortChirp() {
    if (!speakerReady)
        return;
    constexpr uint32_t sampleRate = 16000;
    constexpr uint32_t frequency = 2800;
    constexpr uint32_t frames = sampleRate * 60 / 1000;
    int16_t samples[64 * 2];
    uint32_t writtenFrames = 0;
    while (writtenFrames < frames) {
        uint32_t count = min<uint32_t>(64, frames - writtenFrames);
        for (uint32_t i = 0; i < count; ++i) {
            float phase = 2.0f * PI * frequency * (writtenFrames + i) / sampleRate;
            int16_t sample = static_cast<int16_t>(sinf(phase) * 7000.0f);
            samples[i * 2] = sample;
            samples[i * 2 + 1] = sample;
        }
        speakerI2s.write(reinterpret_cast<uint8_t *>(samples), count * 2 * sizeof(int16_t));
        writtenFrames += count;
    }
    memset(samples, 0, sizeof(samples));
    speakerI2s.write(reinterpret_cast<uint8_t *>(samples), sizeof(samples));
}

void invalidateUi() {
    displayBands.invalidate();
    dashboardMotion = {};
    lastUiMs = 0;
}

void setScreen(UiScreen screen) {
    if (activeScreen == screen) {
        return;
    }
    showDriveCheck = false;
    showRecovery = false;
    filePrompt.cancel();
    historyPanel.open = false;
    trips.newest();
    confirmNodeUpdate = showNodeDetail = false;
    nodeNotice = nullptr;
    if (activeScreen == SCREEN_STORAGE && screen != SCREEN_STORAGE &&
        (storageIndexRunning || storageIndexStartPending)) {
        storageIndexDir.close();
        storageIndexRunning = false;
        storageIndexStartPending = false;
        storageListDirty = true;
    }
    if (activeScreen == SCREEN_SETTINGS && screen != SCREEN_SETTINGS) {
        forgetPrompt.cancel();
        settingsEditing = false;
        settingsEditValue = "";
    }
    if (activeScreen == SCREEN_MESH && screen != SCREEN_MESH) {
        meshEditing = false;
        meshJoiningChannel = false;
        meshDraft = "";
    }
    activeScreen = screen;
    invalidateUi();
    if (activeScreen == SCREEN_STORAGE) {
        filePrompt.cancel();
    } else if (activeScreen == SCREEN_SETTINGS) {
        loadUiSettings();
    }
    Serial.printf("UI screen=%u\n", static_cast<unsigned int>(activeScreen));
}

void nextScreen() {
    setScreen(static_cast<UiScreen>((activeScreen + 1) % UI_PAGE_COUNT));
}
void closeTripMeshLog() {
    if (!meshRadioCloseLog()) failTripWrite("Mesh log close failed");
}

void ejectStorage() {
    if (advNodeWritesPending() || trips.finishing()) {
        setStorageNotice("FINISHING WRITES / RETRY");
        return;
    }
    stopWardrive(true);
    finalizeActiveLogFile();
    closeTripMeshLog();
    if (trips.finishing() || advNodeWritesPending()) {
        setStorageNotice("FINISHING WRITES / RETRY");
        return;
    }
    storageIndexDir.close();
    storageIndexRunning = storageIndexStartPending = false;
    SD.end();
    sdReady = false;
    clearSettingsCache();
    trips.ejected();
    setStorageNotice(trips.summaryWriteFailed() ? "SAFE TO REMOVE SD / 8 COPY TOTALS" :
                                                 "SAFE TO REMOVE SD");
    Serial.println("SD flushed, closed, unmounted");
}

void nodeMessage(const char *message) {
    nodeNotice = message;
    nodeNoticeMs = millis();
    USB_CONSOLE.printf("NODE_ACTION %s\n", message);
}

bool nodeMaintenanceAllowed() {
    if (wardriveStarted) nodeMessage("STOP FIRST WITH S");
    else if (uploadRequested || uploadRunning || uploadMode || advNodesUpdateStatus().active)
        nodeMessage("BUSY / TRY AGAIN");
    else if (trips.finishing() || advNodeWritesPending()) nodeMessage("FINISHING WRITES / RETRY");
    else if (!advNodesStatus().configured) nodeMessage("NO BASE NODES PAIRED");
    else if (!advNodeImageVersion(nodeC5Bin, nodeC5BinEnd - nodeC5Bin))
        nodeMessage("INVALID C5 IMAGE");
    else return true;
    return false;
}

void askNodeUpdate(uint8_t id) {
    confirmNodeUpdate = false;
    if (!nodeMaintenanceAllowed()) return;
    AdvNodeDetail peers[5] = {};
    uint8_t n = advNodeDetails(peers, 5);
    if (id) {
        uint8_t i = 0;
        while (i < n && peers[i].node != id) ++i;
        if (i == n || id > CL_NODES) {
            nodeMessage("SELECT A PAIRED BASE NODE 1-4");
            return;
        }
        selectedNodeRow = i;
    }
    nodeNotice = nullptr;
    pendingNode = id;
    nodePromptMs = millis();
    confirmNodeUpdate = true;
    USB_CONSOLE.printf("NODE_OTA confirm_on_adv=1 target=%u\n", id);
}

// Borrow a link only while paused. Preserve explicit solo mode and restore
// the BT radio on exit, including when setup failed before the first packet.
void finishNodeMaintenance() {
    if (!releaseNodeLink || advNodesUpdateStatus().active) return;
    releaseNodeLink = false;
    advNodesSet(false);
    if (captureMode == CAPTURE_BT) restoreCaptureRadio();
}

void startNodeMaintenance(bool inventory) {
    confirmNodeUpdate = false;
    if (!nodeMaintenanceAllowed()) return;
    nodeNotice = nullptr;
    showNodeDetail = false;
    if (!advNodesStatus().enabled) {
        stopCaptureScan();
        shutdownBleScanner();
        initWifiScanner();
        releaseNodeLink = true;
    }
    size_t size = static_cast<size_t>(nodeC5BinEnd - nodeC5Bin);
    bool started = inventory ? advNodesInventoryStart(nodeC5Bin, size)
                             : advNodesUpdateStart(nodeC5Bin, size, pendingNode);
    if (!started) {
        finishNodeMaintenance();
        nodeMessage("LINK FAILED / CHECK PAIRING");
        return;
    }
    USB_CONSOLE.printf("NODE_%s result=STARTED\n", inventory ? "INFO" : "OTA");
}

bool handleNodeKey(char key) {
    uint8_t action = ui_node_update_key(key, confirmNodeUpdate);
    if (action == UI_NODE_UPDATE_CANCEL || action == UI_NODE_UPDATE_START) {
        confirmNodeUpdate = false;
        if (action == UI_NODE_UPDATE_START && ui_node_confirm_live(millis(), nodePromptMs))
            startNodeMaintenance(false);
        return true;
    }
    uint8_t count = advNodesStatus().configured;
    if (selectedNodeRow >= count) selectedNodeRow = 0;
    if (key == ';' || key == '.' || key == ',' || key == '/') {
        selectedNodeRow = ui_menu_move(selectedNodeRow, key == ';' || key == ',' ? -1 : 1, count);
        nodeNotice = nullptr;
    } else if (key == '\r') {
        if (count) showNodeDetail = !showNodeDetail;
    } else if ((key == '\b' || key == 96) && showNodeDetail) {
        showNodeDetail = false;
    } else if (action == UI_NODE_INVENTORY) {
        startNodeMaintenance(true);
    } else if (action == UI_NODE_ASK_ONE) {
        AdvNodeDetail peers[5] = {};
        uint8_t n = advNodeDetails(peers, 5);
        if (selectedNodeRow < n && peers[selectedNodeRow].node)
            askNodeUpdate(peers[selectedNodeRow].node);
        else nodeMessage("NO BASE NODES PAIRED");
    } else if (action == UI_NODE_ASK_ALL) {
        askNodeUpdate(0);
    } else return false;
    return true;
}

void serviceButtons() {
    int event = keypad.poll(millis(), digitalRead(PIN_KEYBOARD_INT) == LOW,
                            keyboardRead, keyboardRegister);
    if (event < 0) {
        keyboardShiftPressed = false;
        keyLock.releaseShift();
        if (filePrompt.open) setStorageNotice("KEY ERROR / CANCELLED");
        if (forgetPrompt.open) settingsNotice = "KEY ERROR / CANCELLED";
        filePrompt.cancel();
        forgetPrompt.cancel();
        if (cleanup.active()) handleCleanupKey('\b');
        confirmNodeUpdate = false;
    }
    if (event <= 0)
        return;
    if (ui_key_is_shift(event)) {
        keyboardShiftPressed = (event & 0x80) != 0;
        if (!keyboardShiftPressed) keyLock.releaseShift();
        if (keyboardShiftPressed) {
            lastUserInputMs = millis();
            if (displaySleeping) {
                setDisplayAwake(true);
                refreshUi(true);
            }
        }
        return;
    }
    if (ui_key_is_opt(event)) {
        if (!(event & 0x80))
            return;
        lastUserInputMs = millis();
        if (displaySleeping) {
            setDisplayAwake(true);
            refreshUi(true);
            return;
        }
        if (uploadRunning || advNodesUpdateStatus().active || keyLock.locked ||
            keyLock.latched || showRecovery) return;
        if (cleanup.active() || forgetPrompt.open || filePrompt.open) {
            if (cleanup.active()) handleCleanupKey('\b');
            else if (forgetPrompt.open) handleForget('\b');
            else handleFilePrompt('\b');
            refreshUi(true);
            return;
        }
        confirmNodeUpdate = false;
        pageMenuOpen = !pageMenuOpen;
        if (pageMenuOpen) {
            pageMenuSelection = static_cast<uint8_t>(activeScreen) < UI_PAGE_COUNT
                                    ? static_cast<uint8_t>(activeScreen)
                                    : static_cast<uint8_t>(SCREEN_MODES);
        }
        refreshUi(true);
        return;
    }
    char key = (settingsEditing || meshEditing || activeScreen == SCREEN_MESH)
                   ? ui_key_text(event, keyboardShiftPressed)
                   : ui_key(event);
    if (!key)
        return;
    lastUserInputMs = millis();
    if (displaySleeping) {
        setDisplayAwake(true);
        refreshUi(true);
        return;
    }
    if (uploadRunning) {
        if (key == 's' || key == '\b')
            uploadCancelRequested = true;
        return;
    }
    if (advNodesUpdateStatus().active) return;
    if (showRecovery) {
        if (key != '8' && key != '1' && key != 't' && key != '6' && key != '\b' &&
            key != 96 && key != '\r') return;
        showRecovery = showDriveCheck = false;
        if (key == '8') setScreen(SCREEN_TRIP_STATS);
        else if (key == '6') setScreen(SCREEN_SETTINGS);
        else if (key == 't') checkDrive(true);
        refreshUi(true);
        return;
    }
    if (keyLock.consume(key, keyboardShiftPressed, !pageMenuOpen && activeScreen == SCREEN_DASHBOARD)) {
        showDriveCheck = false;
        refreshUi(true);
        return;
    }
    if (cleanup.active() || forgetPrompt.open || filePrompt.open) {
        if (cleanup.active()) handleCleanupKey(key);
        else if (forgetPrompt.open) handleForget(key);
        else handleFilePrompt(key);
        refreshUi(true);
        return;
    }
    if (pageMenuOpen) {
        if (key == ',' || key == ';' || key == '.' || key == '/') {
            pageMenuSelection = ui_grid_move_2x5(pageMenuSelection, key);
        } else if (key == '\r') {
            uint8_t wardAction =
                ui_menu_ward_action(pageMenuSelection, gpsHasFreshFix(), wardriveStarted);
            pageMenuOpen = false;
            setScreen(static_cast<UiScreen>(pageMenuSelection));
            if (wardAction == UI_WARD_START)
                startWardrive();
            else if (wardAction == UI_WARD_STOP)
                stopWardrive(true);
        } else if (key == '`' || key == '\b') {
            pageMenuOpen = false;
        }
        refreshUi(true);
        return;
    }
    if (activeScreen == SCREEN_STORAGE && historyPanel.open) {
        if (key == 'h' || key == '\b' || key == 96 || key == '\t')
            historyPanel.open = false;
        else if (key == 'v' && historyPanel.verifiable())
            verifyUploadHistory();
        refreshUi(true);
        return;
    }
    if (activeScreen == SCREEN_SETTINGS && handleSettingsKey(key)) {
        refreshUi(true);
        return;
    }
    if (activeScreen == SCREEN_MESH) {
        if (meshEditing) {
            if (key == '`') {
                meshEditing = false;
                meshJoiningChannel = false;
                meshDraft = "";
                meshNotice = "CANCELED";
            } else if (key == '\b') {
                if (meshDraft.length())
                    meshDraft.remove(meshDraft.length() - 1);
            } else if (key == '\r') {
                if (meshJoiningChannel) {
                    int8_t joined = meshRadioJoinHashtag(meshDraft.c_str());
                    if (joined >= 0) {
                        meshSelectedChannel = static_cast<uint8_t>(joined);
                        meshNotice = String("JOINED ") + meshDraft;
                        meshDraft = "";
                        meshEditing = false;
                        meshJoiningChannel = false;
                    } else {
                        meshNotice = meshDraft.length() < 2 ? "TYPE #CHANNEL"
                                                            : "CHANNEL LIST FULL / INVALID";
                    }
                } else if (!meshDraft.length()) {
                    meshNotice = "TYPE A MESSAGE";
                } else {
                    bool queued =
                        meshRadioSend(meshSelectedChannel, meshDraft.c_str(), gpsEpochUtc());
                    meshNotice = queued ? "MESSAGE QUEUED" : "LORA RADIO NOT READY";
                    if (queued) {
                        meshDraft = "";
                        meshEditing = false;
                    }
                }
            } else if (key >= 0x20 && key <= 0x7e && meshDraft.length() < 80) {
                meshDraft += key;
            }
            refreshUi(true);
            return;
        }
        uint8_t channelCount = meshRadioChannelCount();
        if (channelCount && (key == ',' || key == ';' || key == '.' || key == '/')) {
            meshSelectedChannel = static_cast<uint8_t>(
                (meshSelectedChannel + channelCount + ((key == ',' || key == ';') ? -1 : 1)) %
                channelCount);
            char channelName[32] = {};
            meshRadioChannelName(meshSelectedChannel, channelName, sizeof(channelName));
            meshNotice = String("CHANNEL ") + channelName;
            refreshUi(true);
            return;
        }
        if (key == '#') {
            meshEditing = true;
            meshJoiningChannel = true;
            meshDraft = "#";
            meshNotice = "TYPE #CHANNEL NAME";
            refreshUi(true);
            return;
        }
        if (key == '\r') {
            meshEditing = true;
            meshJoiningChannel = false;
            meshDraft = "";
            char channelName[32] = {};
            meshRadioChannelName(meshSelectedChannel, channelName, sizeof(channelName));
            meshNotice = String("MESSAGE TO ") + channelName;
            refreshUi(true);
            return;
        }
    }
    if (activeScreen == SCREEN_MODES && (key == ',' || key == ';' || key == '.' || key == '/')) {
        modesSelection = ui_menu_move(modesSelection, (key == ',' || key == ';') ? -1 : 1, 4);
        refreshUi(true);
        return;
    }
    if (activeScreen == SCREEN_MODES && key == '\r') {
        if (modesSelection == 3) {
            setScreen(SCREEN_AXON);
            refreshUi(true);
            return;
        }
        key = ui_dashboard_action(modesSelection);
    }
    if (activeScreen == SCREEN_NODES && handleNodeKey(key)) {
        refreshUi(true);
        return;
    }
    if (activeScreen == SCREEN_DASHBOARD && key == 't' && !wardriveStarted) {
        checkDrive(true);
        return;
    }
    if (activeScreen == SCREEN_TRIP_STATS && !wardriveStarted &&
        (key == ';' || key == ',' || key == '.' || key == '/')) {
        trips.browse(key == ';' || key == ',');
        refreshUi(true);
        return;
    }
    if (activeScreen == SCREEN_TRIP_STATS && key == '\r')
        setScreen(SCREEN_DASHBOARD);
    else if (key >= '1' && key <= '8') {
        if (key == '1') showDriveCheck = false;
        setScreen(static_cast<UiScreen>(key - '1'));
    } else if (key == '\t')
        nextScreen();
    else if (key == '\b' || key == 96) {
        filePrompt.cancel();
        showDriveCheck = false;
        setScreen(SCREEN_DASHBOARD);
    } else if (key == 'p' || key == ' ') {
        if (wardriveStarted)
            stopWardrive(true);
        else
            startWardrive();
    } else if (key == 's')
        stopWardrive(true);
    else if (key == 'r')
        startWardrive();
    else if (key == 'm')
        toggleCaptureMode();
    else if (key == 'c') {
        if (captureMode != CAPTURE_AP)
            setStorageNotice("NODES REQUIRE AP MODE");
        else {
            bool enabled = toggleNodeMode();
            setStorageNotice(enabled ? "CLUSTER: HOME CH6" : "SOLO / CHECK PAIRING");
        }
    } else if (key == 'e' && activeScreen == SCREEN_STORAGE)
        ejectStorage();
    else if (activeScreen == SCREEN_STORAGE) {
        if (key == 'h') {
            filePrompt.cancel();
            openUploadHistory();
        } else if (key == ';' || key == ',') {
            filePrompt.cancel();
            moveStorageSelection(-1);
        } else if (key == '.' || key == '/') {
            filePrompt.cancel();
            moveStorageSelection(1);
        } else if (ui_cleanup_requested(key, keyboardShiftPressed, sdReady)) {
            beginCleanup();
        } else if (key == 'd' && !keyboardShiftPressed) {
            askFileAction(STORAGE_ACTION_DELETE);
        } else if (key == 'u') {
            askFileAction(STORAGE_ACTION_UPLOAD);
        }
    } else if (ui_upload_all_action(activeScreen, key)) {
        uploadRequested = true;
    }
    refreshUi(true);
}

void serviceBusyWork(bool refreshDisplay) {
    feedGps();
    serviceMeshRadio();
    updateDiscoLed();
    if (uploadRunning) {
        serviceButtons();
    }
    serviceScreenSaver();
    if (refreshDisplay) {
        refreshUi();
    }
    delay(1);
}

void printButtonStatus() {
    Serial.printf("Keyboard ready=%u\n", keypad.ready);
}
void updateBattery() {
    uint32_t now = millis();
    if (lastBatterySampleMs && now - lastBatterySampleMs < BATTERY_SAMPLE_MS)
        return;
    lastBatterySampleMs = now;
    uint32_t adcMv = 0;
    for (uint8_t i = 0; i < 8; i++)
        adcMv += analogReadMilliVolts(PIN_BATTERY_ADC);
    uint16_t sample = static_cast<uint16_t>((adcMv / 8) * BATTERY_ADC_DIVIDER);
    if (sample < 2500 || sample > 5000)
        return;
    lastValidBatteryMs = now;
    batteryMillivolts =
        batteryMillivolts ? static_cast<uint16_t>((batteryMillivolts * 3UL + sample) / 4) : sample;
}
void advText(int x, int y, const String &text, uint16_t color = COLOR_WHITE, uint8_t size = 1) {
    gfx->setTextSize(size);
    gfx->setTextColor(color);
    gfx->setCursor(x, y);
    gfx->print(text);
}
void drawBootScreen(const char *status) {
    (void)status;
    gfx->fillScreen(COLOR_BLACK);
    advText(10, 23, "       /\\", COLOR_ORANGE);
    advText(10, 33, "  /\\  /  \\  /\\", COLOR_TEXT_WARM);
    advText(10, 43, " /  \\/ /\\ \\/  \\", COLOR_TEXT_WARM);
    advText(10, 53, "/_____/  \\_____\\", COLOR_ORANGE);
    advText(10, 63, "|  <>  <>  <>  |", COLOR_WHITE);
    advText(10, 73, "|===============|", COLOR_ORANGE);
    advText(10, 83, " \\_____________/", COLOR_TEXT_WARM);
    advText(128, 43, PROJECT_NAME, COLOR_TEXT_WARM, 3);
    advText(138, 76, String("VERSION ") + FIRMWARE_VERSION, COLOR_TEXT_MUTED);
    advText(134, 91, "by royaltoast", COLOR_TEXT_MUTED);
    gfx->flush();
}
void drawNodePanel(const AdvNodesStatus &nodes, const AdvNodeUpdateStatus &nodeUpdate) {
    const char *version = advNodeImageVersion(nodeC5Bin, nodeC5BinEnd - nodeC5Bin);
    String target = version ? String("C5 v") + String(version).substring(0, 15) : String("INVALID IMAGE");
    if (confirmNodeUpdate && !ui_node_confirm_live(millis(), nodePromptMs)) {
        confirmNodeUpdate = false;
        nodeMessage("CANCELLED / PROMPT EXPIRED");
    }
    if (confirmNodeUpdate) {
        advText(5, 25, pendingNode ? String("UPDATE NODE ") + pendingNode + "?" : String("UPDATE ALL BASE?"),
                COLOR_ORANGE, 2);
        advText(5, 49, String("Install ") + target, COLOR_WHITE);
        advText(5, 63, pendingNode ? "Other nodes stay as they are." : "All paired C5s 1-4. Excludes node 5.",
                COLOR_TEXT_MUTED);
        uint8_t pct = ui_battery_percent(batteryMillivolts, BATTERY_EMPTY_MV, BATTERY_FULL_MV);
        bool low = batteryMillivolts && pct <= 15;
        advText(5, 80, low ? "LOW BATTERY / CONNECT POWER" :
                !batteryMillivolts ? "BATTERY UNKNOWN / USE STABLE POWER" : "Keep all boards powered.",
                low || !batteryMillivolts ? COLOR_ORANGE : COLOR_CYAN);
        advText(5, 100, "ENTER confirm     BACK cancel", COLOR_WHITE);
        advText(5, 118, "Wait for VERIFIED before power off", COLOR_CYAN);
        return;
    }
    if (nodeUpdate.active && !nodeUpdate.inventory) {
        uint8_t percent =
            nodeUpdate.size
                ? static_cast<uint8_t>((static_cast<uint64_t>(nodeUpdate.sent) * 100) /
                                       nodeUpdate.size)
                : 0;
        const char *phase = nodeUpdate.checking ? "CHECKING NODE "
                            : nodeUpdate.verifying ? "VERIFYING NODE " : "UPDATING NODE ";
        advText(5, 24, String(phase) + nodeUpdate.node, COLOR_ORANGE, 2);
        advText(5, 50,
                String("Node ") + (nodeUpdate.completed + nodeUpdate.failed + 1) + " of " +
                    nodeUpdate.total + "   " + percent + "%",
                COLOR_CYAN);
        gfx->drawRect(5, 70, 230, 16, COLOR_DARK_GRAY);
        gfx->fillRect(7, 72, (226 * percent) / 100, 12, COLOR_ORANGE);
        String detail = nodeUpdate.checking ? target + " / WAITING FOR NODE"
                        : nodeUpdate.verifying ? String("WAITING FOR VALID BOOT")
                        : String(nodeUpdate.sent / 1024) + " / " + (nodeUpdate.size / 1024) + " KB";
        advText(5, 101, detail, COLOR_TEXT_MUTED);
        advText(5, 121, "KEEP ADV + NODES POWERED", COLOR_WHITE);
        return;
    }
    AdvNodeDetail details[5] = {};
    uint8_t count = advNodeDetails(details, 5);
    if (!count) {
        advText(5, 32, "NO PAIRED C5s", COLOR_ORANGE, 2);
        advText(5, 61, "Pair via USB to manage a cluster.", COLOR_WHITE);
        advText(5, 78, "Solo mode remains available.", COLOR_TEXT_MUTED);
        advText(5, 119, "BACK dashboard", COLOR_CYAN);
        return;
    }
    if (selectedNodeRow >= count) selectedNodeRow = 0;
    const auto &d = details[selectedNodeRow];
    bool notice = nodeNotice && millis() - nodeNoticeMs < 5000;
    const char *guide = nodePanel::guide(d, wardriveStarted, nodeUpdate.active, nodes.enabled);
    if (showNodeDetail && d.node > CL_NODES) {
        advText(5, 22, String("N5 AUX / ") + nodePanel::link(d, nodes.enabled),
                d.online ? COLOR_CYAN : COLOR_ORANGE, 2);
        advText(5, 43, !nodes.enabled ? String("Link off") :
                d.ageMs == UINT32_MAX ? String("No contact since link started") :
                String("Last contact ") + d.ageMs / 1000 + "s ago", COLOR_WHITE);
        advText(5, 57, String("Trip reports ") + d.tripReports, COLOR_WHITE);
        advText(5, 70, String("Trip rows saved ") + d.tripSaved, COLOR_CYAN);
        advText(5, 84, nodePanel::lastResult(d),
                d.tripOutcome == CL_SD_ERROR ? COLOR_RED : COLOR_TEXT_WARM);
        advText(5, 99, notice ? nodeNotice : guide, COLOR_ORANGE);
        advText(5, 121, "BACK list   Arrows choose node", COLOR_CYAN);
        return;
    }
    if (showNodeDetail) {
        char line[39];
        advText(5, 22, String("NODE ") + d.node + "  " + nodePanel::state(d.firmware),
                nodePanel::warning(d) ? COLOR_ORANGE : COLOR_CYAN, 2);
        if (d.hasInfo) {
            advText(5, 43, String("FW ") + d.info.version, COLOR_WHITE);
            snprintf(line, sizeof(line), "Up %lus  Reset %u  Age %lus",
                     (unsigned long)d.info.uptime_s, d.info.reset_reason,
                     (unsigned long)(d.infoAgeMs / 1000));
            advText(5, 55, line, COLOR_TEXT_MUTED);
            snprintf(line, sizeof(line), "Heap %luK free / %luK min",
                     (unsigned long)(d.info.free_heap / 1024), (unsigned long)(d.info.min_heap / 1024));
            advText(5, 67, line, COLOR_WHITE);
        } else {
            advText(5, 44, d.firmware == NodeFirmware::Legacy ? "Older C5 / no read-only report" :
                    "No firmware snapshot", COLOR_WHITE);
            advText(5, 60, "I inventory   C5 0.4.2+ for details", COLOR_TEXT_MUTED);
        }
        if (d.hasHealth) {
            snprintf(line, sizeof(line), "Drops %lu  TX errors %lu",
                     (unsigned long)d.queueDrops, (unsigned long)d.sendErrors);
            advText(5, 81, line, nodePanel::warning(d) ? COLOR_ORANGE : COLOR_WHITE);
        } else advText(5, 81, "No delivery health sample yet", COLOR_TEXT_MUTED);
        snprintf(line, sizeof(line), "Trip in %lu  OK %lu", (unsigned long)d.tripReports, (unsigned long)d.tripSaved);
        advText(5, 93, line, COLOR_WHITE);
        String hint = d.error ? String("OTA error E") + d.error :
                      d.online ? String("Link ") + d.rssi + " dBm" :
                      nodes.enabled ? String("Waiting for node") : String("Link idle / last snapshot");
        advText(5, 106, notice ? String(nodeNotice) : hint, notice || d.error ? COLOR_ORANGE : COLOR_TEXT_MUTED);
        advText(5, 121, guide, COLOR_CYAN);
        return;
    }

    advText(5, 20, " ID LINK      SAVED FIRMWARE  BUILD", COLOR_TEXT_MUTED);
    for (uint8_t i = 0; i < count; i++) {
        const auto &r = details[i];
        int y = 33 + i * 12;
        bool selected = i == selectedNodeRow;
        if (selected) gfx->fillRect(1, y - 2, 238, 12, COLOR_BLUE);
        char line[39];
        nodePanel::row(line, r, selected, nodes.enabled);
        // Lifetime transport counters stay in Details. Keep the selection
        // readable even in the bright green theme or after many retries.
        const bool offline = nodes.enabled && !r.online && r.ageMs != UINT32_MAX;
        advText(5, y, line, selected ? COLOR_WHITE : offline || r.error ? COLOR_ORANGE :
                r.online ? COLOR_CYAN : COLOR_TEXT_WARM);
    }
    String result;
    bool warn = false;
    if (notice) {
        result = nodeNotice;
        warn = true;
    } else if (nodeUpdate.inventory) {
        result = nodeUpdate.active ? String("Reading ") + nodeUpdate.completed + "/" + nodeUpdate.total +
                                         "  No writes / up to 15s"
                                   : String("MATCH ") + nodeUpdate.current + "  OTHER " + nodeUpdate.different +
                                         "  LEGACY " + nodeUpdate.legacy + "  ? " + nodeUpdate.failed;
        warn = nodeUpdate.failed;
    } else if (nodeUpdate.total) {
        result = String("OTA ") + nodeUpdate.completed + "/" + nodeUpdate.total +
                 (nodeUpdate.failed ? String(" OK  ERROR E") + nodeUpdate.error :
                                      String(" VERIFIED  ") + nodeUpdate.current + " SKIPPED");
        warn = nodeUpdate.failed;
    } else result = String("Bundled ") + target;
    advText(5, 95, result, warn ? COLOR_ORANGE : COLOR_CYAN);
    if (!nodes.writerReady || !nodes.inboxReady)
        advText(5, 109, "NODE STORAGE OFF / T on dashboard", COLOR_ORANGE);
    else advText(5, 109, guide, nodePanel::warning(d) ? COLOR_ORANGE : COLOR_CYAN);
    advText(5, 122, wardriveStarted ? "Arrows choose   ENTER details" :
            nodeUpdate.active ? "Version check only / no writes" :
            d.node > CL_NODES ? "Arrows choose   ENTER details" :
            "Arrows  ENTER info  I check  A group", COLOR_WHITE);
}

void drawUploadHistory() {
    const auto &panel = historyPanel;
    const auto &r = panel.record;
    advText(5, 21, fileNameFromPath(panel.path).substring(0, 37), COLOR_CYAN);
    String line = panel.state == WdgResult::Pending ? "NO RECEIPT" : wdg::label(panel.state);
    if (r.status) line += String(" HTTP ") + r.status;
    if (r.phase == 'V') line += "  VERIFIED";
    else if (r.posts) line += String(" POSTs ") + r.posts;
    advText(5, 34, line, wdg::delivered(panel.state) ? COLOR_GREEN : COLOR_ORANGE);
    auto count = [](int64_t n) { return n < 0 ? String("-") : String(n); };
    advText(5, 47, String("Import ") + count(r.reported.imported) +
                   " Capture " + count(r.reported.captured));
    advText(5, 60, String("Dup ") + count(r.reported.duplicates) +
                   " Reject " + count(r.reported.rejected));
    String job = r.job;
    advText(5, 73, job.length() ? String("Job ") + job.substring(0, 33) : String("Job -"));
    advText(5, 86, job.substring(33), COLOR_TEXT_MUTED);
    const char *note = panel.message ? panel.message :
        r.phase == 'I' ? "Interrupted / check WDG" :
        r.phase && !wdg::delivered(r.result) ? "Held / check WDG before any resend" :
        r.phase ? "WDG totals are not points" : "No detailed history for this file";
    advText(5, 100, uploadRunning ? "Checking WDG history..." : note, COLOR_ORANGE);
    advText(5, 118, uploadRunning ? "S cancel" :
            panel.verifiable() ? "V verify online    H back" : "H back", COLOR_CYAN);
}

uint16_t driveTone(drivePanel::Tone tone) {
    switch (tone) {
    case drivePanel::Tone::Good: return COLOR_GREEN;
    case drivePanel::Tone::Alert: return COLOR_ORANGE;
    case drivePanel::Tone::Fault: return COLOR_RED;
    default: return COLOR_CYAN;
    }
}

void drawHome(const AdvNodesStatus &nodes) {
    const drivePanel::Status status{
        wardriveStarted, captureMode == CAPTURE_BT, sdReady, sdWriteError, gpsHasFreshFix(),
        nodes.enabled, bool(nodeAutoState.suppressed), bool(nodeAutoState.probing),
        nodes.writerReady && nodes.inboxReady, nodes.online, nodes.configured
    };
    // History selection on 8 never changes the current trip on Home.
    const auto report = trips.report(tripSample(), true);
    const auto view = drivePanel::home(status, report);
    advText(111, 5, view.nodes, driveTone(view.nodeTone));
    const bool large = strlen(view.state) <= 11;
    advText(5, large ? 19 : 23, view.state, driveTone(view.stateTone), large ? 2 : 1);
    advText(141, 23, view.storage, driveTone(view.storageTone));
    advText(184, 23, status.gps ? "GPS FIX" : "GPS WAIT", status.gps ? COLOR_GREEN : COLOR_ORANGE);

    // Keep every trip counter visible. The left tile follows the selected
    // mode. The right column always includes the other mode's row count.
    const uint16_t accent = view.bluetooth ? COLOR_BT_ACCENT : COLOR_AP_ACCENT;
    const uint16_t second = view.bluetooth ? COLOR_AP_ACCENT : COLOR_BT_ACCENT;
    gfx->fillRect(4, 37, 102, 78, COLOR_PANEL);
    gfx->fillRect(4, 37, 3, 12, accent);
    advText(55 - 3 * int(strlen(view.label)), 41, view.label, COLOR_WHITE);
    const int digits = strlen(view.value);
    const int scale = drivePanel::countSize(digits);
    advText(55 - 3 * scale * digits, 66 - 4 * scale, view.value, accent, scale);

    // All moving pixels are in strip 9 (y 81..89). Low-memory direct
    // drawing, faults and stopped trips use the same static divider.
    const bool animate = uiCanvas && displayMode != 2 && status.recording &&
                         view.stateTone == drivePanel::Tone::Good;
    const auto motion = dashboardMotion.frame(lastUiMs, report.values.rows, animate);
    gfx->fillRect(10, 85, 90, 1, COLOR_DARK_GRAY);
    if (animate) {
        gfx->fillRect(10 + motion.x, 84, 8, 3, accent);
        gfx->fillRect(12 + motion.x, 84, 4, 3, COLOR_WHITE);
        for (int i = 0; i < motion.bars; ++i) {
            // Expand the pulse symmetrically inside the activity track.
            gfx->fillRect(49 - i * 6, 83 + i / 2, 3, 6 - i, accent);
            gfx->fillRect(58 + i * 6, 83 + i / 2, 3, 6 - i, accent);
        }
    }
    advText(55 - (view.bluetooth ? 21 : 36), 91,
            view.bluetooth ? "NODE AP" : "INCL NODE AP", COLOR_WHITE);
    const int nodeScale = strlen(view.fromNodes) <= 8 ? 2 : 1;
    advText(55 - 3 * nodeScale * int(strlen(view.fromNodes)), 107 - nodeScale * 4,
            view.fromNodes, COLOR_AP_ACCENT, nodeScale);

    const char *labels[] = {view.bluetooth ? "AP ROWS" : "BT ROWS", "MESH", "DUPES",
                            "CSV ROWS", "GPS ROWS", "FILES"};
    const char *values[] = {view.other, view.mesh, view.duplicates, view.rows, view.gps, view.files};
    const uint16_t colors[] = {second, COLOR_CYAN, COLOR_ORANGE, COLOR_WHITE, COLOR_CYAN, COLOR_WHITE};
    for (int i = 0; i < 6; ++i) {
        const int y = 40 + 13 * i;
        if (!(i & 1)) gfx->fillRect(110, y - 2, 127, 12, COLOR_PANEL);
        gfx->fillRect(111, y, 2, 7, colors[i]);
        advText(117, y, labels[i], COLOR_WHITE);
        advText(235 - 6 * int(strlen(values[i])), y, values[i], colors[i]);
    }
    const bool warn = status.recording && view.hintTone != drivePanel::Tone::Fault && !report.historyError;
    if (keyLock.locked) {
        const bool low = warn && tripWarning == driveAlerts::Warning::Battery;
        const bool missing = warn && tripWarning == driveAlerts::Warning::Nodes;
        const char *hint = view.hintTone == drivePanel::Tone::Fault ? "Check SD   Shift+L unlock" :
                           low ? "Low battery   Shift+L unlock" :
                           missing ? "Node offline   Shift+L unlock" :
                           status.recording && !status.gps ? "GPS waiting   Shift+L unlock" :
                           "Keys locked   Shift+L unlock";
        advText(5, 121, hint, COLOR_ORANGE);
    } else if (status.recording && report.values.writeError && firstWriteIssue)
        advText(5, 121, String("S stop   ") + firstWriteIssue, COLOR_ORANGE);
    else if (warn && tripWarning == driveAlerts::Warning::Battery)
        advText(5, 121, "Low battery   Connect power   S stop", COLOR_ORANGE);
    else if (warn && tripWarning == driveAlerts::Warning::Nodes)
        advText(5, 121, "Node offline   2 nodes   S stop", COLOR_ORANGE);
    else
        advText(5, 121, view.hint, driveTone(view.hintTone));
}

void drawWdg() {
    // No file or row results exist on first opening the page after boot.
    if (!uploadRunning && !uploadRequested && uploadStatusText == "IDLE") {
        advText(5, 27, "WDG uploads", COLOR_CYAN, 2);
        advText(5, 54, "No upload results since startup.", COLOR_WHITE);
        advText(5, 69, "4 Files > H for saved receipts", COLOR_WHITE);
        gfx->fillRect(4, 91, 232, 30, COLOR_PANEL);
        advText(12, 102, wardriveStarted ? "S stop before uploading" :
                !sdReady || sdWriteError ? "1 Home > T check storage" :
                "U / Enter check and send files", COLOR_CYAN);
        return;
    }
    const auto view = wdg::panel(uploadStatusText.c_str(), uploadTotals, uploadRunning,
                                 uploadState == UPLOAD_ERROR, uploadRequested);
    const uint16_t color = view.tone == wdg::Tone::Error ? COLOR_RED :
                           view.tone == wdg::Tone::Warning ? COLOR_ORANGE :
                           view.tone == wdg::Tone::Good ? COLOR_GREEN : COLOR_CYAN;
    advText(5, 21, view.title, color, 2);
    advText(5, 43, view.files[0], COLOR_WHITE);
    advText(5, 56, view.files[1], COLOR_WHITE);
    advText(5, 71, view.rows[0], COLOR_CYAN);
    advText(5, 84, view.rows[1], COLOR_CYAN);
    advText(5, 101, view.help, color);
    advText(5, 119, view.hint, COLOR_WHITE);
}

void drawTripStats() {
    using triplog::State;
    const auto report = trips.report(tripSample());
    const auto &s = report.values;
    const auto result = drivePanel::result(report);
    if (report.state == State::Empty) {
        advText(5, 30, result.title, driveTone(result.tone), 2);
        advText(5, 63, !sdReady ? "No SD card mounted" : result.detail,
                report.historyError || !sdReady ? COLOR_ORANGE : COLOR_WHITE);
        advText(5, 118, "ENTER home", COLOR_TEXT_MUTED);
        return;
    }
    const bool live = report.state == State::Live;
    const bool finishing = report.state == State::Finishing;
    const bool warning = result.tone == drivePanel::Tone::Alert || result.tone == drivePanel::Tone::Fault;
    advText(5, 20, result.title, driveTone(result.tone), 2);
    advText(208, 24, String(report.slot) + "/" + report.count, COLOR_TEXT_MUTED);

    // Two columns leave room for exact 10-digit totals on a 240px LCD.
    const char *labels[] = {"AP ROWS", "NODE AP", "BT ROWS", "MESH",
                            "CSV ROWS", "GPS ROWS", "DUPES", "FILES"};
    const uint32_t values[] = {s.ap, s.nodes, s.bt, s.mesh, s.rows, s.gpsRows, s.duplicates, s.files};
    for (int i = 0; i < 8; ++i) {
        const int x = i < 4 ? 5 : 124;
        const int y = 40 + 12 * (i % 4);
        if (!(i & 1)) gfx->fillRect(x - 2, y - 2, 116, 12, COLOR_PANEL);
        char value[11];
        snprintf(value, sizeof(value), "%lu", (unsigned long)values[i]);
        advText(x, y, labels[i], COLOR_WHITE);
        advText(x + 111 - int(strlen(value)) * 6, y, value,
                i <= 1 ? COLOR_AP_ACCENT : i == 2 ? COLOR_BT_ACCENT : COLOR_CYAN);
    }
    char elapsed[16];
    snprintf(elapsed, sizeof(elapsed), "%02lu:%02lu:%02lu",
             (unsigned long)(s.seconds / 3600), (unsigned long)(s.seconds / 60 % 60),
             (unsigned long)(s.seconds % 60));
    advText(5, 91, String(elapsed) + "  " + String(s.meters / 1000.0, 2) + " km", COLOR_WHITE);
    advText(184, 91, s.rows ? String("GPS ") + triplog::gpsPercent(s) + "%" : String("GPS --"), COLOR_CYAN);
    const bool browse = !live && !finishing && report.count > 1;
    const bool showIssue = firstWriteIssue && report.slot == 1 && s.writeError &&
                           (live || report.state == State::Complete);
    advText(5, 105, showIssue ? String(firstWriteIssue) + "  Check files" :
                               String(result.detail), driveTone(result.tone));
    advText(5, 120, live ? "S stop   ENTER home" :
            finishing ? "Wait before powering off" :
            browse ? "; older  . newer  4 files  ENTER home" :
            warning ? "4 check files   ENTER home" : "5 WDG   4 files   ENTER home",
            finishing ? COLOR_ORANGE : COLOR_CYAN);
}

void refreshUi(bool force) {
    if (displaySleeping)
        return;
    const bool moving = uiCanvas && displayMode != 2 && wardriveStarted && !pageMenuOpen &&
                        activeScreen == SCREEN_DASHBOARD;
    if (!force && millis() - lastUiMs < (moving ? DASHBOARD_ANIMATION_MS : UI_REFRESH_MS))
        return;
    lastUiMs = millis();
    updateBattery();
    auto nodes = advNodesStatus();
    auto nodeUpdate = advNodesUpdateStatus();
    auto mesh = meshRadioStatus();
    gfx->fillScreen(COLOR_BLACK);
    gfx->fillRect(0, 0, 240, 17, COLOR_PANEL);
    const char *titles[] = {"HOME", "NODES", "GPS", "FILES", "WDG",
                            "SETTINGS", "MESHCORE", "TRIP STATS", "MODES", "AXON"};
    if (!pageMenuOpen && activeScreen == SCREEN_DASHBOARD) {
        advText(5, 5, keyLock.locked ? "LOCKED  Shift+L" : ADV_LABEL,
                keyLock.locked ? COLOR_ORANGE : COLOR_CYAN);
    } else {
        advText(5, 5, String(PROJECT_NAME) + " / " + (pageMenuOpen ? "PAGES" : titles[activeScreen]), COLOR_CYAN);
    }
    if (!pageMenuOpen) {
        if (activeScreen == SCREEN_SETTINGS) {
            advText(159, 5, String(settingsSelection + 1) + "/" + SETTINGS_ROW_COUNT, COLOR_TEXT_WARM);
        }
        if (activeScreen == SCREEN_NODES) {
            const String link = nodes.enabled ? String(nodes.online) + "/" + nodes.configured + " ONLINE" :
                                String(nodes.configured) + " PAIRED";
            advText(122, 5, link, COLOR_AP_ACCENT);
        }
        uint8_t percent = ui_battery_percent(batteryMillivolts, BATTERY_EMPTY_MV, BATTERY_FULL_MV);
        uint16_t color = percent > 50 ? COLOR_GREEN : percent > 20 ? COLOR_ORANGE : COLOR_RED;
        advText(211, 5, batteryMillivolts ? String(percent) + "%" : "--%", color);
    }
    if (pageMenuOpen) {
        const char *labels[] = {wardriveStarted ? "STOP" : (gpsHasFreshFix() ? "START" : "HOME"),
                                "NODES",
                                "GPS",
                                "FILES",
                                "WDG",
                                "SETTINGS",
                                "MESH",
                                "TRIP",
                                "MODES",
                                "AXON"};
        for (uint8_t i = 0; i < UI_PAGE_COUNT; i++) {
            int x = 4 + (i % 2) * 118;
            int y = 20 + (i / 2) * 21;
            bool selected = i == pageMenuSelection;
            bool stopTile = i == SCREEN_DASHBOARD && wardriveStarted;
            gfx->fillRect(x, y, 112, 18,
                          stopTile   ? COLOR_RED
                          : selected ? COLOR_BLUE
                                     : COLOR_TILE_BG);
            gfx->drawRect(x, y, 112, 18, selected ? COLOR_CYAN : COLOR_TILE_EDGE);
            advText(x + (112 - strlen(labels[i]) * 6) / 2, y + 5, labels[i],
                    selected || stopTile ? COLOR_WHITE : COLOR_TEXT_WARM);
        }
        const char *openPage[] = {"dashboard", "nodes",    "GPS",        "files", "WDG",
                                  "settings",  "MeshCore", "trip stats", "modes", "Axon"};
        static_assert(sizeof(openPage) / sizeof(openPage[0]) == UI_PAGE_COUNT, "Missing page hint");
        String hint = "ENTER opens ";
        hint += openPage[pageMenuSelection];
        switch (ui_menu_ward_action(pageMenuSelection, gpsHasFreshFix(), wardriveStarted)) {
        case UI_WARD_START:
            hint = "ENTER starts recording";
            break;
        case UI_WARD_STOP:
            hint = "ENTER stops recording";
            break;
        }
        advText(5, 126, hint, COLOR_WHITE);
        advText(180, 126, "OPT close", COLOR_TEXT_MUTED);
    } else if (activeScreen == SCREEN_DASHBOARD && showRecovery) {
        const auto report = trips.report(tripSample(), true);
        const bool interrupted = report.state == triplog::State::Interrupted;
        advText(5, 21, "RESTART REVIEW", COLOR_ORANGE, 2);
        advText(5, 42, resetCause == controls::Reset::Normal && settingsRecoveryError ?
                "Settings need review" : controls::resetHint(resetCause), COLOR_WHITE);
        advText(5, 57, !sdReady ? "No SD / insert card then check" :
                interrupted ? "Interrupted / last saved checkpoint" :
                report.historyError ? "Trip history incomplete" :
                report.count ? "Previous saved trip / may be older" :
                               "No saved trip found", COLOR_CYAN);
        if (sdReady && report.count) {
            const auto &s = report.values;
            advText(5, 71, String(s.rows) + " CSV rows   " + s.seconds + " sec", COLOR_WHITE);
        }
        advText(5, 86, interrupted ? "Recent rows may be missing." :
                report.historyError ? "Check SD and copy files before use." :
                                      "Recording stopped.", COLOR_ORANGE);
        advText(5, 101, settingsRecoveryError ? "6 settings / check SD copies" :
                interrupted && report.historyError ? "History error / back up the card" :
                "Review files before starting again.", COLOR_TEXT_WARM);
        advText(5, 120, "8 trip   T check SD   1 Home", COLOR_CYAN);
    } else if (activeScreen == SCREEN_DASHBOARD && showDriveCheck && !wardriveStarted) {
        const auto view = drivePanel::check(lastCheck, bootCheck, trips.report(tripSample(), true));
        advText(5, 21, view.title, driveTone(view.tone), 2);
        const bool known = sdReady && lastCheck != drive::Check::Capacity &&
                           lastCheck != drive::Check::Draining;
        const bool sdOk = known && !sdWriteError && checkedFreeMiB >= 16;
        advText(5, 43, !sdReady ? String("SD   No card mounted") :
                known ? String("SD   ") + checkedFreeMiB + " MiB free" : String("SD   Capacity unknown"),
                sdOk ? COLOR_WHITE : COLOR_ORANGE);
        const bool solo = !nodes.configured || captureMode == CAPTURE_BT || nodeAutoState.suppressed;
        const bool writer = nodes.writerReady && nodes.inboxReady;
        const String link = solo ? String("Nodes   Solo mode") :
                            !nodes.enabled ? String("Nodes   ") + nodes.configured + " paired" :
                            String("Nodes   ") + nodes.online + "/" + nodes.configured + " online";
        const bool unavailable = !solo && !bootCheck && !writer;
        advText(5, 58, unavailable ? link + "   Storage off" : link,
                unavailable ? COLOR_RED :
                !solo && nodes.enabled && nodes.online < nodes.configured ? COLOR_ORANGE : COLOR_WHITE);
        const bool fix = gpsHasFreshFix();
        advText(5, 73, fix ? "GPS     Fix" : "GPS     Waiting for fix", fix ? COLOR_GREEN : COLOR_ORANGE);
        uint8_t pct = ui_battery_percent(batteryMillivolts, BATTERY_EMPTY_MV, BATTERY_FULL_MV);
        advText(5, 88, batteryMillivolts ? String("Power   ") + pct + "%" + (pct <= 15 ? "   Low battery" : "") :
                String("Power   Unknown"), !batteryMillivolts || pct <= 15 ? COLOR_ORANGE : COLOR_WHITE);
        advText(5, 104, view.note, driveTone(view.noteTone));
        advText(5, 120, view.keys, COLOR_CYAN);
    } else if (activeScreen == SCREEN_DASHBOARD) {
        drawHome(nodes);
    } else if (activeScreen == SCREEN_NODES) {
        drawNodePanel(nodes, nodeUpdate);
    } else if (activeScreen == SCREEN_GPS) {
        bool hasPosition = gps.location.isValid();
        uint32_t age = gps.location.age();
        bool fix = gpsHasFreshFix();
        String status = "WAITING FOR FIX";
        if (fix)
            status = "FIX / UTC VALID";
        else if (hasPosition && age >= GPS_STALE_MS)
            status = String("LAST FIX  ") + age / 1000 + "s ago";
        else if (hasPosition)
            status = "POSITION FIX / WAITING FOR UTC";
        advText(5, 24, status, fix ? COLOR_GREEN : COLOR_ORANGE);
        advText(5, 40, String("LAT ") + (hasPosition ? String(gps.location.lat(), 7) : "--"));
        advText(5, 54, String("LON ") + (hasPosition ? String(gps.location.lng(), 7) : "--"));
        String sats = gps.satellites.age() < GPS_STALE_MS ? String(satelliteCount()) : "--";
        String hdop = gps.hdop.age() < GPS_STALE_MS ? String(gps.hdop.hdop(), 1) : "--";
        advText(5, 68, String("SATS ") + sats + " HDOP " + hdop);
        String stamp = "UTC ";
        if (gps.date.age() < GPS_STALE_MS && gps.time.age() < GPS_STALE_MS)
            appendTimestampUtc(stamp);
        else
            stamp += "--";
        advText(5, 83, stamp);
        advText(5, 99, String("UART ") + activeGpsBaud + " RX15");
        advText(5, 118, String("Checksum errors ") + gps.failedChecksum(), COLOR_TEXT_MUTED);
    } else if (activeScreen == SCREEN_STORAGE && cleanup.active()) {
        drawCleanup();
    } else if (activeScreen == SCREEN_STORAGE && filePrompt.open) {
        const bool deleting = storageAction == STORAGE_ACTION_DELETE;
        advText(5, 23, deleting ? "DELETE THIS LOG?" : "UPLOAD THIS LOG?", COLOR_ORANGE, 2);
        advText(5, 48, fileNameFromPath(filePromptPath).substring(0, 38), COLOR_WHITE);
        advText(5, 63, String(filePromptBytes) + " bytes", COLOR_CYAN);
        advText(5, 82, deleting ? "Even if it was never uploaded." : "Send this file to WDG.", COLOR_ORANGE);
        advText(5, 96, deleting ? "Permanent / no undo" : "Other files stay queued.", COLOR_TEXT_WARM);
        advText(5, 120, deleting ? "Shift+ENTER delete   BACK cancel" : "ENTER upload   BACK cancel", COLOR_WHITE);
    } else if (activeScreen == SCREEN_STORAGE && historyPanel.open) {
        drawUploadHistory();
    } else if (activeScreen == SCREEN_STORAGE) {
        loadStorageFileList();
        SdCapacity storageCapacity;
        bool storageCapacityOk = readSdCapacity(storageCapacity);
        if (storageIndexRunning || storageIndexStartPending)
            advText(5, 23, "INDEXING...", COLOR_ORANGE);
        else
            advText(5, 23,
                    !sdReady ? "SD NOT MOUNTED" :
                    !storageCapacityOk ? "SD CAPACITY CHECKING" :
                    String("Files ") + storageFileCount + "  " +
                        String((storageCapacity.total - storageCapacity.used) / 1048576) + " MB free",
                    COLOR_CYAN);
        for (size_t row = 0; row < 4 && storageTopIndex + row < storageFileCount; row++) {
            size_t i = storageTopIndex + row;
            if (i == storageSelectedIndex)
                gfx->fillRect(2, 38 + row * 14, 236, 13, COLOR_BLUE);
            const auto &item = storageFiles[i];
            advText(5, 41 + row * 14, item.name.substring(0, 25) + " " + wdg::label(item.receipt));
        }
        advText(5, 98, storageNotice.substring(0, 38), COLOR_ORANGE);
        advText(5, 112, "ARROWS browse H history U send D del", COLOR_TEXT_MUTED);
        advText(5, 125, "Shift+D clean sent files   E eject", COLOR_TEXT_MUTED);
    } else if (activeScreen == SCREEN_UPLOADS) {
        drawWdg();
    } else if (activeScreen == SCREEN_SETTINGS && forgetPrompt.open) {
        advText(5, 23, "FORGET SIGN-IN?", COLOR_ORANGE, 2);
        advText(5, 46, "Remove Wi-Fi name, password,", COLOR_WHITE);
        advText(5, 59, "WDG key and SD settings backup.", COLOR_WHITE);
        advText(5, 78, "Keep logs, preferences and pairing.", COLOR_CYAN);
        advText(5, 94, "File removal only / no secure wipe", COLOR_TEXT_WARM);
        advText(5, 120, "Shift+ENTER remove   BACK cancel", COLOR_ORANGE);
    } else if (activeScreen == SCREEN_SETTINGS) {
        const char *labels[] = {"WIFI", "PASSWORD", "DISPLAY", "THEME", "LED", "SAVER",
                                "PICKUP WAKE", "MESH BEEP", "TRIP BEEP", "AXON DETECT",
                                "CONFIG", "FORGET"};
        static_assert(sizeof(labels) / sizeof(labels[0]) == SETTINGS_ROW_COUNT, "Missing setting label");
        const uint8_t first = controls::firstRow(settingsSelection);
        for (uint8_t i = first; i < SETTINGS_ROW_COUNT && i < first + controls::visibleRows; ++i) {
            int y = 18 + (i - first) * 9;
            if (i == settingsSelection)
                gfx->fillRect(2, y, 236, 9, COLOR_BLUE);
            advText(5, y + 1, labels[i], i == settingsSelection ? COLOR_WHITE : COLOR_TEXT_MUTED);
            String value;
            if (i == SETTINGS_WIFI) {
                value = settingsEditing && i == settingsSelection ? settingsEditValue + "_"
                                                                  : settingsSsid;
                if (!value.length())
                    value = "(NOT SET)";
            } else if (i == SETTINGS_PASSWORD) {
                size_t length = settingsEditing && i == settingsSelection
                                    ? settingsEditValue.length()
                                    : settingsPassword.length();
                for (size_t n = 0; n < min<size_t>(length, 18); ++n)
                    value += '*';
                if (settingsEditing && i == settingsSelection)
                    value += '_';
                if (!length)
                    value = settingsEditing && i == settingsSelection ? "_" : "(OPEN)";
            } else if (i == SETTINGS_DISPLAY)
                value = String(controls::displayName(displayMode)) + (backlightFallback ? " / PWM OFF" : "");
            else if (i == SETTINGS_THEME)
                value = themeName();
            else if (i == SETTINGS_LED)
                value = String(ledModeName()) + (displayMode ? " / PAUSED" : "");
            else if (i == SETTINGS_SAVER)
                value = screenSaverName();
            else if (i == SETTINGS_PICKUP_WAKE)
                value = pickupWakeEnabled ? "ON" : "OFF";
            else if (i == SETTINGS_MESH_BEEP)
                value = meshMessageBeeps ? "ON" : "OFF";
            else if (i == SETTINGS_TRIP_BEEP)
                value = tripBeeps ? "ON" : "OFF";
            else if (i == SETTINGS_AXON_DETECT)
                value = axonDetectionEnabled ? "ON" : "OFF";
            else
                value = i == SETTINGS_CONFIG ? "SAVE / SHIFT LOAD" : "WI-FI + WDG + BACKUP";
            // Keep the cursor visible when editing a long Wi-Fi name.
            const bool tail = settingsEditing && i == settingsSelection && value.length() > 27;
            advText(72, y + 1, tail ? value.substring(value.length() - 27) : value.substring(0, 27),
                    i == settingsSelection ? COLOR_CYAN : COLOR_WHITE);
        }
        advText(5, 112, settingsNotice.length() ? settingsNotice.substring(0, 38) :
                settingsSelection == SETTINGS_DISPLAY ? String("Day / Dim / Night (less motion)") :
                settingsSelection == SETTINGS_FORGET ? String("Review what will be removed") :
                String("Scroll for backup and sign-in reset"), COLOR_ORANGE);
        advText(5, 125,
                settingsEditing ? "SHIFT works  ENTER save  ` cancel"
                                : "ARROWS choose  ENTER action",
                COLOR_TEXT_MUTED);
    } else if (activeScreen == SCREEN_MESH) {
        char channelName[32] = {};
        if (!meshRadioChannelName(meshSelectedChannel, channelName, sizeof(channelName))) {
            meshSelectedChannel = 0;
            meshRadioChannelName(meshSelectedChannel, channelName, sizeof(channelName));
        }
        advText(5, 22,
                mesh.listening ? String(mesh.nodeName) + "  LORA ONLINE" : "LORA RADIO NOT READY",
                mesh.listening ? COLOR_GREEN : COLOR_RED);
        advText(5, 35, String("CH ") + channelName + "  RX " + mesh.messages + " TX " + mesh.sent,
                COLOR_CYAN);
        if (!meshChatRecentCount && !meshEditing) {
            advText(5, 57, "No MeshCore messages received yet", COLOR_ORANGE);
        }
        if (meshEditing) {
            String prompt = String(meshJoiningChannel ? "JOIN> " : "SEND> ") + meshDraft + "_";
            for (size_t offset = 0, y = 49; offset < prompt.length() && y <= 104;
                 offset += 39, y += 11) {
                advText(5, y, prompt.substring(offset, offset + 39), COLOR_ORANGE);
            }
            advText(5, 123, meshJoiningChannel ? "ENTER join  ` cancel" : "ENTER send  ` cancel",
                    COLOR_TEXT_MUTED);
        } else {
            bool currentEchoShown = false;
            int y = 49;
            for (uint8_t i = 0; i < meshChatRecentCount; i++) {
                uint8_t heard = 0;
                if (!currentEchoShown && meshChatRecent[i].outgoing &&
                    meshRadioRepeatCount(meshChatRecent[i].timestamp, heard)) {
                    meshChatRecent[i].repeatersHeard = heard;
                    currentEchoShown = true;
                }
                String line = String(meshChatRecent[i].outgoing ? ">[" : "<[") +
                              meshChatRecent[i].channel + "] " + meshChatRecent[i].text;
                uint8_t lines = meshLineCount(line.length());
                if (y + lines * 11 > 115)
                    break;
                for (size_t offset = 0; offset < line.length(); offset += 39, y += 11) {
                    advText(5, y, line.substring(offset, offset + 39),
                            meshChatRecent[i].outgoing ? COLOR_CYAN : COLOR_WHITE);
                }
                uint8_t repeaters = meshChatRecent[i].outgoing ? meshChatRecent[i].repeatersHeard
                                                               : meshChatRecent[i].hops;
                advText(12, y, String("REPEATERS HEARD ") + repeaters, COLOR_TEXT_MUTED);
                y += 11;
            }
            String prompt = meshNotice.length() ? meshNotice : "LR channel  ENTER chat  # join";
            advText(5, 123, prompt.substring(0, 39), COLOR_TEXT_MUTED);
        }
    } else if (activeScreen == SCREEN_TRIP_STATS) {
        drawTripStats();
    } else if (activeScreen == SCREEN_MODES) {
        const char *labels[] = {"WARD DRIVE", "CAPTURE", "NODES", "AXON"};
        String values[] = {wardriveStarted ? "RUNNING" : "STOPPED", captureModeName(captureMode),
                           nodes.enabled ? "CLUSTER" : "SOLO", "OPEN"};
        const uint16_t colors[] = {wardriveStarted ? COLOR_MAGENTA : COLOR_ORANGE, COLOR_AP_ACCENT,
                                   nodes.enabled ? COLOR_GREEN : COLOR_CYAN, COLOR_ORANGE};
        for (uint8_t i = 0; i < 4; i++) {
            int y = 22 + i * 25;
            bool selected = i == modesSelection;
            gfx->fillRect(5, y, 230, 21, selected ? COLOR_BLUE : COLOR_TILE_BG);
            gfx->drawRect(5, y, 230, 21, selected ? COLOR_CYAN : COLOR_TILE_EDGE);
            advText(12, y + 7, labels[i], selected ? COLOR_WHITE : COLOR_TEXT_WARM);
            advText(132, y + 7, values[i], colors[i]);
        }
        advText(5, 124, "ARROWS choose ENTER change OPT pages", COLOR_TEXT_MUTED);
    } else if (activeScreen == SCREEN_AXON) {
        const char *state = !axonDetectionEnabled             ? "OFF"
                            : wardriveStarted                 ? "PAUSED: WARDRIVE"
                            : nodes.enabled                   ? "PAUSED: NODES"
                            : axonScanCycle || bleScanRunning ? "LISTENING"
                                                              : "ARMED";
        advText(5, 23, String(state) + "  PASSIVE / LOW DUTY",
                !axonDetectionEnabled                ? COLOR_TEXT_MUTED
                : !wardriveStarted && !nodes.enabled ? COLOR_GREEN
                                                     : COLOR_ORANGE);
        advText(5, 37, String("DETECTIONS ") + axonDetectionCount + "  SCANS " + axonScanCount,
                COLOR_CYAN);
        for (uint8_t i = 0; i < axonRecentCount; i++) {
            int y = 52 + i * 23;
            const AxonRecent &hit = axonRecent[i];
            String name = hit.name[0] ? String(hit.name) : "AXON EQUIPMENT";
            advText(5, y, name.substring(0, 18), COLOR_WHITE);
            const char *confidence =
                axonEvidenceCount(hit.evidence) > 1                              ? "STRONG"
                : hit.evidence & (AXON_EVIDENCE_COMPANY | AXON_EVIDENCE_SERVICE) ? "LIKELY"
                                                                                 : "POSSIBLE";
            advText(116, y, String(hit.rssi) + "dB " + confidence,
                    axonEvidenceCount(hit.evidence) > 1 ? COLOR_RED : COLOR_ORANGE);
            advText(5, y + 11, String(hit.mac) + "  " + ((millis() - hit.seenMs) / 1000) + "s",
                    COLOR_TEXT_MUTED);
        }
        if (!axonRecentCount)
            advText(5, 70, "NO AXON-LIKE BLE SEEN", COLOR_TEXT_MUTED);
        advText(5, 124, "IDLE only; model/recording unknown", COLOR_TEXT_MUTED);
    }
    gfx->fillRect(0, 133, 240, 2, COLOR_BLACK);
    if (!uiCanvas) {
        gfx->flush(); // Low memory or upload mode, already drawing directly.
        return;
    }
    uint32_t started = micros();
    unsigned rows = displayBands.present(lastUiMs, force, uiCanvas->getFramebuffer(),
                                         uiCanvas->getColorIndex(),
        [](int y, int height, uint8_t *pixels, uint16_t *colors) {
            lcd->drawIndexedBitmap(0, y, pixels, colors, 240, height);
        });
    uint32_t elapsed = micros() - started;
    ++hardwareStats.frames;
    if (!rows) ++hardwareStats.skipped;
    hardwareStats.rows += rows;
    if (elapsed > hardwareStats.maxPresentUs) hardwareStats.maxPresentUs = elapsed;
}

bool localWritesPending() { return localBatch.pending(); }

bool localRowsReady(unsigned count) {
    if (!localBatch.room(count)) return false;
    // Check rollover before consuming a result. A legacy packet must
    // also fit in one block and one file.
    if (localLogActive && currentLogObservationCount + localBatch.count + count > LOG_ROLLOVER_COUNT) {
        if (localBatch.pending()) return false;
        finalizeActiveLogFile();
    }
    return true;
}

bool localFailure(verifiedCsv::Error error) {
    // Never retry a torn or uncertain append. Keep the numbered file.
    if (localLogError == verifiedCsv::Error::None) localLogError = error;
    sdWriteError = true;
    failTripWrite(verifiedCsv::hint(localLogError));
    cachedLogStatsValid = false;
    invalidateStorageList();
    Serial.printf("CSV_VERIFY error=%u confirmed_rows=%lu confirmed_bytes=%u\n",
                  unsigned(localLogError), (unsigned long)currentLogObservationCount,
                  unsigned(expectedLogBytes));
    return false;
}

bool queueLocalCsv(const char *data, size_t length, verifiedCsv::Row row) {
    if (!localBatch.pending()) {
        static constexpr char header[] =
            "WigleWifi-1.6,appRelease=ADVWardriver,model=M5Stack Cardputer "
            "ADV,release=0.1,device=ADVWardriver,display=ST7789,board=ESP32-S3,"
            "brand=M5Stack,star=Sol,body=3,subBody=0\r\n"
            "MAC,SSID,AuthMode,FirstSeen,Channel,Frequency,RSSI,CurrentLatitude,"
            "CurrentLongitude,AltitudeMeters,AccuracyMeters,RCOIs,MfgrId,Type\r\n";
        static_assert(sizeof(header) - 1 <= verifiedCsv::Batch::maxRow, "CSV header too large");
        char path[sizeof(localBatch.path)];
        int n = snprintf(path, sizeof(path), "/sd%s", logPath.c_str());
        if (!sdReady || n <= 3 || n >= int(sizeof(path)) ||
            !localBatch.start(path, expectedLogBytes, header, sizeof(header) - 1))
            return localFailure(verifiedCsv::Error::Open);
    }
    return localBatch.push(data, length, row) || localFailure(verifiedCsv::Error::Invalid);
}

void serviceLocalWrites() {
    if (!localBatch.pending() || localBatch.sealed) return;
    NodeWrite job{};
    job.drive = nodeDrive;
    job.local = &localBatch;
    localBatch.sealed = sdWriteBusy = true;
    if (!nodeWriterOffer(job)) {
        localBatch.clear();
        sdWriteBusy = false;
        localFailure(verifiedCsv::Error::Queue);
    }
}

// Called on the main loop, including while Stop is draining a slow card.
void countLocalWrite(const NodeWrite &job) {
    if (job.local != &localBatch || !localBatch.sealed) return;
    sdWriteBusy = false;
    ++hardwareStats.flushes;
    if (job.elapsedUs > hardwareStats.maxFlushUs) hardwareStats.maxFlushUs = job.elapsedUs;
    auto confirmed = [](const verifiedCsv::Row &row) {
        ++observationCount;
        const bool first = ++currentLogObservationCount == 1;
        const bool legacy = row.peer != verifiedCsv::noPeer;
        trips.confirmedLocal(row.bluetooth ? triplog::Row::Bluetooth :
                             legacy ? triplog::Row::Node : triplog::Row::Wifi, row.gps, first);
        if (row.bluetooth) ++totalBtCount;
        else ++totalApCount;
        if (legacy) advNodesLegacySaved(row.peer);
        if (commitSignature(seenCaptureHashes, CAPTURE_SIGNATURE_SLOTS, row.signature))
            ++dedupeSignatureCount;
        cachedLogStatsValid = false;
    };
    if (job.drive != nodeDrive || !localBatch.finish(job.localError, expectedLogBytes, confirmed)) {
        localBatch.clear();
        localFailure(verifiedCsv::Error::Offset);
    } else if (job.localError != verifiedCsv::Error::None) {
        localFailure(job.localError);
    }
}

bool openLogFile() {
    if (!SD.exists("/wardrive")) {
        SD.mkdir("/wardrive");
    }

    uint16_t startOrdinal = activeLogFileOrdinal % 1000;
    for (uint16_t attempt = 0; attempt < 1000; ++attempt) {
        uint16_t i = (startOrdinal + attempt) % 1000;
        char path[24];
        snprintf(path, sizeof(path), "/wardrive/WD_%03d.CSV", i);
        if (!SD.exists(path)) {
            logPath = path;
            if (logPath != path) return false;
            activeLogFileOrdinal = (i + 1) % 1000;
            activeLogCaptureMode = captureMode;
            currentLogObservationCount = 0;
            // The worker creates the header with the first rows in one exclusive write.
            expectedLogBytes = 0;
            localLogActive = true;
            cachedLogStatsValid = false;
            invalidateStorageList();
            return localLogActive;
        }
        if ((attempt & 0x0F) == 0x0F) {
            feedGps();
            updateDiscoLed();
            delay(0);
        }
    }

    return false;
}

bool ensureLogFile() {
    if (sdWriteError || localLogError != verifiedCsv::Error::None) return false;
    if (localLogActive) {
        return true;
    }
    SdCapacity capacity;
    if (!readSdCapacity(capacity) || drive::space(capacity.total, capacity.used) != drive::Check::Ready) {
        return localFailure(verifiedCsv::Error::Space);
    }
    return openLogFile() || localFailure(verifiedCsv::Error::Open);
}

bool verifyStorageReadWrite() {
    if (!SD.exists("/wardrive") && !SD.mkdir("/wardrive")) {
        Serial.println("SD VERIFY mkdir failed");
        return false;
    }
    // Never remove a pre-existing file as part of a pre-drive check.
    snprintf(SD_TEST_PATH, sizeof(SD_TEST_PATH), "/wardrive/T%07lX.TMP",
             (unsigned long)(esp_random() & 0x0fffffff));
    if (SD.exists(SD_TEST_PATH)) return false;
    File file = SD.open(SD_TEST_PATH, FILE_WRITE);
    if (!file) {
        Serial.printf("SD VERIFY open-write failed path=%s errno=%d\n", SD_TEST_PATH, errno);
        return false;
    }
    uint8_t block[512];
    for (unsigned i = 0; i < sizeof(block); i++)
        block[i] = (uint8_t)(i ^ (i >> 8) ^ 0xa5);
    bool ok = true;
    for (unsigned offset = 0; offset < 4096; offset += sizeof(block))
        if (file.write(block, sizeof(block)) != sizeof(block)) {
            ok = false;
            break;
        }
    file.flush();
    Serial.printf("SD VERIFY wrote=%lu ok=%u\n", (unsigned long)file.size(), ok);
    file.close();
    file = SD.open(SD_TEST_PATH, FILE_READ);
    if (!file) {
        SD.remove(SD_TEST_PATH);
        Serial.println("SD VERIFY open-read failed");
        return false;
    }
    unsigned verified = 0;
    while (ok && verified < 4096) {
        int n = file.read(block, sizeof(block));
        if (n != sizeof(block)) {
            Serial.printf("SD VERIFY short read=%d at=%u\n", n, verified);
            ok = false;
            break;
        }
        for (unsigned i = 0; i < sizeof(block); i++)
            if (block[i] != (uint8_t)(i ^ (i >> 8) ^ 0xa5)) {
                Serial.printf("SD VERIFY mismatch at=%u got=%u\n", verified + i, block[i]);
                ok = false;
                break;
            }
        verified += sizeof(block);
    }
    file.close();
    bool removed = SD.remove(SD_TEST_PATH);
    Serial.printf("SD VERIFY read=%u ok=%u cleanup=%u\n", verified, ok, removed);
    return ok && verified == 4096 && removed;
}

void initStorage() {
    trips.clear();
    closeTripMeshLog();
    bool resumeMeshRadio = meshRadioSuspend();
    invalidateStorageList();
    pinMode(PIN_SD_CS, OUTPUT);
    digitalWrite(PIN_SD_CS, HIGH);
    pinMode(PIN_LCD_CS, OUTPUT);
    digitalWrite(PIN_LCD_CS, HIGH);
    pinMode(PIN_SD_MISO, INPUT_PULLUP);
    pinMode(PIN_SD_MOSI, OUTPUT);
    pinMode(PIN_SD_SCLK, OUTPUT);

    const uint32_t frequencies[] = {
        SD_SPI_FREQUENCY_HZ, 2000000, 1000000, 500000, 400000, 250000,
    };

    sdReady = false;
    clearSettingsCache();
    sdInitFrequencyHz = 0;
    SD.end();
    sharedSpi.end();
    delay(SD_POWER_SETTLE_MS);
    for (uint32_t frequency : frequencies) {
        for (uint8_t attempt = 1; attempt <= SD_INIT_ATTEMPTS_PER_SPEED; ++attempt) {
            Serial.printf("SD init try sck=%d miso=%d mosi=%d cs=%d hz=%lu attempt=%u\n",
                          PIN_SD_SCLK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS,
                          static_cast<unsigned long>(frequency), attempt);
            sharedSpi.begin(PIN_SD_SCLK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
            digitalWrite(PIN_LCD_CS, HIGH);
            digitalWrite(PIN_SD_CS, HIGH);
            sharedSpi.beginTransaction(SPISettings(400000, MSBFIRST, SPI_MODE0));
            for (uint8_t i = 0; i < 80; ++i) {
                sharedSpi.transfer(0xFF);
            }
            sharedSpi.endTransaction();
            delay(20);
            sdReady = SD.begin(PIN_SD_CS, sharedSpi, frequency);
            if (sdReady) {
                if (verifyStorageReadWrite()) {
                    sdInitFrequencyHz = frequency;
                    break;
                }
                Serial.printf("SD init verify failed hz=%lu attempt=%u\n",
                              static_cast<unsigned long>(frequency), attempt);
            }
            SD.end();
            sharedSpi.end();
            sdReady = false;
            delay(140);
        }
        if (sdReady) {
            break;
        }
    }

    if (sdReady) {
        if (!SD.exists("/wardrive")) {
            SD.mkdir("/wardrive");
        }
        SdCapacity capacity;
        bool capacityOk = readSdCapacity(capacity);
        lastCheck = drive::space(capacity.total, capacity.used);
        checkedFreeMiB = capacityOk ? (capacity.total - capacity.used) / 1048576 : 0;
        trips.mount(SD);
        Serial.printf("SD init ok hz=%lu card_type=%u card_size=%llu total=%llu\n",
                      static_cast<unsigned long>(sdInitFrequencyHz), SD.cardType(),
                      static_cast<unsigned long long>(SD.cardSize()),
                      static_cast<unsigned long long>(capacityOk ? capacity.total : 0));
    } else {
        Serial.println("SD init failed all speeds");
    }
    if (sdReady) recoverSettings();
    loadUiSettings();
    invalidateStorageList();
    meshRadioResume(resumeMeshRadio);
}

void initDisplay() {
    setupBacklight();
    bool displayOk = lcd->begin(20000000);
    if (displayOk) restoreUiFramebuffer();
    lcd->invertDisplay(false); // IPS=true makes this send INVON (library XOR convention).
    gfx->fillScreen(COLOR_BLACK);
    Serial.printf("ADV display mode=0 clock=20MHz begin=%s backlight=%d\n",
                  displayOk ? "ok" : "failed", digitalRead(PIN_LCD_BL));
    drawBootScreen("CHECKING STORAGE");
}

void releaseUiFramebuffer() {
    if (!uiCanvas) {
        return;
    }
    gfx = lcd;
    delete uiCanvas;
    displayBands.invalidate();
    uiCanvas = nullptr;
    Serial.printf("UI framebuffer released heap=%lu largest=%lu\n",
                  static_cast<unsigned long>(ESP.getFreeHeap()),
                  static_cast<unsigned long>(ESP.getMaxAllocHeap()));
}

void restoreUiFramebuffer() {
    if (uiCanvas) {
        return;
    }
    uiCanvas = new (std::nothrow) Arduino_Canvas_Indexed(240, 135, lcd);
    if (!uiCanvas || !uiCanvas->begin(GFX_SKIP_OUTPUT_BEGIN)) {
        delete uiCanvas;
        uiCanvas = nullptr;
        gfx = lcd;
        Serial.printf("UI framebuffer restore failed heap=%lu largest=%lu\n",
                      static_cast<unsigned long>(ESP.getFreeHeap()),
                      static_cast<unsigned long>(ESP.getMaxAllocHeap()));
        return;
    }
    // Arduino_GFX assigns palette entries lazily. Include unused entries in a
    // deterministic palette CRC without reading uninitialized storage.
    memset(uiCanvas->getColorIndex(), 0, COLOR_IDX_SIZE * sizeof(uint16_t));
    gfx = uiCanvas;
    invalidateUi();
    Serial.printf("UI framebuffer restored heap=%lu largest=%lu\n",
                  static_cast<unsigned long>(ESP.getFreeHeap()),
                  static_cast<unsigned long>(ESP.getMaxAllocHeap()));
}

void feedGps() {
    for (unsigned n = 0; n < 512 && gpsSerial.available(); n++) {
        gps.encode(static_cast<char>(gpsSerial.read()));
    }
    static uint32_t lastMeshEpoch = 0;
    uint32_t epoch = gpsEpochUtc();
    if (epoch && epoch != lastMeshEpoch) {
        lastMeshEpoch = epoch;
        meshRadioSetUtc(epoch);
    }
}

bool probeGpsBaud(uint32_t baud) {
    TinyGPSPlus probeGps;
    bool sawNmeaStart = false;
    uint32_t startedMs = millis();

    gpsSerial.end();
    delay(50);
    gpsSerial.begin(baud, SERIAL_8N1, PIN_GPS_RX, PIN_GPS_TX);

    while (millis() - startedMs < GPS_BAUD_PROBE_MS) {
        while (gpsSerial.available()) {
            char c = static_cast<char>(gpsSerial.read());
            if (c == '$') {
                sawNmeaStart = true;
            }
            probeGps.encode(c);
            if (sawNmeaStart && probeGps.passedChecksum() > 0) {
                return true;
            }
        }
        delay(1);
    }

    return false;
}

uint32_t detectGpsBaud() {
    constexpr uint32_t baudRates[] = {115200, 9600, 38400};
    for (uint32_t baud : baudRates) {
        if (probeGpsBaud(baud)) {
            return baud;
        }
    }

    gpsSerial.end();
    delay(50);
    gpsSerial.begin(GPS_FALLBACK_BAUD, SERIAL_8N1, PIN_GPS_RX, PIN_GPS_TX);
    return GPS_FALLBACK_BAUD;
}

void initGps() {
    gpsSerial.setRxBufferSize(GPS_UART_RX_BUFFER_BYTES);
    activeGpsBaud = detectGpsBaud();
    gpsSerial.end();
    delay(50);
    gpsSerial.begin(activeGpsBaud, SERIAL_8N1, PIN_GPS_RX, PIN_GPS_TX);
    gpsPortReady = true;
    Serial.printf("GPS active baud=%lu rx_gpio=%d tx_gpio=%d\n",
                  static_cast<unsigned long>(activeGpsBaud), PIN_GPS_RX, PIN_GPS_TX);
}

uint32_t wifiScanProtocolMask() {
    uint32_t protocol = WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N;
#if defined(WIFI_PROTOCOL_11AX) && SOC_WIFI_HE_SUPPORT
    protocol |= WIFI_PROTOCOL_11AX;
#endif
    return protocol;
}

void applyWifiScannerMode() {
    WiFi.setSleep(false);
    esp_err_t psErr = esp_wifi_set_ps(WIFI_PS_NONE);
    esp_err_t protocolErr = esp_wifi_set_protocol(WIFI_IF_STA, wifiScanProtocolMask());
    esp_err_t bandwidthErr = esp_wifi_set_bandwidth(WIFI_IF_STA, WIFI_BW_HT20);
    Serial.printf("WiFi scanner sta=11bgn%s ht20 ps=off protocol=%s bandwidth=%s ps=%s\n",
#if defined(WIFI_PROTOCOL_11AX) && SOC_WIFI_HE_SUPPORT
                  "ax",
#else
                  "",
#endif
                  esp_err_to_name(protocolErr), esp_err_to_name(bandwidthErr),
                  esp_err_to_name(psErr));
}

void applyWifiCompatibilityMode() {
    WiFi.setSleep(false);
    esp_err_t psErr = esp_wifi_set_ps(WIFI_PS_NONE);
    esp_err_t protocolErr = esp_wifi_set_protocol(
        WIFI_IF_STA, WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N);
    esp_err_t bandwidthErr = esp_wifi_set_bandwidth(WIFI_IF_STA, WIFI_BW_HT20);
    Serial.printf("WiFi compat sta=11bgn ht20 ps=off protocol=%s bandwidth=%s ps=%s\n",
                  esp_err_to_name(protocolErr), esp_err_to_name(bandwidthErr),
                  esp_err_to_name(psErr));
}

const char *wifiReasonName(uint8_t reason) {
    switch (reason) {
    case WIFI_REASON_UNSPECIFIED:
        return "UNSPECIFIED";
    case WIFI_REASON_AUTH_EXPIRE:
        return "AUTH_EXPIRE";
    case WIFI_REASON_AUTH_LEAVE:
        return "AUTH_LEAVE";
    case WIFI_REASON_DISASSOC_DUE_TO_INACTIVITY:
        return "DISASSOC_INACTIVITY";
    case WIFI_REASON_ASSOC_TOOMANY:
        return "ASSOC_TOOMANY";
    case WIFI_REASON_CLASS2_FRAME_FROM_NONAUTH_STA:
        return "NOT_AUTHED";
    case WIFI_REASON_CLASS3_FRAME_FROM_NONASSOC_STA:
        return "NOT_ASSOCED";
    case WIFI_REASON_ASSOC_LEAVE:
        return "ASSOC_LEAVE";
    case WIFI_REASON_ASSOC_NOT_AUTHED:
        return "ASSOC_NOT_AUTHED";
    case WIFI_REASON_DISASSOC_PWRCAP_BAD:
        return "PWRCAP_BAD";
    case WIFI_REASON_DISASSOC_SUPCHAN_BAD:
        return "SUPCHAN_BAD";
    case WIFI_REASON_BSS_TRANSITION_DISASSOC:
        return "BSS_TRANSITION";
    case WIFI_REASON_IE_INVALID:
        return "IE_INVALID";
    case WIFI_REASON_MIC_FAILURE:
        return "MIC_FAILURE";
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
        return "4WAY_HANDSHAKE_TIMEOUT";
    case WIFI_REASON_GROUP_KEY_UPDATE_TIMEOUT:
        return "GROUP_KEY_TIMEOUT";
    case WIFI_REASON_IE_IN_4WAY_DIFFERS:
        return "IE_4WAY_DIFFERS";
    case WIFI_REASON_GROUP_CIPHER_INVALID:
        return "GROUP_CIPHER_INVALID";
    case WIFI_REASON_PAIRWISE_CIPHER_INVALID:
        return "PAIRWISE_CIPHER_INVALID";
    case WIFI_REASON_AKMP_INVALID:
        return "AKMP_INVALID";
    case WIFI_REASON_UNSUPP_RSN_IE_VERSION:
        return "UNSUPP_RSN_IE_VERSION";
    case WIFI_REASON_INVALID_RSN_IE_CAP:
        return "INVALID_RSN_IE_CAP";
    case WIFI_REASON_802_1X_AUTH_FAILED:
        return "802_1X_AUTH_FAILED";
    case WIFI_REASON_CIPHER_SUITE_REJECTED:
        return "CIPHER_SUITE_REJECTED";
    case WIFI_REASON_STA_LEAVING:
        return "STA_LEAVING";
    case WIFI_REASON_PEER_INITIATED:
        return "PEER_INITIATED";
    case WIFI_REASON_AP_INITIATED:
        return "AP_INITIATED";
    case WIFI_REASON_AP_TSF_RESET:
        return "AP_TSF_RESET";
    case WIFI_REASON_ROAMING:
        return "ROAMING";
    case WIFI_REASON_ASSOC_COMEBACK_TIME_TOO_LONG:
        return "ASSOC_COMEBACK_TIME_TOO_LONG";
    case WIFI_REASON_BEACON_TIMEOUT:
        return "BEACON_TIMEOUT";
    case WIFI_REASON_NO_AP_FOUND:
        return "NO_AP_FOUND";
    case WIFI_REASON_AUTH_FAIL:
        return "AUTH_FAIL";
    case WIFI_REASON_ASSOC_FAIL:
        return "ASSOC_FAIL";
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
        return "HANDSHAKE_TIMEOUT";
    case WIFI_REASON_CONNECTION_FAIL:
        return "CONNECTION_FAIL";
    default:
        return "UNKNOWN";
    }
}

void clearWifiDisconnectReason() {
    lastWifiDisconnectReason = 0;
    lastWifiDisconnectMs = 0;
    firstWifiJoinFailureReason = 0;
    firstWifiJoinFailureMs = 0;
    sawWifiDisconnect = false;
}

uint8_t meaningfulWifiFailureReason() {
    if (firstWifiJoinFailureReason != 0) {
        return firstWifiJoinFailureReason;
    }
    if (lastWifiDisconnectReason != WIFI_REASON_STA_LEAVING) {
        return lastWifiDisconnectReason;
    }
    return lastWifiDisconnectReason;
}

void onWifiEvent(arduino_event_id_t event, arduino_event_info_t info) {
    if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
        lastWifiDisconnectReason = info.wifi_sta_disconnected.reason;
        lastWifiDisconnectMs = millis();
        sawWifiDisconnect = true;
        if (wifiJoinActive && firstWifiJoinFailureReason == 0 &&
            lastWifiDisconnectReason != WIFI_REASON_STA_LEAVING) {
            firstWifiJoinFailureReason = lastWifiDisconnectReason;
            firstWifiJoinFailureMs = lastWifiDisconnectMs;
        }
        Serial.printf("WiFi event=STA_DISCONNECTED reason=%u name=%s rssi=%d\n",
                      lastWifiDisconnectReason, wifiReasonName(lastWifiDisconnectReason),
                      WiFi.RSSI());
    } else if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
        wifiJoinActive = false;
        Serial.printf("WiFi event=STA_GOT_IP rssi=%d\n", WiFi.RSSI());
    }
}

void initWifiScanner() {
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    applyWifiScannerMode();
    WiFi.disconnect(false, true);
    Serial.println("WiFi scanner ready mode=STA sleep=off");
}

void onBleScanComplete(BLEScanResults results) {
    (void)results;
    bleScanRunning = false;
    lastBleScanFinishedMs = millis();
    if (!bleScanCancelled) {
        bleResultsReady = true;
    }
}

void initBleScanner() {
    if (bleReady && bleScan) {
        return;
    }

    bleReady = BLEDevice::init("ADVWardriver");
    if (!bleReady) {
        Serial.println("BLE scanner init failed");
        return;
    }

    bleScan = BLEDevice::getScan();
    if (!bleScan) {
        bleReady = false;
        Serial.println("BLE scanner unavailable");
        return;
    }

    bleScan->setActiveScan(BLE_ACTIVE_SCAN);
    bleScan->setInterval(BLE_SCAN_INTERVAL_MS);
    bleScan->setWindow(BLE_SCAN_WINDOW_MS);
    bleLowDutyProfile = false;
#if defined(CONFIG_NIMBLE_ENABLED)
    bleScan->setDuplicateFilter(true);
#endif
    lastBleScanFinishedMs = millis();
    Serial.printf("BLE scanner ready active=%s interval_ms=%u window_ms=%u duty=%u%%\n",
                  BLE_ACTIVE_SCAN ? "yes" : "no", BLE_SCAN_INTERVAL_MS, BLE_SCAN_WINDOW_MS,
                  static_cast<unsigned>((BLE_SCAN_WINDOW_MS * 100UL) / BLE_SCAN_INTERVAL_MS));
}

void configureBleScanner(bool lowDuty) {
    if (!bleScan)
        return;
    if (bleLowDutyProfile == lowDuty)
        return;
    bleScan->setActiveScan(false);
    bleScan->setInterval(lowDuty ? AXON_BLE_SCAN_INTERVAL_MS : BLE_SCAN_INTERVAL_MS);
    bleScan->setWindow(lowDuty ? AXON_BLE_SCAN_WINDOW_MS : BLE_SCAN_WINDOW_MS);
    bleLowDutyProfile = lowDuty;
    Serial.printf("BLE profile=%s interval_ms=%u window_ms=%u\n", lowDuty ? "idle-axon" : "capture",
                  lowDuty ? AXON_BLE_SCAN_INTERVAL_MS : BLE_SCAN_INTERVAL_MS,
                  lowDuty ? AXON_BLE_SCAN_WINDOW_MS : BLE_SCAN_WINDOW_MS);
}

uint8_t classifyAxon(BLEAdvertisedDevice &device, const String &mac) {
    uint8_t evidence = axonOui(mac.c_str()) ? AXON_EVIDENCE_OUI : AXON_EVIDENCE_NONE;
    if (device.haveManufacturerData()) {
        String data = device.getManufacturerData();
        if (data.length() >= 2 && static_cast<uint8_t>(data[0]) == 0x4D &&
            static_cast<uint8_t>(data[1]) == 0x03) {
            evidence |= AXON_EVIDENCE_COMPANY;
        }
    }
    for (uint16_t uuid : {0xFC81, 0xFE6B, 0xFE6C}) {
        if (device.isAdvertisingService(BLEUUID(uuid))) {
            evidence |= AXON_EVIDENCE_SERVICE;
            break;
        }
        for (int i = 0; i < device.getServiceDataUUIDCount(); ++i) {
            if (device.getServiceDataUUID(i).equals(BLEUUID(uuid))) {
                evidence |= AXON_EVIDENCE_SERVICE;
                break;
            }
        }
    }
    return evidence;
}

String axonEvidenceLabel(uint8_t evidence) {
    String label;
    if (evidence & AXON_EVIDENCE_COMPANY)
        label += "CID";
    if (evidence & AXON_EVIDENCE_SERVICE)
        label += label.length() ? "+UUID" : "UUID";
    if (evidence & AXON_EVIDENCE_OUI)
        label += label.length() ? "+OUI" : "OUI";
    return label;
}

void recordAxon(BLEAdvertisedDevice &device, const String &mac, uint8_t evidence) {
    uint32_t now = millis();
    int found = -1;
    for (uint8_t i = 0; i < axonRecentCount; ++i) {
        if (mac.equalsIgnoreCase(axonRecent[i].mac)) {
            found = i;
            break;
        }
    }
    bool alert = found < 0 || now - axonRecent[found].seenMs >= AXON_REPEAT_ALERT_MS;
    if (found < 0) {
        for (int i = 2; i > 0; --i)
            axonRecent[i] = axonRecent[i - 1];
        found = 0;
        axonRecent[0] = AxonRecent{};
        if (axonRecentCount < 3)
            ++axonRecentCount;
    }
    AxonRecent &hit = axonRecent[found];
    mac.toCharArray(hit.mac, sizeof(hit.mac));
    String name = device.haveName() ? device.getName() : "";
    size_t out = 0;
    for (size_t i = 0; i < name.length() && out < sizeof(hit.name) - 1; ++i) {
        uint8_t c = static_cast<uint8_t>(name[i]);
        hit.name[out++] = c >= 0x20 && c <= 0x7e ? static_cast<char>(c) : '?';
    }
    hit.name[out] = 0;
    hit.rssi = device.haveRSSI() ? device.getRSSI() : -127;
    hit.evidence |= evidence;
    if (hit.hits < UINT16_MAX)
        ++hit.hits;
    hit.seenMs = now;
    ++axonDetectionCount;
    Serial.printf("AXON candidate mac=%s rssi=%d evidence=%s confidence=%s\n", hit.mac, hit.rssi,
                  axonEvidenceLabel(hit.evidence).c_str(),
                  axonEvidenceCount(hit.evidence) > 1                              ? "STRONG"
                  : hit.evidence & (AXON_EVIDENCE_COMPANY | AXON_EVIDENCE_SERVICE) ? "LIKELY"
                                                                                   : "POSSIBLE");
    if (alert)
        beepShortChirp();
}

void resetBleResultWork() {
    blePendingResults = nullptr;
    blePendingResultIndex = 0;
    blePendingNewCount = 0;
    bleResultProcessingStartedMs = 0;
    bleResultsProcessing = false;
}

void resetWifiResultWork() {
    wifiResultsProcessing = false;
    wifiPendingNetworkCount = 0;
    wifiPendingResultIndex = 0;
    wifiPendingChannel = 0;
    wifiPendingNewCount = 0;
}

void shutdownBleScanner() {
    if (!bleReady && !BLEDevice::getInitialized()) {
        bleScan = nullptr;
        bleScanRunning = false;
        bleResultsReady = false;
        resetBleResultWork();
        bleLowDutyProfile = false;
        axonScanCycle = false;
        return;
    }

    bleScanCancelled = true;
    if (bleScan && bleScan->isScanning()) {
        bleScan->stop();
    }
    bleScanRunning = false;
    bleResultsReady = false;
    resetBleResultWork();
    if (bleScan) {
        bleScan->clearResults();
    }
    BLEDevice::deinit(false);
    bleScan = nullptr;
    bleReady = false;
    bleLowDutyProfile = false;
    axonScanCycle = false;
    Serial.println("BLE scanner released");
}

void stopCaptureScan() {
    if (scanRunning || WiFi.scanComplete() == WIFI_SCAN_RUNNING) {
        esp_wifi_scan_stop();
    }
    WiFi.scanDelete();
    scanRunning = false;
    lastScanStartedMs = 0;
    currentScanChannel = 0;
    resetWifiResultWork();
    advNodesReturnHome();

    bleScanCancelled = true;
    if (bleScan && bleScan->isScanning()) {
        bleScan->stop();
    }
    bleScanRunning = false;
    bleResultsReady = false;
    axonScanCycle = false;
    resetBleResultWork();
    if (bleScan) {
        bleScan->clearResults();
    }
}

void restoreCaptureRadio() {
    if (captureMode == CAPTURE_AP) {
        shutdownBleScanner();
        initWifiScanner();
        return;
    }

    WiFi.disconnect(false, true);
    WiFi.mode(WIFI_OFF);
    initBleScanner();
    configureBleScanner(false);
}

void setCaptureMode(CaptureMode mode) {
    captureChangePending = false;
    if (mode != captureMode && wardriveStarted && localWritesPending()) {
        requestedCaptureMode = mode;
        captureChangePending = true;
        return;
    }
    if (wardriveStarted && mode == CAPTURE_AP && !nodeAutoState.suppressed) {
        auto nodes = advNodesStatus();
        if (nodes.configured && (!nodes.writerReady || !nodes.inboxReady)) {
            setScreen(SCREEN_NODES);
            refreshUi(true);
            return;
        }
    }
    if (mode != captureMode && !uploadRunning && !uploadMode)
        advNodesSet(false);
    if (mode == captureMode || uploadRunning || uploadMode) {
        return;
    }

    CaptureMode previousMode = captureMode;
    stopCaptureScan();
    if (localLogActive) {
        finalizeActiveLogFile();
    }

    captureMode = mode;
    captureChannelPlanIndex = 0;
    latestNetworkCount = 0;
    latestBleDeviceCount = 0;
    lastScanFinishedMs = millis();
    lastBleScanFinishedMs = millis();
    restoreCaptureRadio();
    invalidateUi();
    Serial.printf("Capture mode changed from=%s to=%s wardrive=%s\n", captureModeName(previousMode),
                  captureModeName(captureMode), wardriveStarted ? "running" : "armed");
    refreshUi(true);
}

void toggleCaptureMode() {
    setCaptureMode(captureMode == CAPTURE_AP ? CAPTURE_BT : CAPTURE_AP);
}

bool toggleNodeMode() {
    auto nodes = advNodesStatus();
    nodeAutoState.probing = false;
    if (nodes.enabled) {
        nodeAutoState.suppressed = true;
        return advNodesSet(false);
    }
    if (!nodes.writerReady || !nodes.inboxReady) {
        setScreen(SCREEN_NODES);
        return false;
    }
    nodeAutoState.suppressed = false;
    stopCaptureScan();
    shutdownBleScanner();
    initWifiScanner();
    return advNodesSet(true);
}

void serviceNodeAutoDetect() {
    if (advNodesUpdateStatus().active)
        return;
    auto before = advNodesStatus();
    bool allowed = wardriveStarted && captureMode == CAPTURE_AP && !uploadMode &&
                   !uploadRunning && sdReady && before.writerReady && before.inboxReady;
    bool wasProbing = nodeAutoState.probing;
    node_auto_action action =
        node_auto_step(&nodeAutoState, millis(), allowed, before.configured, before.enabled,
                       before.online, NODE_AUTO_PROBE_MS, NODE_AUTO_RETRY_MS);
    if (action == NODE_AUTO_START) {
        stopCaptureScan();
        shutdownBleScanner();
        initWifiScanner();
        if (!advNodesSet(true)) {
            nodeAutoState.probing = false;
            nodeAutoState.next_ms = millis() + NODE_AUTO_RETRY_MS;
            Serial.println("Node auto-detect start failed; staying solo");
        } else {
            Serial.println("Node auto-detect probing paired peers on channel 6");
        }
    } else if (action == NODE_AUTO_STOP) {
        advNodesSet(false);
        Serial.println("Node auto-detect found no paired peer; resumed solo scan");
    } else if (wasProbing && !nodeAutoState.probing && before.online) {
        Serial.printf("Node auto-detect connected online=%u/%u\n", before.online,
                      before.configured);
    }
}

void serviceTripAlerts(bool finalCheck = false) {
    const bool live = wardriveStarted && trips.live();
    if (!live && !finalCheck && !trips.finishing()) {
        tripWarning = driveAlerts::Warning::None;
        return;
    }
    // Screen sleep suppresses redraws, not battery sampling or warnings.
    if (live) updateBattery();
    const uint32_t now = millis();
    const auto nodes = advNodesStatus();
    const auto report = trips.report(tripSample(), true);
    const bool storageError = !sdReady || sdWriteError || report.values.writeError ||
                              trips.summaryWriteFailed();
    const bool known = live && batteryMillivolts && now - lastValidBatteryMs <= 2 * BATTERY_SAMPLE_MS;
    const auto status = tripAlerts.update(now, {
        true, storageError,
        live && captureMode == CAPTURE_AP && nodes.enabled && !nodeAutoState.probing && !uploadMode,
        nodes.online, known, ui_battery_percent(batteryMillivolts, BATTERY_EMPTY_MV, BATTERY_FULL_MV),
        tripBeeps
    });
    tripWarning = status.warning;
    if (status.chirp) beepShortChirp();
}

void startScan() {
    auto nodes = advNodesStatus();
    if (advNodesUpdateStatus().active)
        return;
    if (captureMode != CAPTURE_AP || !wardriveStarted || uploadMode || scanRunning ||
        wifiResultsProcessing) {
        return;
    }

    uint32_t clusterEpoch = UINT32_MAX;
    if (nodes.enabled) {
        clusterEpoch = static_cast<uint32_t>(esp_timer_get_time() / 2000000);
        if (clusterEpoch == lastClusterScanEpoch || !advNodesCanScan(WIFI_MAX_MS_PER_CHANNEL))
            return;
    }

    if (!nodes.enabled)
        WiFi.mode(WIFI_STA);
    currentScanChannel = CAPTURE_CHANNEL_PLAN[captureChannelPlanIndex];
    int16_t result = WiFi.scanNetworks(true, true, WIFI_PASSIVE_SCAN, WIFI_MAX_MS_PER_CHANNEL,
                                       currentScanChannel);
    scanRunning = result == WIFI_SCAN_RUNNING;
    if (scanRunning) {
        if (nodes.enabled)
            lastClusterScanEpoch = clusterEpoch;
        lastScanStartedMs = millis();
        captureChannelPlanIndex = (captureChannelPlanIndex + 1) %
                                  (sizeof(CAPTURE_CHANNEL_PLAN) / sizeof(CAPTURE_CHANNEL_PLAN[0]));
        if (scanCount % 10 == 0) {
            Serial.printf("WiFi scan started channel=%u\n", currentScanChannel);
        }
    } else {
        ++scanStartFailureCount;
        Serial.printf("WiFi scan start result=%d channel=%u failures=%lu\n", result,
                      currentScanChannel, static_cast<unsigned long>(scanStartFailureCount));
        if (result >= 0) {
            if (nodes.enabled)
                lastClusterScanEpoch = clusterEpoch;
            handleScanResults(result);
        }
    }
}

void startBleScan() {
    if (captureMode != CAPTURE_BT || !wardriveStarted || uploadMode || !bleReady || !bleScan ||
        bleScanRunning || bleResultsReady || bleResultsProcessing || bleScan->isScanning()) {
        return;
    }

    axonScanCycle = false;
    configureBleScanner(false);
    bleScanCancelled = false;
    bleScan->clearResults();
    lastBleScanStartedMs = millis();
    bleScanRunning = bleScan->start(BLE_SCAN_DURATION_SECONDS, onBleScanComplete, false);
    if (!bleScanRunning) {
        ++bleScanStartFailureCount;
        lastBleScanFinishedMs = millis();
        Serial.printf("BLE scan start failed failures=%lu\n",
                      static_cast<unsigned long>(bleScanStartFailureCount));
    } else if (bleScanCount % 5 == 0) {
        Serial.printf("BLE scan started duration_s=%lu\n",
                      static_cast<unsigned long>(BLE_SCAN_DURATION_SECONDS));
    }
}

bool idleAxonAllowed() {
    auto nodes = advNodesStatus();
    return captureMode == CAPTURE_AP &&
           ui_axon_idle_allowed(axonDetectionEnabled, wardriveStarted, nodes.enabled,
                                uploadMode || uploadRunning || advNodesUpdateStatus().active);
}

void serviceAxonDetector() {
    bool allowed = idleAxonAllowed();
    if (!allowed) {
        if (captureMode == CAPTURE_AP && bleReady)
            shutdownBleScanner();
        return;
    }

    if (!bleReady || !bleScan) {
        initBleScanner();
        if (!bleReady || !bleScan)
            return;
        configureBleScanner(true);
        lastAxonScanFinishedMs = millis();
    }

    serviceBleResults();
    serviceBleWatchdog();
    if (bleScanRunning || bleResultsReady || bleResultsProcessing ||
        millis() - lastAxonScanFinishedMs < AXON_BLE_SCAN_PERIOD_MS)
        return;

    configureBleScanner(true);
    bleScanCancelled = false;
    bleScan->clearResults();
    axonScanCycle = true;
    lastBleScanStartedMs = millis();
    bleScanRunning = bleScan->start(AXON_BLE_SCAN_DURATION_SECONDS, onBleScanComplete, false);
    if (!bleScanRunning) {
        axonScanCycle = false;
        ++bleScanStartFailureCount;
        lastAxonScanFinishedMs = lastBleScanFinishedMs = millis();
        Serial.printf("AXON BLE scan start failed failures=%lu\n",
                      static_cast<unsigned long>(bleScanStartFailureCount));
    }
}

void serviceBleWatchdog() {
    if (!bleScanRunning || !bleScan || millis() - lastBleScanStartedMs < BLE_SCAN_WATCHDOG_MS) {
        return;
    }

    ++bleScanTimeoutCount;
    Serial.printf("BLE scan watchdog timeout count=%lu\n",
                  static_cast<unsigned long>(bleScanTimeoutCount));
    if (bleScan->isScanning()) {
        bleScan->stop();
    }
    bleScanRunning = false;
    bleResultsReady = true;
    lastBleScanFinishedMs = millis();
}

drive::Check checkDrive(bool preview) {
    auto nodes = advNodesStatus();
    bool cluster = captureMode == CAPTURE_AP && nodes.configured &&
                   (nodes.enabled || !nodeAutoState.suppressed);
    bool busy = wardriveStarted || localLogActive || meshRadioStatus().logOpen || uploadRequested ||
                !ui_capture_start_allowed(uploadRunning || uploadMode || advNodesUpdateStatus().active);
    bool mounted = sdReady;
    if (!busy) {
        checkedFreeMiB = 0;
        updateBattery();
    }
    auto result = drive::run(busy, trips.finishing() || advNodeWritesPending(), cluster,
        []() {
            invalidateStorageList();
            if (!sdReady) initStorage();
            return sdReady;
        },
        []() {
            SdCapacity capacity;
            if (!readSdCapacity(capacity)) return drive::space(0, 0);
            checkedFreeMiB = (capacity.total - capacity.used) / 1048576;
            return drive::space(capacity.total, capacity.used);
        },
        // initStorage already verified a newly mounted card.
        [mounted]() { return !mounted || verifyStorageReadWrite(); },
        []() { return recoverNodeWrites("/sd/wardrive"); },
        []() { return advNodesCheckStorage(); });
    // Local-only trips also need the SD worker.
    if (result == drive::Check::Ready && !nodeWriterStart()) result = drive::Check::Writer;
    if (!busy) {
        if (result != drive::Check::Draining)
            sdWriteError = result != drive::Check::Ready && result != drive::Check::Writer;
        if (preview || result != drive::Check::Ready) {
            pageMenuOpen = false;
            setScreen(SCREEN_DASHBOARD);
            lastCheck = result;
            bootCheck = false;
            showDriveCheck = true;
            refreshUi(true);
        }
    }
    nodes = advNodesStatus();
    Serial.printf("ADV_CHECK result=%s free_mib=%lu writer=%u inbox=%u cluster=%u "
                  "gps=%u battery_mv=%u online=%u/%u\n", drive::reason(result),
                  (unsigned long)checkedFreeMiB, nodes.writerReady, nodes.inboxReady,
                  cluster, gpsHasFreshFix(), batteryMillivolts, nodes.online, nodes.configured);
    return result;
}

void startWardrive() {
    if (wardriveStarted) return;
    // A completed write can still be waiting for the main loop. Account for
    // it against the old trip before checking whether a new one may start.
    serviceTrip();
    if (advNodeWritesPending()) advNodesDrainWrites();
    if (checkDrive(false) != drive::Check::Ready) return;

    // Reset only after admission. A failed R must leave the old trip intact.
    // The node-only path can finish without ever closing a local CSV.
    resetCaptureDedupe();
    observationCount = totalApCount = totalBtCount = interpolatedNodeRows = 0;
    duplicateApCount = duplicateBtCount = 0;
    latestNetworkCount = latestBleDeviceCount = 0;
    currentLogObservationCount = expectedLogBytes = 0;
    logPath = "";
    showDriveCheck = false;
    wardriveManualPaused = false;
    serialDumpLockout = false;

    nodeDrive = esp_random();
    advNodesBeginTrip(nodeDrive);
    trip = TripTrack{};
    trip.startedMs = millis();
    dashboardMotion = {};
    tripAlerts.reset();
    firstWriteIssue = nullptr;
    localBatch.clear();
    localLogError = verifiedCsv::Error::None;
    tripWarning = driveAlerts::Warning::None;
    trips.begin(SD, tripSample());
    wardriveStarted = true;
    setScreen(SCREEN_DASHBOARD);
    invalidateUi();
    captureChannelPlanIndex = 0;
    meshRadioResume(true);
    Serial.printf("Wardrive started mode=%s gps_fix=%s sats=%d log=deferred_until_first_row\n",
                  captureModeName(captureMode), gpsHasFreshFix() ? "yes" : "no", satelliteCount());
    refreshUi(true);
}

void serviceTrip() {
    if (!sdReady || (!trips.finishing() && !trips.due(tripTimeMs()))) return;
    if (advNodeWritesPending()) advNodesDrainWrites();
    bool busy = sdWriteBusy || advNodeWritesPending();
    const bool finalCheck = trips.finishing() && !busy;
    if (finalCheck && localLogActive) finalizeActiveLogFile();
    trips.service(SD, tripSample(), busy);
    if (finalCheck) {
        if (showDriveCheck && lastCheck == drive::Check::Draining) showDriveCheck = false;
        serviceTripAlerts(true);
    }
}

// Stop admitting rows and drain any in-flight block on every stop path, including
// uploads and USB operations. Don't change the caller's screen here.
void finishTrip() {
    captureChangePending = false;
    serviceLocalWrites();
    if (trips.live()) trips.stop(tripSample());
    trip = TripTrack{};
    serviceTrip();
}

void stopWardrive(bool manual) {
    if (!wardriveStarted && manual) {
        wardriveManualPaused = true;
        closeTripMeshLog();
        refreshUi(true);
        return;
    }

    wardriveStarted = false;
    wardriveManualPaused = manual;
    stopCaptureScan();
    if (localLogActive && !advNodeWritesPending()) {
        finalizeActiveLogFile();
    }
    closeTripMeshLog();
    finishTrip();
    Serial.printf("Wardrive stopped manual=%s log=%s observations=%lu\n", manual ? "yes" : "no",
                  logPath.length() ? logPath.c_str() : "none",
                  static_cast<unsigned long>(observationCount));
    setScreen(SCREEN_TRIP_STATS);
    refreshUi(true);
}

struct AdvFix {
    uint32_t seenMs;
    bool valid, altitudeValid;
    double lat, lon, altitude;
    char utc[24];
};
constexpr unsigned GPS_TRACK_POINTS = 360;
constexpr uint32_t GPS_TRACK_SAMPLE_MS = 1000;
constexpr uint32_t GPS_TRACK_RETENTION_MS = 300000;
constexpr uint32_t GPS_INTERPOLATION_FLAG_MS = 2000;
AdvFix fixes[GPS_TRACK_POINTS];
unsigned fixNext;
unsigned fixCount;
const AdvFix *nodeFix = nullptr;
AdvFix currentFix() {
    AdvFix f = {};
    f.seenMs = millis();
    f.valid = gpsHasFreshFix();
    f.lat = gps.location.lat();
    f.lon = gps.location.lng();
    f.altitude = gps.altitude.meters();
    f.altitudeValid = gps.altitude.isValid() && gps.altitude.age() < GPS_STALE_MS;
    if (f.valid) {
        String stamp;
        appendTimestampUtc(stamp);
        stamp.toCharArray(f.utc, sizeof(f.utc));
    }
    return f;
}

void serviceMeshRadio() {
    MeshRadioPacket packet = {};
    bool receivedPacket = meshRadioPoll(packet);
    MeshRadioMessage message = {};
    while (meshRadioMessagePoll(message)) {
        if (!message.outgoing && meshMessageBeeps)
            beepShortChirp();
        meshChatRecent[2] = meshChatRecent[1];
        meshChatRecent[1] = meshChatRecent[0];
        MeshChatRecent &recent = meshChatRecent[0];
        memset(&recent, 0, sizeof(recent));
        strncpy(recent.text, message.text, sizeof(recent.text) - 1);
        strncpy(recent.channel, message.channel, sizeof(recent.channel) - 1);
        recent.timestamp = message.timestamp;
        recent.hops = message.hops;
        recent.repeatersHeard = message.outgoing ? 0 : message.hops;
        recent.channelIndex = message.channelIndex;
        recent.outgoing = message.outgoing;
        if (meshChatRecentCount < 3)
            ++meshChatRecentCount;
    }
    if (!receivedPacket) {
        meshRadioFlush(false);
        return;
    }
    if (packet.isAdvert) {
        meshRecent[2] = meshRecent[1];
        meshRecent[1] = meshRecent[0];
        MeshRecent &recent = meshRecent[0];
        snprintf(recent.id, sizeof(recent.id), "%02x%02x%02x%02x", packet.advert.public_key[0],
                 packet.advert.public_key[1], packet.advert.public_key[2],
                 packet.advert.public_key[3]);
        const char *name = packet.advert.name[0] ? packet.advert.name : recent.id;
        size_t n = 0;
        for (; name[n] && n < sizeof(recent.name) - 1; n++) {
            uint8_t c = static_cast<uint8_t>(name[n]);
            recent.name[n] = (c >= 0x20 && c <= 0x7e) ? static_cast<char>(c) : '?';
        }
        recent.name[n] = 0;
        recent.role = "?CRMS"[packet.advert.role];
        recent.rssi = static_cast<int16_t>(packet.rssi);
        recent.snr = packet.snr;
        recent.hops = packet.advert.path_hops;
        recent.wdgEligible = packet.wdgEligible;
        recent.seenMs = millis();
        if (meshRecentCount < 3)
            ++meshRecentCount;
    }
    if (!wardriveStarted || !sdReady || !packet.isAdvert)
        return;
    AdvFix fix = currentFix();
    String stamp;
    appendTimestampUtc(stamp);
    if (!meshRadioLog(packet, stamp.c_str(), fix.valid, fix.lat, fix.lon)) {
        failTripWrite("Mesh log write failed");
        Serial.println("MeshCore advert received but SD log write failed");
    }
}
void rememberFix() {
    static uint32_t last;
    if (millis() - last < GPS_TRACK_SAMPLE_MS)
        return;
    last = millis();
    fixes[fixNext] = currentFix();
    fixNext = (fixNext + 1) % GPS_TRACK_POINTS;
    if (fixCount < GPS_TRACK_POINTS)
        ++fixCount;
    updateTripTrack();
}

bool fixForObservation(uint32_t seenMs, AdvFix &result, bool &interpolated) {
    const AdvFix *before = nullptr;
    const AdvFix *after = nullptr;
    const AdvFix *nearest = nullptr;
    uint32_t nearestDistance = UINT32_MAX;
    for (unsigned i = 0; i < fixCount; ++i) {
        const AdvFix &fix = fixes[i];
        if (!fix.valid)
            continue;
        int32_t delta = static_cast<int32_t>(fix.seenMs - seenMs);
        uint32_t distance = delta < 0 ? static_cast<uint32_t>(-static_cast<int64_t>(delta))
                                      : static_cast<uint32_t>(delta);
        if (distance < nearestDistance) {
            nearest = &fix;
            nearestDistance = distance;
        }
        if (delta <= 0 && (!before || static_cast<int32_t>(fix.seenMs - before->seenMs) > 0)) {
            before = &fix;
        }
        if (delta >= 0 && (!after || static_cast<int32_t>(after->seenMs - fix.seenMs) > 0)) {
            after = &fix;
        }
    }
    if (!nearest || nearestDistance > GPS_TRACK_RETENTION_MS)
        return false;
    result = *nearest;
    interpolated = nearestDistance > GPS_INTERPOLATION_FLAG_MS;
    if (before && after && before != after) {
        uint32_t span = after->seenMs - before->seenMs;
        uint32_t elapsed = seenMs - before->seenMs;
        if (span && elapsed <= span) {
            double ratio = static_cast<double>(elapsed) / static_cast<double>(span);
            result.lat = before->lat + (after->lat - before->lat) * ratio;
            result.lon = before->lon + (after->lon - before->lon) * ratio;
            if (before->altitudeValid && after->altitudeValid) {
                result.altitude = before->altitude + (after->altitude - before->altitude) * ratio;
                result.altitudeValid = true;
            }
        }
    }
    return true;
}

void updateTripTrack() {
    uint32_t now = millis();
    if (!trips.live() || !gpsHasFreshFix() || now - trip.lastTrackMs < 1000)
        return;
    trip.lastTrackMs = now;
    double latitude = gps.location.lat();
    double longitude = gps.location.lng();
    if (trip.hasTrackPoint) {
        double moved = TinyGPSPlus::distanceBetween(trip.lastLatitude, trip.lastLongitude, latitude,
                                                    longitude);
        if (moved >= 2.0 && moved <= 250.0)
            trip.distanceMeters += moved;
    }
    trip.lastLatitude = latitude;
    trip.lastLongitude = longitude;
    trip.hasTrackPoint = true;
}

void formatWifiRow(const char *ssid, size_t ssidLength, const uint8_t *bssid,
                   wifi_auth_mode_t authMode, int32_t channel, int32_t rssi, const AdvFix &fix,
                   String &row, const char *type) {
    char mac[18];
    snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X", bssid[0], bssid[1], bssid[2],
             bssid[3], bssid[4], bssid[5]);
    row.remove(0);
    row.reserve(256);
    row += mac;
    row += ',';
    appendCsvEscapedSanitized(row, ssid, ssidLength, 32);
    row += ',';
    row += wigleAuthMode(authMode);
    row += ',';
    row += fix.utc;
    row += ',';
    row += channel;
    row += ',';
    row += wifiFrequencyMhz(channel);
    row += ',';
    row += rssi;
    row += ',';

    if (fix.valid) {
        char number[24];
        snprintf(number, sizeof(number), "%.7f", fix.lat);
        row += number;
        row += ',';
        snprintf(number, sizeof(number), "%.7f", fix.lon);
        row += number;
        row += ',';
        if (fix.altitudeValid) {
            snprintf(number, sizeof(number), "%.1f", fix.altitude);
            row += number;
        }
        row += ',';
        // HDOP is not horizontal accuracy in metres. Leave accuracy unavailable.
    } else {
        row += ",,,";
    }
    row += ",,,";
    row += type;
    row += "\r\n";
}

bool writeObservation(const char *ssid, size_t ssidLength, const uint8_t *bssid,
                      wifi_auth_mode_t authMode, int32_t channel, int32_t rssi,
                      uint8_t peer = verifiedCsv::noPeer) {
    AdvFix fix = nodeFix ? *nodeFix : currentFix();
    if (!fix.valid) {
        return false;
    }
    if (!ensureLogFile()) return false;

    String &row = captureRowBuffer;
    formatWifiRow(ssid, ssidLength, bssid, authMode, channel, rssi, fix, row, "WIFI");
    return queueLocalCsv(row.c_str(), row.length(), {apSignature(bssid), peer, false, fix.valid});
}

static size_t signatureSlot(uint32_t hash) {
    size_t slot = hash % CAPTURE_SIGNATURE_SLOTS;
    for (size_t probes = 0; probes < CAPTURE_SIGNATURE_SLOTS; ++probes) {
        if (!seenCaptureHashes[slot] || seenCaptureHashes[slot] == hash)
            return slot;
        slot = (slot + 1) % CAPTURE_SIGNATURE_SLOTS;
    }
    return CAPTURE_SIGNATURE_SLOTS;
}
void prepareNodeWrite(NodeWrite &j, const cl_observation &o, bool capture) {
    memcpy(j.bssid, o.bssid, 6);
    j.drive = nodeDrive;
    if (!sdReady) {
        j.result = CL_SD_ERROR;
        return;
    }
    if (!capture) {
        j.result = CL_INACTIVE;
        return;
    }
    size_t slot = signatureSlot(apSignature(o.bssid));
    if (slot < CAPTURE_SIGNATURE_SLOTS && (durableSignatures[slot / 8] & (1u << (slot % 8)))) {
        j.result = CL_DUPLICATE;
        return;
    }
    AdvFix best{};
    if (!fixForObservation(o.seen_ms, best, j.interpolated)) {
        j.result = CL_NO_POSITION;
        return;
    }
    String row;
    formatWifiRow(o.ssid, o.ssid_len, o.bssid, (wifi_auth_mode_t)o.auth, o.channel, o.rssi, best,
                  row, "WIFI");
    if (row.length() < 2 || row.length() >= sizeof(j.row) || !row.endsWith("\r\n")) {
        j.fault = NodeFault::Format;
        j.result = CL_SD_ERROR;
        return;
    }
    row.toCharArray(j.row, sizeof(j.row));
    j.result = CL_QUEUED;
}
void countNodeWrite(const NodeWrite &j) {
    if (j.drive != nodeDrive) return;
    if (j.result == CL_SD_ERROR) failTripWrite(nodeFaultHint(j.fault));
    if (j.result != CL_SAVED) return;
    uint32_t hash = apSignature(j.bssid);
    size_t slot = signatureSlot(hash);
    if (slot < CAPTURE_SIGNATURE_SLOTS) {
        seenCaptureHashes[slot] = hash;
        durableSignatures[slot / 8] |= 1u << (slot % 8);
    }
    ++totalApCount;
    if (j.interpolated)
        ++interpolatedNodeRows;
    ++observationCount;
    trips.clusterRow();
    cachedLogStatsValid = false;
}
bool advLogNode(const cl_observation &o, uint8_t peer) {
    if (!wardriveStarted || captureMode != CAPTURE_AP)
        return false;
    AdvFix best{};
    bool interpolated = false;
    if (!fixForObservation(o.seen_ms, best, interpolated))
        return false;
    (void)interpolated;
    uint32_t signature = apSignature(o.bssid);
    if (signatureKnown(seenCaptureHashes, CAPTURE_SIGNATURE_SLOTS, signature))
        return false;
    nodeFix = &best;
    bool staged = writeObservation(o.ssid, o.ssid_len, o.bssid,
                                   static_cast<wifi_auth_mode_t>(o.auth), o.channel, o.rssi, peer);
    nodeFix = nullptr;
    return staged;
}

bool writeBleObservation(BLEAdvertisedDevice &device, const String &mac, uint32_t signature) {
    if (REQUIRE_GPS_FIX_TO_LOG && !gpsHasFreshFix()) {
        return false;
    }
    if (!ensureLogFile()) return false;

    String &row = captureRowBuffer;
    row.remove(0);
    row.reserve(256);
    row += mac;
    row += ',';
    if (device.haveName()) {
        appendCsvEscapedSanitized(row, device.getName(), 48);
    }
    row += ",[BLE],";
    appendTimestampUtc(row);
    row += ",0,0,";
    row += (device.haveRSSI() ? device.getRSSI() : 0);
    row += ',';

    const bool hasFix = gpsHasFreshFix();
    if (hasFix) {
        char number[24];
        snprintf(number, sizeof(number), "%.7f", gps.location.lat());
        row += number;
        row += ',';
        snprintf(number, sizeof(number), "%.7f", gps.location.lng());
        row += number;
        row += ',';
        if (gps.altitude.isValid()) {
            snprintf(number, sizeof(number), "%.1f", gps.altitude.meters());
            row += number;
        }
        row += ',';
        // HDOP is not horizontal accuracy in metres. Leave accuracy unavailable.
    } else {
        row += ",,,";
    }
    row += ",,,BLE\r\n";

    return queueLocalCsv(row.c_str(), row.length(), {signature, verifiedCsv::noPeer, true, hasFix});
}

void handleScanResults(int networkCount) {
    scanRunning = false;
    advNodesReturnHome();
    lastScanStartedMs = 0;
    lastScanFinishedMs = millis();
    latestNetworkCount = max(networkCount, 0);
    wifiPendingChannel = currentScanChannel;
    if (wifiPendingChannel >= 1 && wifiPendingChannel <= 11) {
        channelNetworkCounts[wifiPendingChannel - 1] =
            static_cast<uint8_t>(min(latestNetworkCount, 255));
    }
    ++scanCount;
    if (REQUIRE_GPS_FIX_TO_LOG && !gpsHasFreshFix()) {
        Serial.printf("WiFi scan=%d channel=%u ignored=no_gps_fix\n", latestNetworkCount,
                      wifiPendingChannel);
        WiFi.scanDelete();
        resetWifiResultWork();
        if (wardriveStarted) {
            startScan();
        }
        refreshUi(false);
        return;
    }

    wifiPendingNetworkCount = latestNetworkCount;
    wifiPendingResultIndex = 0;
    wifiPendingNewCount = 0;
    wifiResultsProcessing = true;
}

void serviceWifiResults() {
    if (!wifiResultsProcessing) {
        return;
    }

    uint32_t sliceStartedUs = micros();
    uint8_t processedThisLoop = 0;
    while (wifiPendingResultIndex < wifiPendingNetworkCount) {
        if (!localRowsReady(1)) break; // Leave the next result in place while SD is busy.
        int resultIndex = wifiPendingResultIndex++;
        wifi_ap_record_t *record =
            static_cast<wifi_ap_record_t *>(WiFi.getScanInfoByIndex(resultIndex));
        if (record != nullptr) {
            uint32_t signature = apSignature(record->bssid);
            if (signatureKnown(seenCaptureHashes, CAPTURE_SIGNATURE_SLOTS, signature)) {
                ++duplicateApCount;
            } else if (writeObservation(reinterpret_cast<const char *>(record->ssid),
                                        strnlen(reinterpret_cast<const char *>(record->ssid),
                                                sizeof(record->ssid)),
                                        record->bssid, record->authmode, record->primary,
                                        record->rssi)) {
                ++wifiPendingNewCount;
            }
        }
        feedGps();

        ++processedThisLoop;
        if (processedThisLoop >= WIFI_RESULTS_PER_LOOP ||
            micros() - sliceStartedUs >= WIFI_RESULT_SLICE_BUDGET_US) {
            break;
        }
    }

    if (wifiPendingResultIndex < wifiPendingNetworkCount) {
        return;
    }

    uint32_t now = millis();
    if (wifiPendingNewCount > 0 && wifiPendingChannel >= 1 && wifiPendingChannel <= 11) {
        channelNewHitMs[wifiPendingChannel - 1] = now;
    }
    bool progressLogDue = now - lastWifiProgressLogMs >= 750;
    if ((wifiPendingNewCount > 0 && progressLogDue) || scanCount % 25 == 0) {
        lastWifiProgressLogMs = now;
        Serial.printf("WiFi scan=%d channel=%u staged=%lu total=%lu file_ap=%lu duplicates=%lu\n",
                      latestNetworkCount, wifiPendingChannel,
                      static_cast<unsigned long>(wifiPendingNewCount),
                      static_cast<unsigned long>(totalApCount),
                      static_cast<unsigned long>(currentLogObservationCount),
                      static_cast<unsigned long>(duplicateApCount));
    }

    WiFi.scanDelete();
    resetWifiResultWork();
    lastScanFinishedMs = millis();
    if (wardriveStarted) {
        startScan();
    }
    refreshUi(false);
}

void serviceBleResults() {
    if (!bleScan || (!bleResultsReady && !bleResultsProcessing)) {
        return;
    }

    if (!bleResultsProcessing) {
        bleResultsReady = false;
        blePendingResults = bleScan->getResults();
        latestBleDeviceCount = blePendingResults ? max(blePendingResults->getCount(), 0) : 0;
        blePendingResultIndex = 0;
        blePendingNewCount = 0;
        bleResultsProcessing = true;
        ++bleScanCount;
        if (axonScanCycle)
            ++axonScanCount;

        bool invalidAxonCycle = axonScanCycle && !idleAxonAllowed();
        bool invalidCaptureCycle =
            !axonScanCycle && (captureMode != CAPTURE_BT || !wardriveStarted ||
                               (REQUIRE_GPS_FIX_TO_LOG && !gpsHasFreshFix()));
        if (invalidAxonCycle || invalidCaptureCycle) {
            Serial.printf("BLE scan=%d ignored mode=%s wardrive=%s gps_fix=%s\n",
                          latestBleDeviceCount, captureModeName(captureMode),
                          wardriveStarted ? "running" : "stopped", gpsHasFreshFix() ? "yes" : "no");
            bleScan->clearResults();
            resetBleResultWork();
            axonScanCycle = false;
            lastAxonScanFinishedMs = millis();
            lastBleScanFinishedMs = millis();
            return;
        }

        bleResultProcessingStartedMs = millis();
    }

    uint32_t sliceStartedUs = micros();
    uint8_t processedThisLoop = 0;
    while (blePendingResults && blePendingResultIndex < latestBleDeviceCount &&
           blePendingResults->getCount() > 0) {
        if (!localRowsReady(1)) break;
        // Removing the first entry keeps each lookup constant-time instead of
        // repeatedly walking the result map from its beginning for every index.
        BLEAdvertisedDevice device = blePendingResults->getDevice(0);
        BLEAddress deviceAddress = device.getAddress();
        uint32_t signature = btSignature(deviceAddress.getNative());
        bleScan->erase(deviceAddress);
        ++blePendingResultIndex;

        String address = deviceAddress.toString();
        address.toUpperCase();
        if (axonScanCycle) {
            uint8_t evidence = classifyAxon(device, address);
            if (evidence != AXON_EVIDENCE_NONE) {
                recordAxon(device, address, evidence);
                if (signatureKnown(seenCaptureHashes, CAPTURE_SIGNATURE_SLOTS, signature)) {
                    ++duplicateBtCount;
                } else if (writeBleObservation(device, address, signature)) {
                    ++blePendingNewCount;
                }
            }
        } else if (signatureKnown(seenCaptureHashes, CAPTURE_SIGNATURE_SLOTS, signature)) {
            ++duplicateBtCount;
        } else if (writeBleObservation(device, address, signature)) {
            ++blePendingNewCount;
        }
        feedGps();

        ++processedThisLoop;
        if (processedThisLoop >= BLE_RESULTS_PER_LOOP ||
            micros() - sliceStartedUs >= BLE_RESULT_SLICE_BUDGET_US) {
            break;
        }
    }

    if (blePendingResults && blePendingResultIndex < latestBleDeviceCount &&
        blePendingResults->getCount() > 0) {
        return;
    }

    lastBleResultProcessingMs = millis() - bleResultProcessingStartedMs;
    maxBleResultProcessingMs = max(maxBleResultProcessingMs, lastBleResultProcessingMs);
    if (blePendingNewCount > 0 || bleScanCount % 5 == 0 || axonScanCycle) {
        Serial.printf("BLE scan=%d profile=%s staged=%lu total=%lu file_bt=%lu duplicates=%lu "
                      "process_ms=%lu max_process_ms=%lu\n",
                      latestBleDeviceCount, axonScanCycle ? "cluster-axon" : "capture",
                      static_cast<unsigned long>(blePendingNewCount),
                      static_cast<unsigned long>(totalBtCount),
                      static_cast<unsigned long>(currentLogObservationCount),
                      static_cast<unsigned long>(duplicateBtCount),
                      static_cast<unsigned long>(lastBleResultProcessingMs),
                      static_cast<unsigned long>(maxBleResultProcessingMs));
    }
    bleScan->clearResults();
    resetBleResultWork();
    if (axonScanCycle)
        lastAxonScanFinishedMs = millis();
    axonScanCycle = false;
    lastBleScanFinishedMs = millis();
    refreshUi(false);
}

void printGpsStatus() {
    Serial.printf("GPS baud=%lu rx_gpio=%d tx_gpio=%d chars=%lu sentences=%lu failed_checksum=%lu "
                  "sats=%d fix=%s age_ms=%lu\n",
                  static_cast<unsigned long>(activeGpsBaud), PIN_GPS_RX, PIN_GPS_TX,
                  static_cast<unsigned long>(gps.charsProcessed()),
                  static_cast<unsigned long>(gps.passedChecksum()),
                  static_cast<unsigned long>(gps.failedChecksum()), satelliteCount(),
                  gpsHasFreshFix() ? "yes" : "no",
                  gps.location.isValid() ? static_cast<unsigned long>(gps.location.age()) : 0UL);
}

void printWifiStatus() {
    Serial.printf(
        "WiFi capture_mode=%s mode=%d status=%d scan_running=%s processing=%s progress=%d/%d "
        "channel=%u scan_complete=%d scans=%lu latest=%d total=%lu file_ap=%lu dedupe=%lu "
        "duplicates=%lu start_failures=%lu free_heap=%lu min_heap=%lu last_finish_ms=%lu\n",
        captureModeName(captureMode), static_cast<int>(WiFi.getMode()),
        static_cast<int>(WiFi.status()), scanRunning ? "yes" : "no",
        wifiResultsProcessing ? "yes" : "no", wifiPendingResultIndex, wifiPendingNetworkCount,
        currentScanChannel, WiFi.scanComplete(), static_cast<unsigned long>(scanCount),
        latestNetworkCount, static_cast<unsigned long>(totalApCount),
        static_cast<unsigned long>(currentLogObservationCount),
        static_cast<unsigned long>(dedupeSignatureCount),
        static_cast<unsigned long>(duplicateApCount),
        static_cast<unsigned long>(scanStartFailureCount),
        static_cast<unsigned long>(ESP.getFreeHeap()),
        static_cast<unsigned long>(ESP.getMinFreeHeap()),
        static_cast<unsigned long>(lastScanFinishedMs));
}

void printBleStatus() {
    Serial.printf(
        "BLE capture_mode=%s ready=%s running=%s profile=%s results_ready=%s processing=%s "
        "progress=%d/%d scans=%lu latest=%d total=%lu file_bt=%lu axon_enabled=%u axon_scans=%lu "
        "axon_hits=%lu dedupe=%lu duplicates=%lu start_failures=%lu timeouts=%lu process_ms=%lu "
        "max_process_ms=%lu free_heap=%lu min_heap=%lu last_finish_ms=%lu\n",
        captureModeName(captureMode), bleReady ? "yes" : "no", bleScanRunning ? "yes" : "no",
        axonScanCycle ? "cluster-axon" : "capture", bleResultsReady ? "yes" : "no",
        bleResultsProcessing ? "yes" : "no", blePendingResultIndex, latestBleDeviceCount,
        static_cast<unsigned long>(bleScanCount), latestBleDeviceCount,
        static_cast<unsigned long>(totalBtCount),
        static_cast<unsigned long>(currentLogObservationCount), axonDetectionEnabled,
        static_cast<unsigned long>(axonScanCount), static_cast<unsigned long>(axonDetectionCount),
        static_cast<unsigned long>(dedupeSignatureCount),
        static_cast<unsigned long>(duplicateBtCount),
        static_cast<unsigned long>(bleScanStartFailureCount),
        static_cast<unsigned long>(bleScanTimeoutCount),
        static_cast<unsigned long>(lastBleResultProcessingMs),
        static_cast<unsigned long>(maxBleResultProcessingMs),
        static_cast<unsigned long>(ESP.getFreeHeap()),
        static_cast<unsigned long>(ESP.getMinFreeHeap()),
        static_cast<unsigned long>(lastBleScanFinishedMs));
}

void printStorageStatus() {
    uint8_t cardType = sdReady ? SD.cardType() : CARD_NONE;
    uint64_t cardSize = sdReady ? SD.cardSize() : 0;
    SdCapacity capacity;
    bool capacityOk = readSdCapacity(capacity);
    uint64_t totalBytes = capacityOk ? capacity.total : 0;
    uint64_t usedBytes = capacityOk ? capacity.used : 0;
    Serial.printf(
        "SD ready=%s card_type=%u spi_hz=%lu card_size=%llu total=%llu used=%llu\n",
        sdReady ? "yes" : "no", cardType,
        static_cast<unsigned long>(sdInitFrequencyHz ? sdInitFrequencyHz : SD_SPI_FREQUENCY_HZ),
        static_cast<unsigned long long>(cardSize), static_cast<unsigned long long>(totalBytes),
        static_cast<unsigned long long>(usedBytes));
}

bool csvLogPath(const String &path) {
    return path.startsWith("/wardrive/") && path.endsWith(".CSV");
}

bool storageLogPath(const String &path) {
    return csvLogPath(path) || (path.startsWith("/wardrive/") && path.endsWith(".MCL"));
}

String fileNameFromPath(const String &path) {
    int slash = path.lastIndexOf('/');
    if (slash < 0) {
        return path;
    }
    return path.substring(slash + 1);
}

String trimFileText(String value) {
    value.trim();
    value.replace("\r", "");
    value.replace("\n", "");
    return value;
}

constexpr const char *settingsPaths[] = {
    WIFI_SSID_PATH, WIFI_PASSWORD_PATH, WDG_API_KEY_PATH, UI_THEME_PATH, LED_MODE_PATH,
    SCREEN_SAVER_PATH, DISPLAY_MODE_PATH, PICKUP_WAKE_PATH, MESH_BEEP_PATH,
    TRIP_BEEP_PATH, AXON_DETECT_PATH, CONFIG_BACKUP_PATH
};
constexpr size_t settingCount = sizeof(settingsPaths) / sizeof(settingsPaths[0]);
static_assert(settingCount <= 16, "Settings recovery mask too small");
uint16_t unresolvedSettings = 0;

bool settingReady(const char *path) {
    for (size_t i = 0; unresolvedSettings && i < settingCount; ++i)
        if ((unresolvedSettings & (1u << i)) && !strcmp(path, settingsPaths[i])) return false;
    return true;
}

void clearSettingsCache() {
    settingsSsid = settingsPassword = settingsEditValue = "";
    settingsEditing = false;
    forgetPrompt.cancel();
    settingsNotice = "";
    unresolvedSettings = 0;
    settingsRecoveryError = false;
}

void recoverSettings() {
    unresolvedSettings = 0;
    for (size_t i = 0; i < settingCount; ++i) {
        if (!settingsStore::recover(SD, settingsPaths[i])) unresolvedSettings |= 1u << i;
    }
    settingsRecoveryError = unresolvedSettings != 0;
    if (settingsRecoveryError) settingsNotice = "CHECK SD / SETTINGS NEED REVIEW";
}

bool maintenanceReady() {
    return sdReady && !wardriveStarted && !trips.finishing() && !advNodeWritesPending() &&
           !sdWriteBusy && !uploadRequested && !uploadRunning && !uploadMode &&
           !confirmNodeUpdate && !advNodesUpdateStatus().active;
}

String readSdTextFile(const char *path) {
    if (!sdReady || !settingReady(path) || !SD.exists(path)) return "";
    File file = SD.open(path, FILE_READ);
    if (!file) {
        return "";
    }

    if (file.isDirectory() || file.size() > 1024) {
        file.close();
        return "";
    }
    String value = file.readStringUntil('\n');
    file.close();
    return trimFileText(value);
}

const char *themeName() {
    static const char *names[] = {"NEON", "AMBER", "MATRIX", "OCEAN", "SUNSET"};
    return names[uiTheme % UI_THEME_COUNT];
}

const char *ledModeName() {
    static const char *names[] = {"STATUS", "OFF", "RAINBOW"};
    return names[static_cast<uint8_t>(ledMode) % LED_MODE_COUNT];
}

const char *screenSaverName() {
    static const char *names[] = {"OFF", "30 SEC", "1 MIN", "5 MIN"};
    return names[screenSaverOption % 4];
}

void loadUiSettings() {
    if (!sdReady)
        return;
    String value = readSdTextFile(WIFI_SSID_PATH);
    settingsSsid = value.length() ? value : WIFI_SSID_FALLBACK;
    value = readSdTextFile(WIFI_PASSWORD_PATH);
    settingsPassword = value.length() ? value : WIFI_PASSWORD_FALLBACK;
    if (settingsSsid == WIFI_SSID_FALLBACK && settingsPassword != WIFI_PASSWORD_FALLBACK &&
        settingsPassword.equalsIgnoreCase(WIFI_PASSWORD_FALLBACK)) {
        settingsPassword = WIFI_PASSWORD_FALLBACK;
        provisionSdCredential("password", WIFI_PASSWORD_PATH, settingsPassword, 64);
    }

    auto setting = [](const char *path, uint8_t count, uint8_t fallback) {
        return deviceSettings::digit(readSdTextFile(path).c_str(), count, fallback);
    };
    uiTheme = setting(UI_THEME_PATH, UI_THEME_COUNT, 0);
    ledMode = static_cast<LedMode>(setting(LED_MODE_PATH, LED_MODE_COUNT, LED_RAINBOW));
    screenSaverOption = setting(SCREEN_SAVER_PATH, 4, 0);
    pickupWakeEnabled = setting(PICKUP_WAKE_PATH, 2, 1);
    meshMessageBeeps = setting(MESH_BEEP_PATH, 2, 1);
    tripBeeps = setting(TRIP_BEEP_PATH, 2, 0);
    axonDetectionEnabled = setting(AXON_DETECT_PATH, 2, 1);
    displayMode = setting(DISPLAY_MODE_PATH, deviceSettings::displayCount, 0);
    if (!displaySleeping) writeBacklight(controls::brightness(displayMode));
    applyTheme();
    lastDiscoLedMs = 0;
    updateDiscoLed();
}

bool provisionSdCredential(const char *name, const char *path, const String &value,
                           size_t maxLength, bool allowEmpty) {
    if (!sdReady || (!allowEmpty && !value.length()) || value.length() > maxLength ||
        value.indexOf('\r') >= 0 || value.indexOf('\n') >= 0) {
        Serial.printf("CREDENTIAL %s rejected sd=%u\n", name, sdReady);
        return false;
    }

    bool saved = settingsStore::replace(SD, path, value.c_str(), value.length());
    if (!saved || !settingReady(path)) recoverSettings();
    Serial.printf("CREDENTIAL %s saved=%u\n", name, saved);
    return saved;
}

deviceSettings::Preferences currentPreferences() {
    deviceSettings::Preferences p;
    settingsSsid.toCharArray(p.ssid, sizeof(p.ssid));
    p.theme = uiTheme;
    p.led = static_cast<uint8_t>(ledMode);
    p.saver = screenSaverOption;
    p.pickup = pickupWakeEnabled;
    p.mesh = meshMessageBeeps;
    p.trip = tripBeeps;
    p.axon = axonDetectionEnabled;
    p.display = displayMode;
    return p;
}

bool saveConfigBackup() {
    if (!maintenanceReady() || settingsSsid.length() > 32) return false;
    char bytes[deviceSettings::backupCapacity];
    size_t n = deviceSettings::encode(bytes, currentPreferences());
    bool ok = n && settingsStore::replace(SD, CONFIG_BACKUP_PATH, bytes, n);
    if (!ok || !settingReady(CONFIG_BACKUP_PATH)) recoverSettings();
    Serial.printf("CONFIG backup=%u path=%s secrets=excluded\n", ok, CONFIG_BACKUP_PATH);
    return ok;
}

bool restoreConfigBackup() {
    if (!maintenanceReady() || !settingReady(CONFIG_BACKUP_PATH) ||
        !SD.exists(CONFIG_BACKUP_PATH)) return false;
    File file = SD.open(CONFIG_BACKUP_PATH, FILE_READ);
    if (!file || file.isDirectory()) return false;
    char bytes[deviceSettings::backupCapacity];
    size_t n = file.size();
    bool valid = n && n < sizeof(bytes) && file.read(reinterpret_cast<uint8_t *>(bytes), n) == n;
    file.close();
    auto p = currentPreferences();
    if (!valid || !deviceSettings::decode(bytes, n, p)) return false;
    // Each setting is independently recoverable. Keep the verified backup
    // intact for a retry and reload the actual state even after a partial restore.
    bool ok = provisionSdCredential("ssid", WIFI_SSID_PATH, p.ssid, 32, true) &&
              provisionSdCredential("theme", UI_THEME_PATH, String(p.theme), 1) &&
              provisionSdCredential("led", LED_MODE_PATH, String(p.led), 1) &&
              provisionSdCredential("saver", SCREEN_SAVER_PATH, String(p.saver), 1) &&
              provisionSdCredential("pickup_wake", PICKUP_WAKE_PATH, String(p.pickup), 1) &&
              provisionSdCredential("mesh_beep", MESH_BEEP_PATH, String(p.mesh), 1) &&
              provisionSdCredential("trip_beep", TRIP_BEEP_PATH, String(p.trip), 1) &&
              provisionSdCredential("axon_detect", AXON_DETECT_PATH, String(p.axon), 1) &&
              provisionSdCredential("display", DISPLAY_MODE_PATH, String(p.display), 1);
    loadUiSettings();
    Serial.printf("CONFIG restore=%u path=%s secrets=unchanged\n", ok, CONFIG_BACKUP_PATH);
    return ok;
}

void handleForget(char key) {
    auto decision = forgetPrompt.input(millis(), key, keyboardShiftPressed, true);
    if (decision == controls::Choice::Wait) return;
    if (decision != controls::Choice::Accept || !maintenanceReady()) {
        settingsNotice = decision == controls::Choice::Expired ? "TIMED OUT / NO CHANGE" :
                                                                "CANCELLED / NO CHANGE";
        return;
    }
    // Forget the backup too: even though it has no password or API key,
    // it can restore the SSID. Always attempt all paths on partial failure.
    bool ok = true;
    for (const char *path : {CONFIG_BACKUP_PATH, WDG_API_KEY_PATH, WIFI_PASSWORD_PATH, WIFI_SSID_PATH})
        if (!settingsStore::forget(SD, path)) ok = false;
    clearSettingsCache();
    recoverSettings();
    loadUiSettings();
    settingsNotice = ok ? "SD CREDENTIALS + BACKUP REMOVED" : "INCOMPLETE / CHECK SD AND RETRY";
}

bool handleSettingsKey(char key) {
    if (settingsEditing) {
        if (key == '`') {
            settingsEditing = false;
            settingsEditValue = "";
            settingsNotice = "EDIT CANCELED";
            return true;
        }
        if (key == '\b') {
            if (settingsEditValue.length())
                settingsEditValue.remove(settingsEditValue.length() - 1);
            return true;
        }
        if (key == '\r') {
            bool password = settingsSelection == SETTINGS_PASSWORD;
            bool saved = provisionSdCredential(password ? "password" : "ssid",
                                               password ? WIFI_PASSWORD_PATH : WIFI_SSID_PATH,
                                               settingsEditValue, password ? 64 : 32, password);
            if (saved) {
                if (password)
                    settingsPassword = settingsEditValue;
                else
                    settingsSsid = settingsEditValue;
            }
            settingsEditing = false;
            settingsEditValue = "";
            settingsNotice = saved ? "SAVED" : "SAVE FAILED / CHECK SD";
            return true;
        }
        size_t limit = settingsSelection == SETTINGS_PASSWORD ? 64 : 32;
        if (key >= 0x20 && key <= 0x7e && settingsEditValue.length() < limit) {
            settingsEditValue += key;
        }
        return true;
    }

    if (key == ',' || key == ';') {
        settingsNotice = "";
        settingsSelection = (settingsSelection + SETTINGS_ROW_COUNT - 1) % SETTINGS_ROW_COUNT;
        return true;
    }
    if (key == '.' || key == '/') {
        settingsNotice = "";
        settingsSelection = (settingsSelection + 1) % SETTINGS_ROW_COUNT;
        return true;
    }
    if (key != '\r')
        return false;
    if (settingsSelection == SETTINGS_WIFI || settingsSelection == SETTINGS_PASSWORD) {
        settingsEditing = true;
        settingsEditValue = settingsSelection == SETTINGS_WIFI ? settingsSsid : "";
        settingsNotice =
            settingsSelection == SETTINGS_PASSWORD ? "TYPE NEW PASSWORD" : "EDIT WIFI NAME";
        return true;
    }
    if (settingsSelection == SETTINGS_FORGET || settingsSelection == SETTINGS_CONFIG) {
        if (!maintenanceReady()) {
            settingsNotice = !sdReady ? "INSERT SD AND RESTART" : "STOP AND FINISH WRITES FIRST";
            return true;
        }
        if (settingsSelection == SETTINGS_FORGET) {
            forgetPrompt.arm(millis());
            return true;
        }
        bool restored = keyboardShiftPressed;
        bool ok = restored ? restoreConfigBackup() : saveConfigBackup();
        settingsNotice =
            ok ? (restored ? "CONFIG RESTORED" : "CONFIG BACKED UP")
               : (restored ? "RESTORE FAILED / CHECK AND RETRY" : "BACKUP FAILED / CHECK SD");
        return true;
    }

    const char *path;
    const char *field;
    uint8_t value;
    if (settingsSelection == SETTINGS_DISPLAY) {
        displayMode = (displayMode + 1) % deviceSettings::displayCount;
        writeBacklight(controls::brightness(displayMode));
        lastDiscoLedMs = 0;
        updateDiscoLed();
        invalidateUi();
        path = DISPLAY_MODE_PATH;
        field = "display";
        value = displayMode;
    } else if (settingsSelection == SETTINGS_THEME) {
        uiTheme = (uiTheme + 1) % UI_THEME_COUNT;
        applyTheme();
        path = UI_THEME_PATH;
        field = "theme";
        value = uiTheme;
    } else if (settingsSelection == SETTINGS_LED) {
        ledMode = static_cast<LedMode>((static_cast<uint8_t>(ledMode) + 1) % LED_MODE_COUNT);
        lastDiscoLedMs = 0;
        updateDiscoLed();
        path = LED_MODE_PATH;
        field = "led";
        value = static_cast<uint8_t>(ledMode);
    } else if (settingsSelection == SETTINGS_SAVER) {
        screenSaverOption = (screenSaverOption + 1) % 4;
        lastUserInputMs = millis();
        path = SCREEN_SAVER_PATH;
        field = "saver";
        value = screenSaverOption;
    } else if (settingsSelection == SETTINGS_PICKUP_WAKE) {
        pickupWakeEnabled = !pickupWakeEnabled;
        path = PICKUP_WAKE_PATH;
        field = "pickup_wake";
        value = pickupWakeEnabled;
    } else if (settingsSelection == SETTINGS_MESH_BEEP) {
        meshMessageBeeps = !meshMessageBeeps;
        path = MESH_BEEP_PATH;
        field = "mesh_beep";
        value = meshMessageBeeps;
    } else if (settingsSelection == SETTINGS_TRIP_BEEP) {
        tripBeeps = !tripBeeps;
        path = TRIP_BEEP_PATH;
        field = "trip_beep";
        value = tripBeeps;
    } else {
        axonDetectionEnabled = !axonDetectionEnabled;
        path = AXON_DETECT_PATH;
        field = "axon_detect";
        value = axonDetectionEnabled;
    }
    bool saved = provisionSdCredential(field, path, String(value), 1);
    settingsNotice = saved ? "SAVED" : "ACTIVE / NOT SAVED";
    if (settingsSelection == SETTINGS_DISPLAY && backlightFallback)
        settingsNotice = "DIM UNAVAILABLE / FULL BRIGHTNESS";
    return true;
}

bool serviceReceiptRead() {
    serviceBusyWork(uploadRunning);
    return !uploadRunning || !uploadCancelRequested;
}

WdgResult fileReceipt(const String &path, bool verify = true) {
    return wdg::readReceipt(SD, path.c_str(), serviceReceiptRead, verify);
}

// Recheck after finalizing an active file, which can also change its name.
WdgResult beginWdgFile(const String &path, wdg::FileId &before) {
    auto state = fileReceipt(path);
    if (state != WdgResult::Pending) return state;
    return wdg::identify(SD, path.c_str(), before, serviceReceiptRead)
               ? WdgResult::Pending : WdgResult::CheckSD;
}

// Preparing an upload never removes logs or receipts. Cleanup is a separate
// stopped-device action with an operator-reviewed, verified file list.
size_t collectPendingWdgFiles(UploadQueueStats &stats) {
    stats = {};
    uint32_t scanned = 0;
    if (!sdReady) {
        ++stats.check;
        return 0;
    }
    File dir = SD.open("/wardrive");
    if (!dir || !dir.isDirectory()) {
        if (dir)
            dir.close();
        ++stats.check;
        return 0;
    }

    while (!uploadCancelRequested) {
        File entry = dir.openNextFile();
        if (!entry)
            break;
        bool regular = !entry.isDirectory();
        String path = regular ? entryPath("/wardrive", entry.name()) : String();
        uint32_t bytes = regular ? entry.size() : 0;
        entry.close();
        if (regular && storageLogPath(path)) {
            bool csv = csvLogPath(path);
            if (csv)
                ++stats.csvFiles;
            else
                ++stats.meshFiles;
            bool empty = csv && bytes <= WIGLE_HEADER_ONLY_BYTES;
            auto receipt = fileReceipt(path, !wardriveStarted);
            if (empty) ++stats.headerOnly;
            // Even a truncated header-only file can have an older receipt.
            if (!empty || receipt != WdgResult::Pending)
                stats.consider(uploadCandidates, path.c_str(), bytes, receipt);
        }
        ++scanned;
        serviceBusyWork(uploadRunning && (scanned & 7) == 0);
    }
    dir.close();

    return stats.pending;
}

void printUploadQueueSummary() {
    UploadQueueStats stats;
    size_t pendingCount = collectPendingWdgFiles(stats);
    Serial.printf(
        "WDG queue csv=%lu mesh=%lu pending=%lu uploaded=%lu header_only=%lu overflow=%lu "
        "check=%lu skipped=%lu review=%lu\n",
        static_cast<unsigned long>(stats.csvFiles), static_cast<unsigned long>(stats.meshFiles),
        static_cast<unsigned long>(stats.pending), static_cast<unsigned long>(stats.uploaded),
        static_cast<unsigned long>(stats.headerOnly), static_cast<unsigned long>(stats.overflow),
        static_cast<unsigned long>(stats.check),
        static_cast<unsigned long>(stats.skipped), static_cast<unsigned long>(stats.review));
    for (size_t i = 0; i < pendingCount; ++i) {
        Serial.printf("WDG pending[%u] path=%s bytes=%lu\n", static_cast<unsigned>(i),
                      uploadCandidates[i].path,
                      static_cast<unsigned long>(uploadCandidates[i].bytes));
    }
}

void invalidateStorageList() {
    if (storageIndexRunning || storageIndexStartPending) {
        storageIndexDir.close();
        storageIndexRunning = false;
        storageIndexStartPending = false;
    }
    storageListDirty = true;
}

void setStorageNotice(const String &notice) {
    storageNotice = notice;
    storageNoticeMs = millis();
}

// Before the first byte of a POST, persist and reread the hold. A failed
// handshake is retryable. A failed send may already have reached the server.
WdgResult startWdgPost(const String &path, wdg::UploadRecord &record) {
    if (uploadCancelRequested) return WdgResult::Failed;
    if (!record.posts) {
        record.phase = 'I';
        auto state = wdg::appendRecord(SD, path.c_str(), record, serviceReceiptRead);
        invalidateStorageList();
        if (state != WdgResult::Uncertain) return state;
    }
    if (uploadCancelRequested) return WdgResult::Uncertain;
    ++record.posts;
    return WdgResult::Pending;
}

void captureWdgReply(wdg::UploadRecord &record, const wdg::Reply &reply) {
    record.reported.add(reply.reported);
    record.conflict |= reply.conflict;
    memcpy(record.job, reply.job, sizeof(record.job));
}

WdgResult finishWdgFile(const String &path, wdg::UploadRecord &record,
                        WdgResult result, int status) {
    if (uploadCancelRequested)
        return record.phase ? WdgResult::Uncertain : WdgResult::Failed;
    if (record.posts) {
        record.phase = 'O';
        record.status = status >= 100 && status <= 599 ? status : 0;
        bool resolved = wdg::delivered(result) || result == WdgResult::Queued;
        record.result = resolved && !record.conflict ? result : WdgResult::Uncertain;
        auto saved = wdg::appendRecord(SD, path.c_str(), record, serviceReceiptRead);
        if (saved != WdgResult::Uncertain || result != WdgResult::Throttled)
            result = saved;
    } else if (result == WdgResult::Skipped) {
        result = wdg::saveReceipt(SD, path.c_str(), record.file, result, status, serviceReceiptRead);
    }
    invalidateStorageList();
    if (result == WdgResult::CheckSD)
        Serial.println("WDG receipt write or verification failed");
    return result;
}

String captureCountLogPath(CaptureMode mode, uint32_t rowCount, uint8_t suffix) {
    char path[36];
    const char *prefix = captureModeName(mode);
    if (suffix == 0) {
        snprintf(path, sizeof(path), "/wardrive/%s%06lu.CSV", prefix,
                 static_cast<unsigned long>(rowCount));
    } else {
        snprintf(path, sizeof(path), "/wardrive/%s%04lu%02u.CSV", prefix,
                 static_cast<unsigned long>(rowCount), suffix);
    }
    return String(path);
}

String uniqueCaptureCountLogPath(CaptureMode mode, uint32_t rowCount, const String &currentPath) {
    for (uint8_t suffix = 0; suffix < 100; ++suffix) {
        String candidate = captureCountLogPath(mode, rowCount, suffix);
        if (candidate == currentPath || !SD.exists(candidate)) {
            return candidate;
        }
    }
    return currentPath; // All names occupied: retain the original, never replace another log.
}

void finalizeActiveLogFile() {
    if (!localLogActive || localWritesPending()) {
        return;
    }

    String previousPath = logPath;
    uint32_t rowCount = currentLogObservationCount;
    CaptureMode logMode = activeLogCaptureMode;
    localLogActive = false;
    currentLogObservationCount = 0;
    resetCaptureDedupe();

    // Verify the final total independently of the block readbacks.
    if (localLogError != verifiedCsv::Error::None || !sdReady ||
        !triplog::closedLogMatches(SD, previousPath.c_str(), expectedLogBytes)) {
        if (localLogError == verifiedCsv::Error::None) localFailure(verifiedCsv::Error::Size);
        return;
    }

    String finalPath = uniqueCaptureCountLogPath(logMode, rowCount, previousPath);
    if (finalPath != previousPath) {
        bool renamed = SD.rename(previousPath, finalPath);
        Serial.printf("Log finalized from=%s to=%s mode=%s rows=%lu renamed=%s\n",
                      previousPath.c_str(), finalPath.c_str(), captureModeName(logMode),
                      static_cast<unsigned long>(rowCount), renamed ? "yes" : "no");
        if (renamed) {
            logPath = finalPath;
        }
    }
    cachedLogStatsValid = false;
    invalidateStorageList();
}

void addStorageFileItem(const StorageFileItem &item) {
    if (storageFileCount >= MAX_STORAGE_FILE_ITEMS) {
        return;
    }

    size_t insertAt = storageFileCount;
    while (insertAt > 0 && strcmp(storageFiles[insertAt - 1].name.c_str(), item.name.c_str()) > 0) {
        storageFiles[insertAt] = storageFiles[insertAt - 1];
        --insertAt;
    }
    storageFiles[insertAt] = item;
    ++storageFileCount;
}

void finishStorageFileIndex() {
    storageIndexDir.close();
    if (storageFileCount == 0) {
        storageSelectedIndex = 0;
        storageTopIndex = 0;
    } else if (storageSelectedIndex >= storageFileCount) {
        storageSelectedIndex = storageFileCount - 1;
    }
    if (storageTopIndex > storageSelectedIndex) {
        storageTopIndex = storageSelectedIndex;
    }
    while (storageSelectedIndex >= storageTopIndex + STORAGE_VISIBLE_ROWS) {
        ++storageTopIndex;
    }

    storageIndexRunning = false;
    storageIndexStartPending = false;
    storageListDirty = false;
    Serial.printf(
        "Storage index files=%u markers=%u entries=%lu header_only_hidden=%lu elapsed_ms=%lu\n",
        static_cast<unsigned>(storageFileCount), static_cast<unsigned>(storageUploadedMarkerCount),
        static_cast<unsigned long>(storageIndexEntries),
        static_cast<unsigned long>(storageIndexHeaderOnly),
        static_cast<unsigned long>(millis() - storageIndexStartedMs));
}

void loadStorageFileList(bool force) {
    if (force) {
        invalidateStorageList();
    }
    if (!storageListDirty || storageIndexRunning || storageIndexStartPending) {
        return;
    }

    storageFileCount = 0;
    storageUploadedMarkerCount = 0;
    storageIndexEntries = 0;
    storageIndexHeaderOnly = 0;
    if (!sdReady) {
        storageSelectedIndex = 0;
        storageTopIndex = 0;
        storageListDirty = false;
        return;
    }

    storageIndexStartedMs = millis();
    storageIndexStartPending = true;
    Serial.println("Storage index queued");
}

void serviceStorageFileIndex() {
    if (storageIndexStartPending) {
        storageIndexStartPending = false;
        storageIndexDir = SD.open("/wardrive");
        if (!storageIndexDir || !storageIndexDir.isDirectory()) {
            storageIndexDir.close();
            storageSelectedIndex = 0;
            storageTopIndex = 0;
            storageListDirty = false;
            Serial.println("Storage index open failed");
            refreshUi(true);
            return;
        }
        storageIndexDir.rewindDirectory();
        storageIndexRunning = true;
        Serial.println("Storage index started");
    }

    if (!storageIndexRunning) {
        return;
    }

    uint32_t sliceStartedUs = micros();
    uint8_t processedThisLoop = 0;
    while (storageIndexRunning) {
        File entry = storageIndexDir.openNextFile();
        if (!entry) {
            finishStorageFileIndex();
            refreshUi(true);
            return;
        }

        if (!entry.isDirectory()) {
            String path = entryPath("/wardrive", entry.name());
            if (storageLogPath(path)) {
                uint32_t bytes = entry.size();
                entry.close(); // Leave a handle free for the receipt and source.
                auto receipt = fileReceipt(path, !wardriveStarted);
                if (csvLogPath(path) && bytes <= WIGLE_HEADER_ONLY_BYTES &&
                    receipt == WdgResult::Pending) {
                    ++storageIndexHeaderOnly;
                } else {
                    StorageFileItem item;
                    item.path = path;
                    item.name = fileNameFromPath(path);
                    item.bytes = bytes;
                    item.receipt = receipt;
                    addStorageFileItem(item);
                }
            } else if (path.endsWith(".WDG")) {
                ++storageUploadedMarkerCount;
            }
        }
        entry.close();
        ++storageIndexEntries;
        ++processedThisLoop;
        feedGps();
        updateDiscoLed();

        if (processedThisLoop >= STORAGE_INDEX_ENTRIES_PER_LOOP ||
            micros() - sliceStartedUs >= STORAGE_INDEX_SLICE_BUDGET_US) {
            return;
        }
    }
}

void moveStorageSelection(int delta) {
    loadStorageFileList();
    if (storageIndexRunning || storageIndexStartPending || storageListDirty) {
        setStorageNotice("INDEXING");
        return;
    }
    if (storageFileCount == 0) {
        return;
    }

    int next = static_cast<int>(storageSelectedIndex) + delta;
    if (next < 0) {
        next = static_cast<int>(storageFileCount) - 1;
    } else if (next >= static_cast<int>(storageFileCount)) {
        next = 0;
    }
    storageSelectedIndex = static_cast<size_t>(next);
    if (storageSelectedIndex < storageTopIndex) {
        storageTopIndex = storageSelectedIndex;
    }
    while (storageSelectedIndex >= storageTopIndex + STORAGE_VISIBLE_ROWS) {
        ++storageTopIndex;
    }
    Serial.printf("Storage selection index=%u file=%s\n",
                  static_cast<unsigned>(storageSelectedIndex),
                  storageFiles[storageSelectedIndex].name.c_str());
}

bool stableList() {
    return maintenanceReady() && !storageIndexRunning && !storageIndexStartPending &&
           !storageListDirty && !localLogActive && !meshRadioStatus().logOpen;
}

void askFileAction(StorageAction action) {
    filePrompt.cancel();
    if (!stableList() || storageSelectedIndex >= storageFileCount) {
        setStorageNotice(!sdReady ? "NO SD" : !maintenanceReady() ? "STOP AND FINISH WRITES FIRST" :
                         !stableList() ? "WAIT FOR FILE LIST" : "NO FILE");
        return;
    }
    const auto &item = storageFiles[storageSelectedIndex];
    if (!storageLogPath(item.path) ||
        (action == STORAGE_ACTION_DELETE &&
         (!safeCleanup::logPath(item.path.c_str()) ||
          !wdg::identify(SD, item.path.c_str(), filePromptId, serviceReceiptRead) ||
          filePromptId.size != item.bytes))) {
        setStorageNotice("CHECK FILE / RETRY");
        return;
    }
    filePromptPath = item.path;
    if (!filePromptPath.length() || filePromptPath != item.path) {
        setStorageNotice("LOW MEMORY / RETRY");
        return;
    }
    storageAction = action;
    filePromptBytes = item.bytes;
    filePrompt.arm(millis());
}

void handleFilePrompt(char key) {
    auto choice = filePrompt.input(millis(), key, keyboardShiftPressed, storageAction == STORAGE_ACTION_DELETE);
    if (choice == controls::Choice::Wait) return;
    if (choice != controls::Choice::Accept) {
        setStorageNotice(choice == controls::Choice::Expired ? "TIMED OUT / NO CHANGE" : "CANCELLED");
        return;
    }
    if (!stableList() || storageSelectedIndex >= storageFileCount ||
        storageFiles[storageSelectedIndex].path != filePromptPath ||
        storageFiles[storageSelectedIndex].bytes != filePromptBytes) {
        setStorageNotice("LIST CHANGED / REVIEW AGAIN");
        return;
    }
    if (storageAction == STORAGE_ACTION_UPLOAD) uploadSelectedStorageFile();
    else if (storageAction == STORAGE_ACTION_DELETE) deleteSelectedStorageFile();
}

void openUploadHistory() {
    if (wardriveStarted || advNodeWritesPending() || uploadRequested) {
        setStorageNotice("STOP AND FINISH WRITES FIRST");
        return;
    }
    if (!sdReady || storageListDirty || storageIndexRunning || storageIndexStartPending ||
        storageSelectedIndex >= storageFileCount) {
        setStorageNotice(storageIndexRunning || storageIndexStartPending ? "INDEXING" : "NO FILE");
        return;
    }
    historyPanel.path = storageFiles[storageSelectedIndex].path;
    historyPanel.message = nullptr;
    historyPanel.state = wdg::readReceipt(SD, historyPanel.path.c_str(), serviceReceiptRead,
                                          true, &historyPanel.record);
    historyPanel.open = true;
}

void uploadSelectedStorageFile() {
    if (advNodeWritesPending() || (!wardriveStarted && sdReady && !recoverNodeWrites("/sd/wardrive"))) {
        setStorageNotice("CHECK WRITES / RETRY");
        return;
    }
    loadStorageFileList();
    if (storageIndexRunning || storageIndexStartPending || storageListDirty) {
        setStorageNotice("INDEXING");
        refreshUi(true);
        return;
    }
    if (!sdReady || storageFileCount == 0 || storageSelectedIndex >= storageFileCount) {
        setStorageNotice("NO FILE");
        return;
    }

    StorageFileItem item = storageFiles[storageSelectedIndex];
    if (item.bytes == 0) {
        uploadState = UPLOAD_ERROR;
        uploadStatusText = "EMPTY";
        setStorageNotice("EMPTY FILE");
        refreshUi(true);
        Serial.printf("WDG selected upload skipped empty path=%s\n", item.path.c_str());
        return;
    }
    item.receipt = fileReceipt(item.path);
    if (item.receipt != WdgResult::Pending) {
        setStorageNotice(String(wdg::label(item.receipt)) + " / KEPT");
        filePrompt.cancel();
        return;
    }

    LinkConfig config = loadLinkConfig();
    if (const char *missing =
            ui_missing_upload_config(config.ssid.length(), config.apiKey.length())) {
        uploadState = UPLOAD_ERROR;
        uploadStatusText = missing;
        setStorageNotice(missing);
        refreshUi(true);
        return;
    }

    uploadRunning = true;
    uploadMode = true;
    uploadCancelRequested = false;
    uploadTotals = {};
    uploadLastHttpStatus = 0;
    uploadState = UPLOAD_CONNECTING;
    uploadStatusText = "CONNECT";
    setStorageNotice(item.name);
    refreshUi(true);

    MeshRadioStatus mesh = meshRadioStatus();
    bool selectedActiveLog = localLogActive && item.path == logPath;
    bool selectedActiveMesh = mesh.logOpen && item.path == meshRadioLogPath();
    prepareForUpload();
    if (selectedActiveLog || selectedActiveMesh) {
        item.path = selectedActiveMesh ? meshRadioLogPath() : logPath;
        item.name = fileNameFromPath(item.path);
        File refreshed = SD.open(item.path, FILE_READ);
        if (refreshed) {
            item.bytes = refreshed.size();
            refreshed.close();
        }
    }
    WdgResult result = WdgResult::Failed;
    if (connectUploadWifi(config.ssid, config.password) && !uploadCancelRequested) {
        result = item.path.endsWith(".MCL") ? uploadMeshToWdg(item.path, config.apiKey)
                                           : uploadCsvToWdg(item.path, config.apiKey);
    }
    bool cancelled = uploadCancelRequested;
    if (!cancelled)
        uploadTotals.record(result);
    uploadState = uploadTotals.failed ? UPLOAD_ERROR : UPLOAD_DONE;
    uploadStatusText = cancelled ? "CANCEL" : wdg::label(result);
    setStorageNotice(uploadStatusText);

    uploadRunning = false;
    uploadMode = false;
    filePrompt.cancel();
    WiFi.disconnect(false, true);
    restoreCaptureRadio();
    invalidateStorageList();
    loadStorageFileList(true);
    refreshUi(true);
    Serial.printf("WDG selected result=%s\n", uploadStatusText.c_str());
    uploadCancelRequested = false;
}

void deleteSelectedStorageFile() {
    if (advNodeWritesPending() || !recoverNodeWrites("/sd/wardrive")) {
        setStorageNotice("WRITER BUSY");
        return;
    }
    if (advNodeWritesPending() || wardriveStarted) {
        setStorageNotice("STOP WD FIRST");
        return;
    }
    loadStorageFileList();
    if (storageIndexRunning || storageIndexStartPending || storageListDirty) {
        setStorageNotice("INDEXING");
        refreshUi(true);
        return;
    }
    if (!sdReady || storageFileCount == 0 || storageSelectedIndex >= storageFileCount) {
        setStorageNotice("NO FILE");
        return;
    }

    StorageFileItem item = storageFiles[storageSelectedIndex];
    MeshRadioStatus mesh = meshRadioStatus();
    if ((localLogActive && item.path == logPath) || (mesh.logOpen && item.path == meshRadioLogPath())) {
        uploadState = UPLOAD_ERROR;
        uploadStatusText = "ACTIVE";
        setStorageNotice("ACTIVE LOG");
        refreshUi(true);
        Serial.printf("Storage delete blocked active path=%s\n", item.path.c_str());
        return;
    }

    wdg::FileId current;
    if (!stableList() || item.path != filePromptPath ||
        !wdg::identify(SD, item.path.c_str(), current, serviceReceiptRead) ||
        !wdg::sameFile(current, filePromptId)) {
        setStorageNotice("FILE CHANGED / KEPT");
        invalidateStorageList();
        return;
    }
    bool ok = SD.remove(item.path) && !SD.exists(item.path);
    if (ok) {
        wdg::ReceiptPaths markers(item.path.c_str());
        if (markers.kind && SD.exists(markers.current)) SD.remove(markers.current);
        // A pre-0.49 marker may also belong to a same-stem sibling.
    }
    cachedLogStatsValid = false;
    filePrompt.cancel();
    uploadState = ok ? UPLOAD_DONE : UPLOAD_ERROR;
    uploadStatusText = ok ? "DELETED" : "ERROR";
    setStorageNotice(ok ? "DELETED" : "DEL FAIL");
    invalidateStorageList();
    loadStorageFileList(true);
    refreshUi(true);
    Serial.printf("Storage delete path=%s ok=%s\n", item.path.c_str(), ok ? "yes" : "no");
}

// One file at a time. During long reads the digest helper services the
// keyboard every 8 KiB. Cancellation only releases the snapshot after the
// current helper has returned, never while it owns a reference to a file.
void closeCleanup(const char *notice) {
    cleanup.dir.close();
    cleanup = Cleanup{};
    if (notice) setStorageNotice(notice);
    invalidateUi();
}

void finishCleanup() {
    cleanup.dir.close();
    cleanup.items.reset();
    cleanup.step = Cleanup::Done;
    cachedLogStatsValid = false;
    invalidateStorageList();
    invalidateUi();
}

void beginCleanup() {
    if (!stableList()) {
        setStorageNotice(!maintenanceReady() ? "STOP AND FINISH WRITES FIRST" : "WAIT FOR FILE LIST");
        return;
    }
    if (!recoverNodeWrites("/sd/wardrive") || !stableList()) {
        setStorageNotice("CHECK SD / FINISH WRITES FIRST");
        return;
    }
    // Leave space for the open directory, digest calculation and screen.
    // Retry with a smaller batch if the heap is fragmented.
    size_t free = heap_caps_get_free_size(MALLOC_CAP_8BIT);
    size_t available = free > 16384 ? (free - 16384) / sizeof(safeCleanup::Candidate) : 0;
    cleanup.capacity = min<size_t>(MAX_PENDING_UPLOAD_FILES, available);
    while (cleanup.capacity) {
        cleanup.items.reset(new (std::nothrow) safeCleanup::Candidate[cleanup.capacity]);
        if (cleanup.items) break;
        cleanup.capacity /= 2;
    }
    if (!cleanup.items) {
        closeCleanup("LOW MEMORY / NO FILES REMOVED");
        return;
    }
    cleanup.dir = SD.open("/wardrive");
    if (!cleanup.dir || !cleanup.dir.isDirectory()) {
        closeCleanup("CHECK SD / NO FILES REMOVED");
        return;
    }
    cleanup.step = Cleanup::Scanning;
}

void handleCleanupKey(char key) {
    if (cleanup.working()) {
        if (key == '\b' || key == 96 || key == '\t' || key == 's') cleanup.cancel = true;
        return;
    }
    if (cleanup.step == Cleanup::Done) {
        if (key) closeCleanup("CLEANUP FINISHED");
        return;
    }
    if (cleanup.step != Cleanup::Preview) return;
    if (key == ';' || key == ',' || key == '.' || key == '/') {
        if (cleanup.prompt.input(millis(), 0, false, false) == controls::Choice::Wait) {
            cleanup.processed = ui_menu_move(cleanup.processed, key == ';' || key == ',' ? -1 : 1,
                                            cleanup.count);
            cleanup.prompt.arm(millis());
            return;
        }
        closeCleanup("TIMED OUT / NO FILES REMOVED");
        return;
    }
    auto choice = cleanup.prompt.input(millis(), key, keyboardShiftPressed, false);
    if (choice == controls::Choice::Wait) return;
    if (choice != controls::Choice::Accept || !stableList() || !cleanup.count) {
        closeCleanup(choice == controls::Choice::Expired ? "TIMED OUT / NO FILES REMOVED" :
                                                         "CANCELLED / NO FILES REMOVED");
        return;
    }
    cleanup.processed = 0;
    cleanup.step = Cleanup::Removing;
}

bool yieldCleanup() {
    serviceBusyWork(false);
    serviceButtons();
    return !cleanup.cancel && maintenanceReady();
}

void serviceCleanup() {
    if (cleanup.step == Cleanup::Preview) {
        handleCleanupKey(0);
        return;
    }
    if (!cleanup.working()) return;
    lastUserInputMs = millis();
    if (!stableList()) cleanup.cancel = true;
    if (cleanup.step == Cleanup::Scanning) {
        if (cleanup.cancel) {
            closeCleanup("CANCELLED / NO FILES REMOVED");
            return;
        }
        File entry;
        if (cleanup.count < cleanup.capacity) entry = cleanup.dir.openNextFile();
        if (!entry) {
            cleanup.dir.close();
            if (!cleanup.count) {
                closeCleanup("NO VERIFIED FILES / ALL KEPT");
                return;
            }
            cleanup.step = Cleanup::Preview;
            cleanup.prompt.arm(millis());
            invalidateUi();
            refreshUi(true);
            return;
        }
        const String path = entry.isDirectory() ? String() : entryPath("/wardrive", entry.name());
        entry.close();
        if (!storageLogPath(path)) return;
        ++cleanup.checked;
        auto &item = cleanup.items[cleanup.count];
        if (safeCleanup::inspect(SD, path.c_str(), item, yieldCleanup, WDG_MESH_BATCH_RECORDS)) {
            cleanup.bytes += item.file.size;
            ++cleanup.count;
        }
        return;
    }
    if (cleanup.cancel || cleanup.processed == cleanup.count) {
        finishCleanup();
        return;
    }
    const auto result = safeCleanup::removeVerified(SD, cleanup.items[cleanup.processed],
                                                    yieldCleanup, WDG_MESH_BATCH_RECORDS);
    ++cleanup.processed;
    if (result == safeCleanup::Removal::Removed || result == safeCleanup::Removal::ReceiptLeft)
        ++cleanup.removed;
    if (result == safeCleanup::Removal::ReceiptLeft) ++cleanup.receiptsLeft;
    if (result == safeCleanup::Removal::Failed) ++cleanup.failed;
    // Stop on an SD error. A changed candidate is simply left in place.
    if (cleanup.processed == cleanup.count || cleanup.cancel || cleanup.failed || cleanup.receiptsLeft)
        finishCleanup();
}

void drawCleanup() {
    if (cleanup.step == Cleanup::Preview) {
        advText(5, 22, "CLEAN SENT FILES?", COLOR_ORANGE, 2);
        advText(5, 44, String(cleanup.count) + " logs + receipts   " +
                static_cast<uint32_t>(cleanup.bytes / 1024) + " KiB", COLOR_WHITE);
        advText(5, 58, String("Review ") + (cleanup.processed + 1) + "/" + cleanup.count +
                "   Arrows browse", COLOR_CYAN);
        advText(5, 72, fileNameFromPath(cleanup.items[cleanup.processed].path), COLOR_WHITE);
        advText(5, 88, "Only verified sent or duplicate logs.", COLOR_TEXT_WARM);
        advText(5, 102, cleanup.count == cleanup.capacity ? "Batch full / repeat for more" :
                "Pending and uncertain files stay.", COLOR_TEXT_WARM);
        advText(5, 121, "ENTER remove batch   BACK cancel", COLOR_ORANGE);
    } else if (cleanup.step == Cleanup::Done) {
        bool problem = cleanup.failed || cleanup.receiptsLeft;
        advText(5, 23, problem ? "CHECK SD" : cleanup.cancel ? "STOPPED" : "CLEANUP DONE",
                problem ? COLOR_ORANGE : COLOR_CYAN, 2);
        advText(5, 50, String("Removed ") + cleanup.removed + " of " + cleanup.count, COLOR_WHITE);
        advText(5, 67, String("Kept or skipped ") + (cleanup.count - cleanup.removed - cleanup.failed),
                COLOR_WHITE);
        advText(5, 84, String("Errors ") + cleanup.failed + "   Receipts left " + cleanup.receiptsLeft,
                problem ? COLOR_ORANGE : COLOR_TEXT_WARM);
        advText(5, 102, "Files outside the batch stayed put.", COLOR_TEXT_WARM);
        advText(5, 121, "ENTER files", COLOR_CYAN);
    } else {
        const bool scan = cleanup.step == Cleanup::Scanning;
        advText(5, 24, scan ? "CHECKING RECEIPTS" : "CHECK AND REMOVE", COLOR_CYAN, 2);
        advText(5, 55, scan ? String("Logs checked ") + cleanup.checked :
                String("Checked ") + cleanup.processed + "/" + cleanup.count, COLOR_WHITE);
        advText(5, 73, scan ? String("Eligible ") + cleanup.count :
                String("Removed ") + cleanup.removed, COLOR_WHITE);
        advText(5, 97, scan ? "Review before removing anything." : "Keep SD inserted.", COLOR_TEXT_WARM);
        advText(5, 121, "BACK stop", COLOR_ORANGE);
    }
}

bool clientWriteAll(WiFiClientSecure &client, const uint8_t *data, size_t size) {
    size_t written = 0;
    uint32_t lastProgressMs = millis();
    while (written < size && !uploadCancelRequested) {
        size_t sent = client.write(data + written, size - written);
        if (sent > 0) {
            written += sent;
            lastProgressMs = millis();
            serviceBusyWork();
            continue;
        }
        if (!client.connected() || millis() - lastProgressMs > WDG_WRITE_STALL_TIMEOUT_MS) {
            return false;
        }
        serviceBusyWork();
    }
    return written == size && !uploadCancelRequested;
}

bool clientPrintAll(WiFiClientSecure &client, const String &text) {
    return clientWriteAll(client, reinterpret_cast<const uint8_t *>(text.c_str()), text.length());
}

bool waitForClientData(WiFiClientSecure &client, uint32_t timeoutMs) {
    uint32_t startedMs = millis();
    while (client.connected() && !client.available() && millis() - startedMs < timeoutMs &&
           !uploadCancelRequested) {
        serviceBusyWork();
        delay(9);
    }
    return client.available() > 0 && !uploadCancelRequested;
}

void tlsConnectTask(void *parameter) {
    TlsConnectJob *job = static_cast<TlsConnectJob *>(parameter);
    int result = job->client->connect(job->host, job->port, job->timeoutMs);
    UBaseType_t stackHighWater = uxTaskGetStackHighWaterMark(nullptr);
    job->result = result;
    job->stackHighWater = stackHighWater;
    job->done = true;
    vTaskDelete(nullptr);
}

bool connectTlsCooperatively(WiFiClientSecure &client, const char *host, uint16_t port,
                             uint32_t timeoutMs) {
    // Certificates require a sane UTC clock. Fail closed if NTP has not set it.
    configTime(0, 0, "pool.ntp.org");
    uint32_t clockStart = millis();
    while (time(nullptr) < 1767225600 && millis() - clockStart < 10000 && !uploadCancelRequested)
        serviceBusyWork();
    if (time(nullptr) < 1767225600 || uploadCancelRequested)
        return false;
    tlsConnectJob.client = &client;
    tlsConnectJob.host = host;
    tlsConnectJob.port = port;
    tlsConnectJob.timeoutMs = timeoutMs;
    tlsConnectJob.result = 0;
    tlsConnectJob.stackHighWater = 0;
    tlsConnectJob.done = false;

    uint32_t startedMs = millis();
    BaseType_t created = xTaskCreate(tlsConnectTask, "wdg_tls", WDG_TLS_TASK_STACK_BYTES,
                                     &tlsConnectJob, WDG_TLS_TASK_PRIORITY, nullptr);
    if (created != pdPASS) {
        Serial.printf("WDG TLS worker start failed free_heap=%lu\n",
                      static_cast<unsigned long>(ESP.getFreeHeap()));
        return false;
    }

    while (!tlsConnectJob.done) {
        serviceBusyWork();
        delay(9);
    }

    bool connected = tlsConnectJob.result > 0 && !uploadCancelRequested;
    Serial.printf(
        "WDG TLS result=%s elapsed_ms=%lu stack_high_water=%u canceled=%s\n",
        connected ? "connected" : "failed", static_cast<unsigned long>(millis() - startedMs),
        static_cast<unsigned>(tlsConnectJob.stackHighWater), uploadCancelRequested ? "yes" : "no");
    return connected;
}

bool startControlledWifiJoin(const String &ssid, const String &password, const LinkTarget &target,
                             bool bindTarget, bool pmfCapable, wifi_auth_mode_t authThreshold,
                             const char *attemptName) {
    wifi_config_t wifiConfig;
    memset(&wifiConfig, 0, sizeof(wifiConfig));
    ssid.toCharArray(reinterpret_cast<char *>(wifiConfig.sta.ssid), sizeof(wifiConfig.sta.ssid));
    password.toCharArray(reinterpret_cast<char *>(wifiConfig.sta.password),
                         sizeof(wifiConfig.sta.password));
    wifiConfig.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    wifiConfig.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    wifiConfig.sta.threshold.rssi = -90;
    wifiConfig.sta.threshold.authmode = authThreshold;
    wifiConfig.sta.pmf_cfg.capable = pmfCapable;
    wifiConfig.sta.pmf_cfg.required = false;
#ifdef WPA3_SAE_PWE_BOTH
    wifiConfig.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
#else
    wifiConfig.sta.sae_pwe_h2e = WPA3_SAE_PWE_UNSPECIFIED;
#endif
#ifdef CONFIG_ESP_WIFI_WPA3_COMPATIBLE_SUPPORT
    wifiConfig.sta.disable_wpa3_compatible_mode = 0;
#endif
    wifiConfig.sta.failure_retry_cnt = 3;
    wifiConfig.sta.btm_enabled = 0;
    wifiConfig.sta.mbo_enabled = 0;
    wifiConfig.sta.rm_enabled = 0;

    if (bindTarget && target.found && target.channel > 0) {
        wifiConfig.sta.channel = static_cast<uint8_t>(target.channel);
        wifiConfig.sta.bssid_set = true;
        memcpy(wifiConfig.sta.bssid, target.bssid, sizeof(wifiConfig.sta.bssid));
    }

    esp_err_t storageErr = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    esp_err_t configErr = esp_wifi_set_config(WIFI_IF_STA, &wifiConfig);
    esp_err_t connectErr = configErr == ESP_OK ? esp_wifi_connect() : ESP_FAIL;
    Serial.printf(
        "WiFi idf join attempt=%s target=%s channel=%d auth=%s storage=%s config=%s "
        "connect=%s pmf=%s btm=off mbo=off threshold=%s\n",
        attemptName, wifiConfig.sta.bssid_set ? "bssid" : "auto",
        wifiConfig.sta.channel, target.found ? authModeName(target.auth).c_str() : "unknown",
        esp_err_to_name(storageErr), esp_err_to_name(configErr), esp_err_to_name(connectErr),
        pmfCapable ? "optional" : "off", authModeName(wifiConfig.sta.threshold.authmode).c_str());
    return configErr == ESP_OK && connectErr == ESP_OK;
}

bool waitForWifiConnect(uint32_t timeoutMs) {
    uint32_t startedMs = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - startedMs < timeoutMs &&
           !uploadCancelRequested) {
        serviceBusyWork();
        delay(24);
    }
    return WiFi.status() == WL_CONNECTED;
}

void resetWifiStaForJoin() {
    WiFi.disconnect(false, true);
    esp_wifi_disconnect();
    uint32_t startedMs = millis();
    while (millis() - startedMs < 500 && WiFi.status() == WL_IDLE_STATUS &&
           !uploadCancelRequested) {
        serviceBusyWork();
        delay(10);
    }
    delay(80);
    WiFi.mode(WIFI_STA);
    applyWifiCompatibilityMode();
}

bool startSimpleWifiJoin(const String &ssid, const String &password) {
    WiFi.persistent(false);
    WiFi.setAutoReconnect(false);
    WiFi.setSleep(false);
    WiFi.setMinSecurity(password.length() == 0 ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA_PSK);
    WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
    WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
    wl_status_t status = password.length() == 0 ? WiFi.begin(ssid.c_str(), nullptr)
                                                : WiFi.begin(ssid.c_str(), password.c_str());
    Serial.printf("WiFi simple join status=%d min_security=%s scan=all sort=signal\n",
                  static_cast<int>(status),
                  password.length() == 0 ? "OPEN" : "WPA_PSK");
    return status != WL_CONNECT_FAILED;
}

bool connectUploadWifi(const String &ssid, const String &password) {
    LinkTarget target;
    return connectUploadWifi(ssid, password, target);
}

bool connectUploadWifi(const String &ssid, const String &password, const LinkTarget &target) {
    uploadState = UPLOAD_CONNECTING;
    uploadStatusText = "CONNECT";
    refreshUi(true);

    clearWifiDisconnectReason();
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    applyWifiCompatibilityMode();
    bool ok = false;

    clearWifiDisconnectReason();
    resetWifiStaForJoin();
    if (uploadCancelRequested) {
        return false;
    }
    clearWifiDisconnectReason();
    wifiJoinActive = true;
    bool started = startSimpleWifiJoin(ssid, password);
    ok = started && waitForWifiConnect(WIFI_CONNECT_TIMEOUT_MS);
    wifiJoinActive = false;
    uint8_t simpleReason = meaningfulWifiFailureReason();
    Serial.printf("WiFi simple join result ok=%s status=%d reason=%u name=%s\n",
                  ok ? "yes" : "no", static_cast<int>(WiFi.status()), simpleReason,
                  wifiReasonName(simpleReason));

    LinkTarget joinTarget = target;
    if (!ok && !uploadCancelRequested && !joinTarget.found) {
        joinTarget = scanForLinkSsid(ssid);
    }

    size_t targetAttempts = linkTargetCount > 0 ? min(linkTargetCount, static_cast<size_t>(2))
                                                : (joinTarget.found ? 1 : 0);
    for (size_t targetIndex = 0; targetIndex < targetAttempts && !ok && !uploadCancelRequested;
         ++targetIndex) {
        LinkTarget tryTarget = linkTargetCount > 0 ? linkTargets[targetIndex] : joinTarget;
        clearWifiDisconnectReason();
        resetWifiStaForJoin();
        clearWifiDisconnectReason();
        wifiJoinActive = true;
        started = startControlledWifiJoin(ssid, password, tryTarget, true, true,
                                          tryTarget.auth == WIFI_AUTH_OPEN ? WIFI_AUTH_OPEN
                                                                           : WIFI_AUTH_WPA_PSK,
                                          "bssid-compatible");
        ok = started && waitForWifiConnect(WIFI_FALLBACK_CONNECT_TIMEOUT_MS);
        wifiJoinActive = false;
        uint8_t reason = meaningfulWifiFailureReason();
        Serial.printf("WiFi idf join result target=%u attempt=bssid-compatible ok=%s status=%d "
                      "reason=%u name=%s\n",
                      static_cast<unsigned>(targetIndex), ok ? "yes" : "no",
                      static_cast<int>(WiFi.status()), reason, wifiReasonName(reason));
    }

    if (!ok && !uploadCancelRequested) {
        LinkTarget autoTarget = joinTarget;
        autoTarget.found = false;
        autoTarget.channel = 0;
        clearWifiDisconnectReason();
        resetWifiStaForJoin();
        clearWifiDisconnectReason();
        wifiJoinActive = true;
        started = startControlledWifiJoin(
            ssid, password, autoTarget, false, true,
            password.length() == 0 ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA_PSK, "auto-compatible");
        ok = started && waitForWifiConnect(WIFI_FALLBACK_CONNECT_TIMEOUT_MS);
        wifiJoinActive = false;
        uint8_t reason = meaningfulWifiFailureReason();
        Serial.printf("WiFi idf join result target=auto attempt=auto-compatible ok=%s status=%d "
                      "reason=%u name=%s\n",
                      ok ? "yes" : "no", static_cast<int>(WiFi.status()), reason,
                      wifiReasonName(reason));
    }

    Serial.printf("WiFi link result=%s status=%d\n", ok ? "connected" : "failed",
                  static_cast<int>(WiFi.status()));
    if (!ok) {
        uint8_t reason = meaningfulWifiFailureReason();
        Serial.printf("WiFi link failure detail saw_disconnect=%s reason=%u name=%s age_ms=%lu\n",
                      sawWifiDisconnect ? "yes" : "no", reason, wifiReasonName(reason),
                      firstWifiJoinFailureMs == 0
                          ? 0UL
                          : static_cast<unsigned long>(millis() - firstWifiJoinFailureMs));
    }
    return ok;
}

LinkConfig loadLinkConfig() {
    LinkConfig config;
    config.ssid = WIFI_SSID_FALLBACK;
    config.password = WIFI_PASSWORD_FALLBACK;
    config.apiKey = WDG_API_KEY_FALLBACK;

    const char *ssidSource = "firmware";
    const char *passwordSource = "firmware";
    const char *apiKeySource = "firmware";
    if (ALLOW_SD_LINK_CONFIG) {
        String sdSsid = readSdTextFile(WIFI_SSID_PATH);
        String sdPassword = readSdTextFile(WIFI_PASSWORD_PATH);
        String sdApiKey = readSdTextFile(WDG_API_KEY_PATH);
        if (sdSsid.length() > 0) {
            config.ssid = sdSsid;
            ssidSource = "sd";
        }
        if (sdPassword.length() > 0) {
            config.password = sdPassword;
            passwordSource = "sd";
        }
        if (sdApiKey.length() > 0) {
            config.apiKey = sdApiKey;
            apiKeySource = "sd";
        }
    }

    Serial.printf("Link config ssid_source=%s password_source=%s api_key_source=%s "
                  "api_key_present=%s sd_override=%s\n",
                  ssidSource, passwordSource,
                  apiKeySource, config.apiKey.length() ? "yes" : "no",
                  ALLOW_SD_LINK_CONFIG ? "enabled" : "disabled");
    return config;
}

bool pauseRadiosForLinkTest() {
    advNodesSet(false);
    stopCaptureScan();
    shutdownBleScanner();
    bool resumeMesh = meshRadioSuspend();
    closeTripMeshLog();
    return resumeMesh;
}

void clearLinkTargets() {
    linkTargetCount = 0;
    for (size_t i = 0; i < MAX_LINK_TARGETS; ++i) {
        linkTargets[i] = LinkTarget();
    }
}

void addLinkTarget(const LinkTarget &candidate) {
    size_t insertAt = linkTargetCount;
    for (size_t i = 0; i < linkTargetCount; ++i) {
        if (candidate.rssi > linkTargets[i].rssi) {
            insertAt = i;
            break;
        }
    }

    if (insertAt >= MAX_LINK_TARGETS) {
        return;
    }

    if (linkTargetCount < MAX_LINK_TARGETS) {
        ++linkTargetCount;
    }

    for (size_t i = linkTargetCount - 1; i > insertAt; --i) {
        linkTargets[i] = linkTargets[i - 1];
    }
    linkTargets[insertAt] = candidate;
}

LinkTarget scanForLinkSsid(const String &ssid) {
    clearLinkTargets();
    WiFi.mode(WIFI_STA);
    applyWifiCompatibilityMode();
    WiFi.scanDelete();
    Serial.println("WiFi link scan started");
    int networks = WiFi.scanNetworks(true, true, false, WIFI_LINK_SCAN_DWELL_MS);
    if (networks == WIFI_SCAN_RUNNING) {
        uint32_t scanStartedMs = millis();
        while (millis() - scanStartedMs < WIFI_LINK_SCAN_TIMEOUT_MS && !uploadCancelRequested) {
            networks = WiFi.scanComplete();
            if (networks != WIFI_SCAN_RUNNING) {
                break;
            }
            serviceBusyWork();
            delay(10);
        }
    }
    if (networks == WIFI_SCAN_RUNNING) {
        esp_wifi_scan_stop();
        networks = WIFI_SCAN_FAILED;
    }
    if (networks < 0) {
        Serial.printf("WiFi link scan failed result=%d\n", networks);
        networks = 0;
    }
    LinkTarget target;
    for (int i = 0; i < networks; ++i) {
        String networkSsid = WiFi.SSID(i);
        if (networkSsid == ssid || networkSsid.equalsIgnoreCase(ssid)) {
            LinkTarget candidate;
            candidate.found = true;
            candidate.rssi = WiFi.RSSI(i);
            candidate.channel = WiFi.channel(i);
            candidate.auth = WiFi.encryptionType(i);
            const uint8_t *bssid = WiFi.BSSID(i);
            if (bssid) {
                memcpy(candidate.bssid, bssid, sizeof(candidate.bssid));
            }
            addLinkTarget(candidate);
            Serial.printf("WiFi link match rssi=%d channel=%d auth=%s\n", candidate.rssi,
                          candidate.channel, authModeName(candidate.auth).c_str());
        }
    }
    if (linkTargetCount > 0) {
        target = linkTargets[0];
    }
    Serial.printf("WiFi link scan result=%s networks=%d rssi=%d channel=%d auth=%s\n",
                  target.found ? "found" : "missing", networks, target.found ? target.rssi : 0,
                  target.channel, target.found ? authModeName(target.auth).c_str() : "none");
    WiFi.scanDelete();
    return target;
}

void testWifiLink() {
    uploadCancelRequested = false;
    uploadRunning = true;
    invalidateStorageList();
    LinkConfig config = loadLinkConfig();
    setScreen(SCREEN_STORAGE);
    uploadMode = true;
    uploadState = UPLOAD_CONNECTING;
    uploadStatusText = "CONNECT";
    uploadLastHttpStatus = 0;
    refreshUi(true);

    if (config.ssid.length() == 0) {
        uploadState = UPLOAD_ERROR;
        uploadStatusText = ui_missing_upload_config(false, true);
        setStorageNotice(uploadStatusText);
        uploadRunning = false;
        uploadMode = false;
        Serial.println("WiFi link test failed reason=missing_ssid");
        refreshUi(true);
        return;
    }

    bool resumeMesh = pauseRadiosForLinkTest();
    bool wifiOk = connectUploadWifi(config.ssid, config.password);
    bool tlsOk = false;
    if (wifiOk && !uploadCancelRequested) {
        uploadStatusText = "TLS";
        setStorageNotice("WDG HANDSHAKE");
        refreshUi(true);
        WardriverSecureClient probe;
        probe.setCACertBundle(trustRoots, trustRootsEnd - trustRoots);
        probe.setHandshakeTimeout(WDG_TLS_CONNECT_TIMEOUT_MS / 1000UL);
        tlsOk = connectTlsCooperatively(probe, WDG_UPLOAD_HOST, WDG_UPLOAD_PORT,
                                        WDG_TLS_CONNECT_TIMEOUT_MS);
        probe.stop();
    }

    if (uploadCancelRequested) {
        uploadState = UPLOAD_DONE;
        uploadStatusText = "LINK CANCEL";
        setStorageNotice("CANCELED");
        Serial.println("WDG link test result=canceled");
    } else if (wifiOk && tlsOk) {
        uploadState = UPLOAD_DONE;
        uploadStatusText = "LINK OK";
        setStorageNotice("WDG LINK OK");
        Serial.printf("WDG link test result=connected rssi=%d host=%s port=%u\n",
                      WiFi.RSSI(), WDG_UPLOAD_HOST, WDG_UPLOAD_PORT);
    } else {
        uploadState = UPLOAD_ERROR;
        uploadStatusText = wifiOk ? "TLS" : "WIFI";
        setStorageNotice(wifiOk ? "TLS FAILED" : "WIFI FAILED");
        Serial.printf("WDG link test result=failed phase=%s status=%d\n",
                      wifiOk ? "tls" : "wifi", static_cast<int>(WiFi.status()));
    }

    WiFi.disconnect(false, true);
    uploadRunning = false;
    uploadMode = false;
    restoreCaptureRadio();
    meshRadioResume(resumeMesh);
    refreshUi(true);
    uploadCancelRequested = false;
}

void waitForUploadRetry(uint32_t seconds) {
    if (seconds == 0) {
        return;
    }
    uploadStatusText = "WAIT";
    setStorageNotice("SERVER BUSY");
    refreshUi(true);
    uint32_t startedMs = millis();
    uint32_t waitMs = seconds * 1000UL;
    while (millis() - startedMs < waitMs && !uploadCancelRequested) {
        serviceBusyWork();
        delay(9);
    }
}

void appendJsonString(String &json, const char *value) {
    json += '"';
    for (const uint8_t *p = reinterpret_cast<const uint8_t *>(value); p && *p; ++p) {
        if (*p == '"' || *p == '\\') {
            json += '\\';
            json += static_cast<char>(*p);
        } else if (*p >= 0x20) {
            json += static_cast<char>(*p);
        }
    }
    json += '"';
}

String meshRecordJson(const mesh_wdg_record &record) {
    String json;
    json.reserve(360);
    json += "{\"node_id\":";
    appendJsonString(json, record.node_id);
    json += ",\"node_type\":";
    appendJsonString(json, record.node_type);
    json += ",\"name\":";
    appendJsonString(json, record.name);
    json += ",\"lat\":";
    json += String(record.latitude, 6);
    json += ",\"lon\":";
    json += String(record.longitude, 6);
    json += ",\"rssi\":";
    json += String(record.rssi, 1);
    json += ",\"first_seen\":";
    appendJsonString(json, record.first_seen);
    json += ",\"type\":\"MESHCORE\",\"network\":\"meshcore\",\"public_key\":";
    appendJsonString(json, record.public_key);
    json += ",\"path_hops\":";
    json += String(record.path_hops);
    json += ",\"path_length\":";
    json += String(record.path_length);
    json += '}';
    return json;
}

bool buildMeshEnvelope(const String &records, const String &apiKey, String &envelope) {
    String payload;
    payload.reserve(records.length() + 52);
    payload = "{\"networks\":[],\"aircraft\":[],\"meshcore_nodes\":[";
    payload += records;
    payload += "]}";

    size_t encodedCapacity = ((payload.length() + 2) / 3) * 4 + 1;
    unsigned char *encoded = static_cast<unsigned char *>(malloc(encodedCapacity));
    if (!encoded)
        return false;
    size_t encodedLength = 0;
    int base64Result = mbedtls_base64_encode(
        encoded, encodedCapacity, &encodedLength,
        reinterpret_cast<const unsigned char *>(payload.c_str()), payload.length());
    if (base64Result != 0 || encodedLength >= encodedCapacity) {
        free(encoded);
        return false;
    }
    encoded[encodedLength] = 0;
    String data(reinterpret_cast<char *>(encoded));
    free(encoded);

    uint8_t nonceBytes[8];
    esp_fill_random(nonceBytes, sizeof(nonceBytes));
    static const char hex[] = "0123456789abcdef";
    char nonce[17];
    for (size_t i = 0; i < sizeof(nonceBytes); ++i) {
        nonce[i * 2] = hex[nonceBytes[i] >> 4];
        nonce[i * 2 + 1] = hex[nonceBytes[i] & 0x0f];
    }
    nonce[16] = 0;

    String signedText(nonce);
    signedText += data;
    uint8_t digest[32];
    const mbedtls_md_info_t *info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (!info || mbedtls_md_hmac(info, reinterpret_cast<const unsigned char *>(apiKey.c_str()),
                                 apiKey.length(),
                                 reinterpret_cast<const unsigned char *>(signedText.c_str()),
                                 signedText.length(), digest) != 0)
        return false;
    char signature[65];
    for (size_t i = 0; i < sizeof(digest); ++i) {
        signature[i * 2] = hex[digest[i] >> 4];
        signature[i * 2 + 1] = hex[digest[i] & 0x0f];
    }
    signature[64] = 0;
    memset(digest, 0, sizeof(digest));

    envelope.remove(0);
    envelope.reserve(data.length() + 120);
    envelope = "{\"data\":\"";
    envelope += data;
    envelope += "\",\"nonce\":\"";
    envelope += nonce;
    envelope += "\",\"sig\":\"";
    envelope += signature;
    envelope += "\"}";
    return true;
}

wdg::Reply finishWdgRequest(WardriverSecureClient &client, bool sent,
                            std::unique_ptr<char[]> *history = nullptr) {
    wdg::Reply reply;
    if (sent && waitForClientData(client, WDG_UPLOAD_TIMEOUT_MS)) {
        const uint32_t started = millis();
        reply = wdg::readReply([&]() -> int {
            while (!uploadCancelRequested && millis() - started < 8000) {
                if (client.available())
                    return client.read();
                if (!client.connected())
                    return -1;
                serviceBusyWork();
                delay(9);
            }
            return -2;
        }, history);
    }
    client.stop();
    if (history) return reply;
    uploadLastHttpStatus = reply.status;
    if (uploadCancelRequested) {
        reply.result = WdgResult::Failed;
    } else if (reply.status == 429 ||
               (reply.retryable() && reply.retryAfter > WDG_UPLOAD_MAX_RETRY_SECONDS)) {
        // Do not shorten the server's delay or immediately try another file.
        reply.result = WdgResult::Throttled;
    }
    if (reply.result == WdgResult::Sent)
        uploadTotals.reported.add(reply.reported);
    Serial.printf("WDG http=%d result=%s\n", reply.status, wdg::label(reply.result));
    return reply;
}

bool retryWdgRequest(const wdg::Reply &reply, uint8_t attempt) {
    if (uploadCancelRequested || reply.result != WdgResult::Failed || !reply.retryable() ||
        attempt >= WDG_UPLOAD_MAX_ATTEMPTS)
        return false;
    waitForUploadRetry(reply.retryAfter ? reply.retryAfter : WDG_UPLOAD_RETRY_SECONDS * attempt);
    return !uploadCancelRequested;
}

WdgResult postMeshBatch(const String &records, uint8_t recordCount, const String &apiKey,
                        const String &path, wdg::UploadRecord &record) {
    uploadLastHttpStatus = 0;
    for (uint8_t attempt = 1; attempt <= WDG_UPLOAD_MAX_ATTEMPTS && !uploadCancelRequested;
         ++attempt) {
        String body;
        if (!buildMeshEnvelope(records, apiKey, body)) {
            Serial.println("WDG mesh envelope allocation/HMAC failed");
            return WdgResult::Failed;
        }

        uploadState = UPLOAD_SENDING;
        uploadStatusText = String("MESH ") + recordCount;
        refreshUi(true);
        WardriverSecureClient client;
        client.setCACertBundle(trustRoots, trustRootsEnd - trustRoots);
        client.setHandshakeTimeout(WDG_TLS_CONNECT_TIMEOUT_MS / 1000UL);
        bool connected = connectTlsCooperatively(client, WDG_UPLOAD_HOST, WDG_UPLOAD_PORT,
                                                 WDG_TLS_CONNECT_TIMEOUT_MS);
        client.setIoTimeout(WDG_SOCKET_IO_TIMEOUT_MS);
        bool sent = false;

        if (connected) {
            String request;
            request.reserve(apiKey.length() + 240);
            request += "POST ";
            request += WDG_MESH_UPLOAD_PATH;
            request += " HTTP/1.1\r\nHost: ";
            request += WDG_UPLOAD_HOST;
            request += "\r\nUser-Agent: ADVWardriver/0.3\r\nAccept: "
                       "application/json\r\nConnection: close\r\nX-API-Key: ";
            request += apiKey;
            request += "\r\nContent-Type: application/json\r\nContent-Length: ";
            request += body.length();
            request += "\r\n\r\n";
            auto gate = startWdgPost(path, record);
            if (gate != WdgResult::Pending) {
                client.stop();
                return gate;
            }
            sent = clientPrintAll(client, request) && clientPrintAll(client, body);
            client.flush();
        }
        auto reply = finishWdgRequest(client, sent);
        if (connected) {
            captureWdgReply(record, reply);
            return reply.result;
        }
        if (!retryWdgRequest(reply, attempt))
            return reply.result;
    }
    return WdgResult::Failed;
}

WdgResult uploadMeshToWdg(const String &meshPath, const String &apiKey) {
    wdg::UploadRecord upload;
    auto state = beginWdgFile(meshPath, upload.file);
    if (state != WdgResult::Pending) return state;
    File file = SD.open(meshPath, FILE_READ);
    if (!file)
        return WdgResult::CheckSD;
    String magic = file.readStringUntil('\n');
    magic.trim();
    file.readStringUntil('\n'); // Column header; v1 and v2 share fields 0-10.
    if (!magic.startsWith("CardputerADV-MeshCore-")) {
        file.close();
        Serial.printf("WDG mesh rejected unknown file path=%s\n", meshPath.c_str());
        return WdgResult::Failed;
    }

    String records;
    records.reserve(4800);
    uint8_t batchCount = 0;
    uint32_t eligible = 0;
    uint32_t skipped = 0;
    wdg::MeshSummary summary;
    auto sendBatch = [&]() {
        WdgResult result = postMeshBatch(records, batchCount, apiKey, meshPath, upload);
        summary.record(result, uploadLastHttpStatus);
        return wdg::delivered(result);
    };
    while (file.available() && !uploadCancelRequested) {
        String line = file.readStringUntil('\n');
        mesh_wdg_record record;
        if (!mesh_parse_mcl_row(line.c_str(), &record)) {
            ++skipped;
            continue;
        }
        String recordJson = meshRecordJson(record);
        if (batchCount)
            records += ',';
        records += recordJson;
        ++batchCount;
        ++eligible;
        if (batchCount >= WDG_MESH_BATCH_RECORDS) {
            if (!sendBatch()) {
                file.close();
                return finishWdgFile(meshPath, upload, summary.result, summary.status);
            }
            records.remove(0);
            batchCount = 0;
        }
        serviceBusyWork(false);
    }
    bool complete = file.position() == file.size();
    file.close();
    if (uploadCancelRequested)
        return WdgResult::Failed;
    if (!complete)
        return WdgResult::CheckSD;
    if (batchCount && !sendBatch())
        return finishWdgFile(meshPath, upload, summary.result, summary.status);
    Serial.printf("WDG mesh eligible=%lu skipped=%lu batches=%lu\n",
                  static_cast<unsigned long>(eligible), static_cast<unsigned long>(skipped),
                  static_cast<unsigned long>(summary.batches));
    return finishWdgFile(meshPath, upload, summary.result, summary.status);
}

WdgResult uploadCsvToWdg(const String &csvPath, const String &apiKey) {
    wdg::UploadRecord upload;
    auto state = beginWdgFile(csvPath, upload.file);
    if (state != WdgResult::Pending) return state;
    for (uint8_t attempt = 1; attempt <= WDG_UPLOAD_MAX_ATTEMPTS && !uploadCancelRequested;
         ++attempt) {
        File file = SD.open(csvPath, FILE_READ);
        if (!file) {
            uploadLastHttpStatus = 0;
            Serial.printf("WDG upload open failed path=%s\n", csvPath.c_str());
            return WdgResult::CheckSD;
        }

        uint32_t fileSize = file.size();
        if (fileSize != upload.file.size) {
            file.close();
            return WdgResult::Changed;
        }
        if (fileSize <= WIGLE_HEADER_ONLY_BYTES) {
            file.close();
            Serial.printf("WDG upload ignored header-only path=%s bytes=%lu\n", csvPath.c_str(),
                          static_cast<unsigned long>(fileSize));
            return WdgResult::Skipped;
        }

        uploadState = UPLOAD_SENDING;
        uploadStatusText = "TLS";
        refreshUi(true);

        constexpr const char *boundary = "----c6wardriver7f3a";
        String filename = fileNameFromPath(csvPath);
        String head;
        head.reserve(filename.length() + 112);
        head += "--";
        head += boundary;
        head += "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"";
        head += filename;
        head += "\"\r\nContent-Type: text/csv\r\n\r\n";
        String tail;
        tail.reserve(strlen(boundary) + 8);
        tail += "\r\n--";
        tail += boundary;
        tail += "--\r\n";
        uint32_t contentLength = head.length() + fileSize + tail.length();

        WardriverSecureClient client;
        client.setCACertBundle(trustRoots, trustRootsEnd - trustRoots);
        client.setHandshakeTimeout(WDG_TLS_CONNECT_TIMEOUT_MS / 1000UL);
        bool connected = connectTlsCooperatively(client, WDG_UPLOAD_HOST, WDG_UPLOAD_PORT,
                                                 WDG_TLS_CONNECT_TIMEOUT_MS);
        // Secure connect stores its timeout in two places; update both so an
        // individual encrypted write cannot monopolize the UI loop.
        client.setIoTimeout(WDG_SOCKET_IO_TIMEOUT_MS);
        bool sent = false;

        if (connected) {
            String request;
            request.reserve(apiKey.length() + strlen(boundary) + 224);
            request += "POST ";
            request += WDG_UPLOAD_PATH;
            request += " HTTP/1.1\r\nHost: ";
            request += WDG_UPLOAD_HOST;
            request += "\r\nUser-Agent: ADVWardriver/0.2\r\nAccept: "
                       "application/json\r\nConnection: close\r\nX-API-Key: ";
            request += apiKey;
            request += "\r\nContent-Type: multipart/form-data; boundary=";
            request += boundary;
            request += "\r\nContent-Length: ";
            request += contentLength;
            request += "\r\n\r\n";

            auto gate = startWdgPost(csvPath, upload);
            if (gate != WdgResult::Pending) {
                client.stop();
                file.close();
                return gate;
            }
            sent = clientPrintAll(client, request) && clientPrintAll(client, head);
            uint8_t buffer[WDG_UPLOAD_BUFFER_BYTES];
            uint32_t fileBytesSent = 0;
            uint8_t lastPercent = 255;
            uploadStatusText = "0%";
            refreshUi(true);
            while (sent && file.available() && !uploadCancelRequested) {
                int readBytes = file.read(buffer, sizeof(buffer));
                if (readBytes <= 0) {
                    sent = false;
                    break;
                }
                sent = clientWriteAll(client, buffer, static_cast<size_t>(readBytes));
                fileBytesSent += static_cast<uint32_t>(readBytes);
                uint8_t percent =
                    static_cast<uint8_t>(min<uint32_t>(100, (fileBytesSent * 100UL) / fileSize));
                if (percent != lastPercent && (percent == 100 || percent / 5 != lastPercent / 5)) {
                    lastPercent = percent;
                    uploadStatusText = String(percent) + "%";
                    refreshUi();
                }
            }
            sent = sent && !uploadCancelRequested && fileBytesSent == fileSize &&
                   clientPrintAll(client, tail);
            client.flush();
        }
        file.close();

        if (connected && sent) {
            uploadStatusText = "VERIFY";
            refreshUi(true);
        }
        auto reply = finishWdgRequest(client, sent);
        if (connected) {
            captureWdgReply(upload, reply);
            return finishWdgFile(csvPath, upload, reply.result, reply.status);
        }
        if (!retryWdgRequest(reply, attempt))
            return reply.result;
    }
    return WdgResult::Failed;
}

// This request never sends a log, filename, job ID or file digest. Compare
// the small recent window locally and discard it before returning to Files.
const char *checkRecentUploads(const String &key) {
    std::unique_ptr<char[]> body;
    {
        WardriverSecureClient client;
        client.setCACertBundle(trustRoots, trustRootsEnd - trustRoots);
        client.setHandshakeTimeout(WDG_TLS_CONNECT_TIMEOUT_MS / 1000UL);
        if (!connectTlsCooperatively(client, WDG_UPLOAD_HOST, WDG_UPLOAD_PORT,
                                      WDG_TLS_CONNECT_TIMEOUT_MS)) {
            client.stop();
            return "TLS failed / held";
        }
        client.setIoTimeout(WDG_SOCKET_IO_TIMEOUT_MS);
        String request;
        if (!request.reserve(key.length() + 200)) return "Low memory / held";
        request = "GET /api/upload-history?limit=5 HTTP/1.1\r\nHost: ";
        request += WDG_UPLOAD_HOST;
        request += "\r\nAccept: application/json\r\nConnection: close\r\nX-API-Key: ";
        request += key;
        request += "\r\n\r\n";
        auto reply = finishWdgRequest(client, !uploadCancelRequested && clientPrintAll(client, request),
                                      &body);
        if (reply.status == 401 || reply.status == 403) return "Check WDG key / held";
        if (reply.status == 429) return "Busy / try later";
        if (reply.status != 200 || !body) return "Unreadable reply / held";
    }
    if (uploadCancelRequested) return "Cancelled";
    auto &panel = historyPanel;
    auto &r = panel.record;
    char digest[65];
    for (size_t i = 0; i < sizeof(r.file.sha); ++i)
        snprintf(digest + 2 * i, 3, "%02x", unsigned(r.file.sha[i]));
    String name = fileNameFromPath(panel.path);
    auto match = wdg::matchHistory(body.get(), {name.c_str(), r.file.size, digest, r.job, false});
    body.reset();
    switch (match.state) {
    case wdg::HistoryMatch::Missing: return "Not in recent 5 / held";
    case wdg::HistoryMatch::Possible: return "Possible match / held";
    case wdg::HistoryMatch::Ambiguous: return "Conflicting results / held";
    case wdg::HistoryMatch::Waiting: return "Still processing / held";
    case wdg::HistoryMatch::Rejected: return "Check WDG result / held";
    case wdg::HistoryMatch::Confirmed: break;
    default: return "Unknown reply / held";
    }
    auto confirmed = r;
    confirmed.phase = 'V';
    confirmed.result = WdgResult::Sent;
    confirmed.reported = match.reported;
    auto saved = wdg::appendRecord(SD, panel.path.c_str(), confirmed, serviceReceiptRead);
    if (saved != WdgResult::Sent) {
        panel.state = saved;
        panel.record = wdg::UploadRecord{};
        return "Reopen history / check SD";
    }
    panel.state = saved;
    panel.record = confirmed;
    return "WDG confirmed / file kept";
}

void verifyUploadHistory() {
    auto &panel = historyPanel;
    if (!panel.open || !panel.verifiable()) return;
    if (!sdReady || wardriveStarted || advNodeWritesPending() || uploadRequested ||
        uploadRunning || !recoverNodeWrites("/sd/wardrive")) {
        panel.message = "Check SD and stop first";
        return;
    }
    panel.state = wdg::readReceipt(SD, panel.path.c_str(), serviceReceiptRead, true, &panel.record);
    if (!panel.verifiable()) {
        panel.message = "Receipt changed / check SD";
        return;
    }
    LinkConfig config = loadLinkConfig();
    if (const char *missing = ui_missing_upload_config(config.ssid.length(), config.apiKey.length())) {
        panel.message = missing;
        return;
    }
    if (config.apiKey.indexOf('\r') >= 0 || config.apiKey.indexOf('\n') >= 0) {
        panel.message = "Check WDG key";
        return;
    }
    auto previousState = uploadState;
    String previousStatus = uploadStatusText;
    uploadRunning = uploadMode = true;
    uploadCancelRequested = false;
    prepareForUpload();
    releaseUiFramebuffer();
    panel.message = connectUploadWifi(config.ssid, config.password) && !uploadCancelRequested
                    ? checkRecentUploads(config.apiKey) : "WiFi failed / held";
    if (uploadCancelRequested) panel.message = "Cancelled / reopen to recheck";
    WiFi.disconnect(false, true);
    uploadRunning = uploadMode = uploadCancelRequested = false;
    // A newly verified receipt supersedes the earlier held status. This
    // was a history lookup, so never reuse counters from an upload.
    const bool updated = panel.state == WdgResult::Sent && panel.record.phase == 'V';
    uploadState = updated ? UPLOAD_DONE : previousState;
    uploadStatusText = updated ? String("HISTORY UPDATED") : previousStatus;
    restoreCaptureRadio();
    restoreUiFramebuffer();
}

void prepareForUpload() {
    advNodesSet(false);
    invalidateStorageList();
    wardriveStarted = false;
    wardriveManualPaused = true;
    meshRadioSuspend();
    stopCaptureScan();
    shutdownBleScanner();
    if (localLogActive) {
        finalizeActiveLogFile();
    }
    closeTripMeshLog();
    finishTrip();
}

void uploadPendingWdgFiles() {
    uploadRequested = false;
    uploadRunning = true;
    uploadMode = true;
    uploadCancelRequested = false;
    uploadTotals = {};
    uploadLastHttpStatus = 0;
    uploadStatusText = "START";
    setScreen(SCREEN_UPLOADS);
    refreshUi(true);

    if (!sdReady) {
        uploadState = UPLOAD_ERROR;
        uploadStatusText = "NO SD";
        Serial.println("WDG upload failed reason=sd_not_ready");
        uploadRunning = false;
        uploadMode = false;
        refreshUi(true);
        return;
    }

    LinkConfig config = loadLinkConfig();
    if (const char *missing =
            ui_missing_upload_config(config.ssid.length(), config.apiKey.length())) {
        uploadState = UPLOAD_ERROR;
        uploadStatusText = missing;
        setStorageNotice(missing);
        Serial.printf("WDG upload failed reason=missing_config ssid=%s api_key=%s\n",
                      config.ssid.length() ? "yes" : "no", config.apiKey.length() ? "yes" : "no");
        uploadRunning = false;
        uploadMode = false;
        refreshUi(true);
        return;
    }

    prepareForUpload();
    UploadQueueStats queueStats;
    size_t pendingCount = collectPendingWdgFiles(queueStats);
    Serial.printf("WDG upload plan csv=%lu mesh=%lu pending=%lu uploaded=%lu "
                  "empty=%lu review=%lu overflow=%lu check=%lu local_skips=%lu\n",
                  static_cast<unsigned long>(queueStats.csvFiles),
                  static_cast<unsigned long>(queueStats.meshFiles),
                  static_cast<unsigned long>(queueStats.pending),
                  static_cast<unsigned long>(queueStats.uploaded),
                  static_cast<unsigned long>(queueStats.headerOnly),
                  static_cast<unsigned long>(queueStats.review),
                  static_cast<unsigned long>(queueStats.overflow),
                  static_cast<unsigned long>(queueStats.check),
                  static_cast<unsigned long>(queueStats.skipped));
    if (uploadCancelRequested) {
        uploadState = UPLOAD_DONE;
        uploadStatusText = "CANCEL";
        setStorageNotice("CANCELED");
        uploadRunning = false;
        uploadMode = false;
        restoreCaptureRadio();
        meshRadioResume(true);
        invalidateStorageList();
        refreshUi(true);
        uploadCancelRequested = false;
        return;
    }
    if (pendingCount == 0) {
        uploadState = queueStats.check ? UPLOAD_ERROR : UPLOAD_DONE;
        uploadStatusText = queueStats.check ? "CHECK SD"
                         : queueStats.review ? "REVIEW FILES"
                         : "NOTHING NEW";
        setStorageNotice(uploadStatusText);
        uploadRunning = false;
        uploadMode = false;
        restoreCaptureRadio();
        meshRadioResume(true);
        invalidateStorageList();
        refreshUi(true);
        uploadCancelRequested = false;
        return;
    }

    if (!connectUploadWifi(config.ssid, config.password)) {
        uploadState = uploadCancelRequested ? UPLOAD_DONE : UPLOAD_ERROR;
        uploadStatusText = uploadCancelRequested ? "CANCEL" : "WIFI";
        setStorageNotice(uploadCancelRequested ? "CANCELED" : "WIFI FAILED");
        uploadRunning = false;
        uploadMode = false;
        WiFi.disconnect(false, true);
        restoreCaptureRadio();
        meshRadioResume(true);
        refreshUi(true);
        uploadCancelRequested = false;
        return;
    }

    // TLS needs one large contiguous allocation. The indexed canvas owns 32,400
    // bytes that are unnecessary while the upload progress page is displayed.
    releaseUiFramebuffer();

    for (size_t i = 0; i < pendingCount && !uploadCancelRequested; ++i) {
        String path = uploadCandidates[i].path;
        uploadStatusText = String(i + 1) + "/" + String(pendingCount);
        setStorageNotice(fileNameFromPath(path));
        refreshUi(true);
        auto result = path.endsWith(".MCL") ? uploadMeshToWdg(path, config.apiKey)
                                            : uploadCsvToWdg(path, config.apiKey);
        if (!uploadCancelRequested)
            uploadTotals.record(result);
        if (uploadTotals.stop != WdgResult::Pending)
            break;
        refreshUi(true);
    }

    bool cancelled = uploadCancelRequested;
    bool moreFilesRemain = queueStats.overflow;
    uploadState = !cancelled && (uploadTotals.failed || queueStats.check) ? UPLOAD_ERROR
                                                                        : UPLOAD_DONE;
    if (cancelled)
        uploadStatusText = "CANCEL";
    else if (uploadTotals.stop != WdgResult::Pending)
        uploadStatusText = wdg::label(uploadTotals.stop);
    else if (queueStats.check)
        uploadStatusText = "CHECK SD";
    else if (uploadTotals.failed)
        uploadStatusText = "SOME FAILED";
    else if (queueStats.review)
        uploadStatusText = "REVIEW FILES";
    else
        uploadStatusText = moreFilesRemain ? "MORE" : "DONE";
    setStorageNotice(uploadStatusText);
    Serial.printf("WDG files sent=%lu duplicate=%lu skipped=%lu failed=%lu status=%s more=%s\n",
                  static_cast<unsigned long>(uploadTotals.sent),
                  static_cast<unsigned long>(uploadTotals.duplicate),
                  static_cast<unsigned long>(uploadTotals.skipped),
                  static_cast<unsigned long>(uploadTotals.failed), uploadStatusText.c_str(),
                  moreFilesRemain ? "yes" : "no");
    uploadRunning = false;
    uploadMode = false;
    WiFi.disconnect(false, true);
    restoreCaptureRadio();
    meshRadioResume(true);
    restoreUiFramebuffer();
    refreshUi(true);
    uploadCancelRequested = false;
}

void serviceUploadRequest() {
    if (!uploadRequested || uploadRunning || advNodeWritesPending() || advNodesUpdateStatus().active) {
        return;
    }
    if (!recoverNodeWrites("/sd/wardrive")) {
        uploadRequested = false;
        uploadStatusText = "SD WRITE RETRY";
        refreshUi(true);
        return;
    }
    uploadPendingWdgFiles();
}

bool usbWriteAll(const uint8_t *data, size_t size) {
    size_t written = 0;
    uint32_t lastProgressMs = millis();
    while (written < size) {
        size_t chunkWritten = USB_CONSOLE.write(data + written, size - written);
        if (chunkWritten > 0) {
            written += chunkWritten;
            lastProgressMs = millis();
            continue;
        }
        if (millis() - lastProgressMs > 5000) {
            return false;
        }
        delay(1);
    }
    USB_CONSOLE.flush();
    return true;
}

bool usbPrintAll(const char *text) {
    return usbWriteAll(reinterpret_cast<const uint8_t *>(text), strlen(text));
}

void pauseForSerialDump() {
    serialDumpLockout = true;
    uploadMode = true;
    wardriveStarted = false;
    wardriveManualPaused = true;
    meshRadioSuspend();
    stopCaptureScan();
    if (localLogActive) {
        finalizeActiveLogFile();
    }
    closeTripMeshLog();
    finishTrip();
}

void dumpFileToSerial(const String &path) {
    if (!storageLogPath(path)) {
        return;
    }

    File file = SD.open(path, FILE_READ);
    if (!file) {
        USB_CONSOLE.printf("###WARDUMP ERROR open %s###\n", path.c_str());
        return;
    }

    uint32_t size = file.size();
    USB_CONSOLE.printf("###WARDUMP FILE %lu %s###\n", static_cast<unsigned long>(size),
                       path.c_str());
    uint8_t buffer[64];
    uint32_t remaining = size;
    bool readError = false;
    bool usbError = false;
    while (remaining > 0) {
        size_t requestBytes = min(static_cast<size_t>(remaining), sizeof(buffer));
        int readBytes = file.read(buffer, requestBytes);
        if (readBytes <= 0) {
            readError = true;
            break;
        }
        if (!usbWriteAll(buffer, static_cast<size_t>(readBytes))) {
            usbError = true;
            break;
        }
        remaining -= static_cast<uint32_t>(readBytes);
        updateDiscoLed();
        delay(1);
    }
    file.close();
    usbPrintAll("###WARDUMP END_FILE###\n");
    if (readError) {
        USB_CONSOLE.printf("###WARDUMP ERROR read %s remaining=%lu###\n", path.c_str(),
                           static_cast<unsigned long>(remaining));
    }
    if (usbError) {
        USB_CONSOLE.printf("###WARDUMP ERROR usb_write %s remaining=%lu###\n", path.c_str(),
                           static_cast<unsigned long>(remaining));
    }
}

void dumpSdToSerial() {
    USB_CONSOLE.println("###WARDUMP BEGIN###");
    if (!sdReady) {
        USB_CONSOLE.println("###WARDUMP ERROR sd_not_ready###");
        USB_CONSOLE.println("###WARDUMP END###");
        uploadMode = false;
        return;
    }

    pauseForSerialDump();
    esp_log_level_set("*", ESP_LOG_NONE);
    esp_log_level_set("sd_diskio", ESP_LOG_NONE);
    esp_log_level_set("vfs_fat", ESP_LOG_NONE);
    File dir = SD.open("/wardrive");
    if (!dir || !dir.isDirectory()) {
        USB_CONSOLE.println("###WARDUMP ERROR no_wardrive_dir###");
        USB_CONSOLE.println("###WARDUMP END###");
        esp_log_level_set("*", ESP_LOG_ERROR);
        esp_log_level_set("sd_diskio", ESP_LOG_ERROR);
        esp_log_level_set("vfs_fat", ESP_LOG_ERROR);
        uploadMode = false;
        meshRadioResume(true);
        return;
    }

    uint32_t count = 0;
    while (true) {
        File entry = dir.openNextFile();
        if (!entry) {
            break;
        }
        if (!entry.isDirectory()) {
            String path = entryPath("/wardrive", entry.name());
            if (storageLogPath(path)) {
                ++count;
                entry.close();
                dumpFileToSerial(path);
            } else {
                entry.close();
            }
        } else {
            entry.close();
        }
    }
    dir.close();

    USB_CONSOLE.printf("###WARDUMP COUNT %lu###\n", static_cast<unsigned long>(count));
    USB_CONSOLE.println("###WARDUMP END###");
    esp_log_level_set("*", ESP_LOG_ERROR);
    esp_log_level_set("sd_diskio", ESP_LOG_ERROR);
    esp_log_level_set("vfs_fat", ESP_LOG_ERROR);
    uploadMode = false;
    meshRadioResume(true);
    refreshUi(true);
}

void runSdSelfTest() {
    Serial.println("--- SD SELF TEST ---");
    printStorageStatus();
    if (!sdReady) {
        Serial.println("result=fail reason=sd_not_ready");
        Serial.println("--- END SD SELF TEST ---");
        return;
    }

    pauseForSerialDump();
    if (!SD.exists("/wardrive")) {
        bool madeDir = SD.mkdir("/wardrive");
        Serial.printf("mkdir_wardrive=%s\n", madeDir ? "ok" : "fail");
    }

    if (SD.exists(SD_TEST_PATH)) {
        uploadMode = false;
        Serial.println("SD self-test cancelled, test path occupied");
        return;
    }

    char payload[1536];
    for (size_t i = 0; i < sizeof(payload) - 1; ++i) {
        payload[i] = 'A' + (i % 26);
    }
    payload[sizeof(payload) - 1] = '\n';
    File writeFile = SD.open(SD_TEST_PATH, FILE_WRITE);
    if (!writeFile) {
        Serial.printf("result=fail reason=open_write path=%s\n", SD_TEST_PATH);
        Serial.println("--- END SD SELF TEST ---");
        uploadMode = false;
        return;
    }

    size_t written = writeFile.write(reinterpret_cast<const uint8_t *>(payload), sizeof(payload));
    writeFile.flush();
    uint32_t writeSize = writeFile.size();
    writeFile.close();
    Serial.printf("write bytes=%u size_after_write=%lu\n", static_cast<unsigned int>(written),
                  static_cast<unsigned long>(writeSize));

    File readFile = SD.open(SD_TEST_PATH, FILE_READ);
    if (!readFile) {
        Serial.printf("result=fail reason=open_read path=%s\n", SD_TEST_PATH);
        Serial.println("--- END SD SELF TEST ---");
        uploadMode = false;
        return;
    }

    uint32_t readSize = readFile.size();
    char buffer[65] = {};
    int readBytes = readFile.read(reinterpret_cast<uint8_t *>(buffer), sizeof(buffer) - 1);
    readFile.close();

    if (readBytes <= 0) {
        Serial.printf("result=fail reason=read_returned_%d size_before_read=%lu\n", readBytes,
                      static_cast<unsigned long>(readSize));
    } else {
        buffer[readBytes] = '\0';
        Serial.printf("read bytes=%d size_before_read=%lu payload=%s", readBytes,
                      static_cast<unsigned long>(readSize), buffer);
        Serial.println("result=pass");
    }

    bool removed = SD.remove(SD_TEST_PATH);
    Serial.printf("cleanup=%s\n", removed ? "ok" : "fail");
    uploadMode = false;
    refreshUi(true);
    Serial.println("--- END SD SELF TEST ---");
}

bool rowHasCoords(const String &line, bool wigle16) {
    int typeComma = line.lastIndexOf(',');
    if (typeComma < 0) {
        return false;
    }

    int cursor = typeComma;
    int commasBack = wigle16 ? 6 : 4;
    int commas[6] = {-1, -1, -1, -1, -1, -1};
    for (int i = 0; i < commasBack; ++i) {
        cursor = line.lastIndexOf(',', cursor - 1);
        if (cursor < 0) {
            return false;
        }
        commas[i] = cursor;
    }

    int latitudeComma = wigle16 ? commas[5] : commas[3];
    int longitudeComma = wigle16 ? commas[4] : commas[2];
    int altitudeComma = wigle16 ? commas[3] : commas[1];
    if (latitudeComma < 0 || longitudeComma < 0 || altitudeComma < 0) {
        return false;
    }

    String latitude = line.substring(latitudeComma + 1, longitudeComma);
    String longitude = line.substring(longitudeComma + 1, altitudeComma);
    latitude.trim();
    longitude.trim();
    return latitude.length() > 0 && longitude.length() > 0;
}

CsvStats readCsvStats(const String &path) {
    CsvStats stats;
    File file = SD.open(path, FILE_READ);
    if (!file) {
        return stats;
    }

    stats.ok = true;
    stats.bytes = file.size();
    bool wigle16 = false;
    while (file.available()) {
        String line = file.readStringUntil('\n');
        line.trim();
        if (line.length() == 0) {
            continue;
        }
        ++stats.lines;
        if (line.startsWith("WigleWifi-")) {
            wigle16 = line.startsWith("WigleWifi-1.6");
            continue;
        }
        if (line.startsWith("MAC,")) {
            continue;
        }
        ++stats.rows;
        if (rowHasCoords(line, wigle16)) {
            ++stats.rowsWithCoords;
        }
    }
    file.close();
    return stats;
}

void printCsvStats(const String &path) {
    CsvStats stats = readCsvStats(path);
    if (!stats.ok) {
        Serial.printf("Could not open %s\n", path.c_str());
        return;
    }
    Serial.printf("CSV %s size=%lu lines=%lu rows=%lu rows_with_coords=%lu\n", path.c_str(),
                  static_cast<unsigned long>(stats.bytes), static_cast<unsigned long>(stats.lines),
                  static_cast<unsigned long>(stats.rows),
                  static_cast<unsigned long>(stats.rowsWithCoords));
}

String entryPath(const char *dirPath, const char *name) {
    String path = name;
    if (path.startsWith("/")) {
        return path;
    }
    return String(dirPath) + "/" + path;
}

LogStats readLogStats() {
    LogStats stats;
    stats.sdOk = sdReady;
    if (!sdReady) {
        return stats;
    }

    File dir = SD.open("/wardrive");
    if (!dir || !dir.isDirectory()) {
        return stats;
    }
    stats.dirOk = true;

    while (true) {
        File entry = dir.openNextFile();
        if (!entry) {
            break;
        }
        if (!entry.isDirectory()) {
            String path = entryPath("/wardrive", entry.name());
            if (path.endsWith(".CSV")) {
                CsvStats fileStats = readCsvStats(path);
                ++stats.files;
                stats.bytes += fileStats.bytes;
                stats.rows += fileStats.rows;
                stats.rowsWithCoords += fileStats.rowsWithCoords;
                if (fileStats.bytes >= stats.largestFile.bytes) {
                    stats.largestPath = path;
                    stats.largestFile = fileStats;
                }
            }
        }
        entry.close();
    }
    dir.close();
    return stats;
}

void printSdLogSummary() {
    Serial.println("--- SD LOG CHECK ---");
    printGpsStatus();
    printWifiStatus();
    printStorageStatus();
    LogStats stats = readLogStats();
    if (!stats.sdOk) {
        Serial.println("SD not ready");
        Serial.println("--- END SD LOG CHECK ---");
        return;
    }

    if (localLogActive) {
        Serial.printf("active_log=%s observations=%lu\n", logPath.c_str(),
                      static_cast<unsigned long>(observationCount));
    }

    if (!stats.dirOk) {
        Serial.println("/wardrive directory missing");
    } else if (stats.files > 0) {
        Serial.printf("files=%lu bytes=%lu rows=%lu rows_with_coords=%lu\n",
                      static_cast<unsigned long>(stats.files),
                      static_cast<unsigned long>(stats.bytes),
                      static_cast<unsigned long>(stats.rows),
                      static_cast<unsigned long>(stats.rowsWithCoords));
        printCsvStats(stats.largestPath);
    } else {
        Serial.println("No WD_*.CSV files found");
    }
    Serial.println("--- END SD LOG CHECK ---");
}

usbReport::Hardware reportHardware(const AdvNodesStatus &nodes) {
    constexpr uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    updateBattery();
    // Keep each heap's free, largest and minimum values from one read.
    multi_heap_info_t memory{};
    heap_caps_get_info(&memory, caps);
    return {
        uint32_t(esp_reset_reason()), batteryMillivolts, uint32_t(memory.total_free_bytes),
        uint32_t(memory.largest_free_block), uint32_t(memory.minimum_free_bytes),
        uiCanvas != nullptr, hardwareStats.frames,
        hardwareStats.skipped, hardwareStats.rows, hardwareStats.maxPresentUs,
        sdReady ? sdInitFrequencyHz : 0, hardwareStats.flushes, hardwareStats.maxFlushUs,
        keypad.ready, keypad.polls, keypad.faults, keypad.overflows, keypad.recoveries,
        nodes.writerReady, nodes.inboxReady
    };
}

void printDiagnostics(const String &command) {
    usbReport::Output out([](const uint8_t *data, size_t length) {
        return USB_CONSOLE.write(data, length) == length;
    });
    if (command == "TRIP") {
        out.trip(trips.report(tripSample(), activeScreen != SCREEN_TRIP_STATS));
        return;
    }
    const auto nodes = advNodesStatus();
    if (command == "HW") {
        out.hardware(reportHardware(nodes));
        return;
    }
    const auto job = advNodesUpdateStatus();
    if (command == "REPORT") {
        const char *reason = usbReport::blocked(
            wardriveStarted || trips.live(),
            trips.finishing() || advNodeWritesPending(),
            job.active || confirmNodeUpdate || cleanup.active() || filePrompt.open || forgetPrompt.open ||
            uploadRequested || uploadRunning || uploadMode);
        if (reason) {
            out.print("ADV_REPORT error=%s", reason);
            return;
        }
    }
    AdvNodeDetail rows[5] = {};
    const uint8_t count = advNodeDetails(rows, 5);
    if (command == "NODE_STATUS") {
        out.nodes(FIRMWARE_VERSION, nodes.enabled, job, rows, count);
        return;
    }
    // No checkDrive(), inventory request, UI change or SD write. Capture
    // the selected saved trip and the existing node snapshot before printing.
    static usbReport::Session reports{esp_random()};
    const auto tripReport = trips.report(tripSample(), activeScreen != SCREEN_TRIP_STATS);
    reports.snapshot(out, tripReport, reportHardware(nodes), FIRMWARE_VERSION, nodes.enabled, job, rows, count);
}

void maintenanceCommand(const String &command) {
    if (command == "REPORT" || command == "TRIP" || command == "HW" || command == "NODE_STATUS") {
        printDiagnostics(command);
        return;
    }
    if ((cleanup.active() || filePrompt.open || forgetPrompt.open || showRecovery ||
         keyLock.locked) && command != "STATUS") {
        USB_CONSOLE.println("Review ADV screen or unlock first");
        return;
    }
    if (advNodesUpdateStatus().active && command != "STATUS") {
        USB_CONSOLE.println("NODE_ACTION busy");
        return;
    }
    if (confirmNodeUpdate && command != "STATUS") confirmNodeUpdate = false;
    if (command == "NODE_INFO" || command.startsWith("NODE_OTA")) {
        uint8_t id = 0;
        bool inventory = command == "NODE_INFO";
        if (!inventory && (!command.startsWith("NODE_OTA=") ||
            command.length() != strlen(command.c_str()) ||
            !nodePanel::target(command.c_str() + 9, id))) {
            USB_CONSOLE.println("Use !NODE_OTA=1 through 4 or !NODE_OTA=ALL then confirm on ADV");
            return;
        }
        pageMenuOpen = false;
        setScreen(SCREEN_NODES);
        lastUserInputMs = millis();
        if (displaySleeping) setDisplayAwake(true);
        if (inventory) startNodeMaintenance(true);
        else askNodeUpdate(id);
        refreshUi(true);
        return;
    }
    if ((command.startsWith("RESTORE_CLUSTER=") || command.startsWith("ADD_NODE5=")) &&
        (wardriveStarted || trips.finishing() || advNodeWritesPending())) {
        USB_CONSOLE.println("Stop and finish writes before changing pairing");
        return;
    }
    if ((command == "EJECT" || command == "FORMAT_SD") && advNodeWritesPending()) {
        USB_CONSOLE.println("SD busy / wait for writes");
        return;
    }
    if (command.startsWith("SET_SSID=")) {
        provisionSdCredential("ssid", WIFI_SSID_PATH, command.substring(9), 32);
    } else if (command.startsWith("SET_PASSWORD=")) {
        provisionSdCredential("password", WIFI_PASSWORD_PATH, command.substring(13), 64);
    } else if (command.startsWith("SET_WDG_KEY=")) {
        provisionSdCredential("wdg_key", WDG_API_KEY_PATH, command.substring(12), 128);
    } else if (command == "BACKUP_CONFIG") {
        Serial.printf("BACKUP_CONFIG result=%s\n", saveConfigBackup() ? "OK" : "FAILED");
    } else if (command == "RESTORE_CONFIG") {
        Serial.printf("RESTORE_CONFIG result=%s\n", restoreConfigBackup() ? "OK" : "FAILED");
    } else if (command.startsWith("RESTORE_CLUSTER=")) {
        bool ok = advNodesRestoreConfigBase64(command.c_str() + 16);
        Serial.printf("RESTORE_CLUSTER result=%s reboot=%u\n", ok ? "OK" : "FAILED", ok);
        if (ok) {
            delay(100);
            ESP.restart();
        }
    } else if (command.startsWith("ADD_NODE5=")) {
        bool ok = advNodesRestoreAuxBase64(command.c_str() + 10);
        Serial.printf("ADD_NODE5 result=%s reboot=%u\n", ok ? "OK" : "FAILED", ok);
        if (ok) {
            delay(100);
            ESP.restart();
        }
    } else if (command == "FORMAT_SD") {
        if (uploadRunning) {
            Serial.println("FORMAT_SD REFUSED: upload busy");
            return;
        }
        stopWardrive(true);
        advNodesSet(false);
        storageIndexDir.close();
        storageIndexRunning = storageIndexStartPending = false;
        if (!sdReady) {
            // User's exact destructive command is the ONLY path that permits formatting
            // a card whose FAT volume cannot mount. Normal initialization stays read-only.
            Serial.println("FORMAT_SD explicit recovery format on ADV SD CS12");
            sharedSpi.begin(PIN_SD_SCLK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
            sdReady = SD.begin(PIN_SD_CS, sharedSpi, SD_SPI_FREQUENCY_HZ, "/sd", 5, true);
            if (!sdReady) {
                Serial.println("FORMAT_SD FAILED: card could not mount/format");
                return;
            }
        }
        Serial.printf("FORMAT_SD target=ADV_GPIO12 size_bytes=%llu FAT32 ERASING\n", SD.cardSize());
        bool ok = SD.formatCard();
        SD.end();
        sdReady = false;
        clearSettingsCache();
        trips.clear();
        if (ok)
            initStorage();
        Serial.printf("FORMAT_SD result=%s mounted=%u write_read_verified=%u\n",
                      ok ? "OK" : "FAILED", sdReady, sdReady);
        setStorageNotice(ok && sdReady ? "FORMATTED FAT32 / PAUSED" : "FORMAT FAILED");
        setScreen(SCREEN_STORAGE);
    } else if (command == "EJECT")
        ejectStorage();
    else if (command == "PAUSE")
        stopWardrive(true);
    else if (command == "RUN")
        startWardrive();
    else if (command == "BT")
        setCaptureMode(CAPTURE_BT);
    else if (command == "AP")
        setCaptureMode(CAPTURE_AP);
    else if (command == "NODES")
        toggleNodeMode();
    else if (command == "CHECK") {
        checkDrive(true);
        return;
    }
    else if (command == "STATUS") {
        auto nodes = advNodesStatus();
        auto nodeUpdate = advNodesUpdateStatus();
        uint32_t apRate =
            trips.live() && trip.startedMs
                ? ui_rate_per_minute(totalApCount, millis() - trip.startedMs)
                : 0;
        Serial.printf(
            "ADV_STATUS keyboard=%u sd=%u sd_error=%u fix=%u sats=%d mode=%s recording=%u "
            "channel=%u rows=%lu ap=%lu ap_per_min=%lu bt=%lu nodes=%u/%u axon=%u axon_hits=%lu "
            "battery=%u battery_mv=%u theme=%s led=%s saver=%s interp=%lu heap=%lu\n",
            keypad.ready, sdReady, sdWriteError, gpsHasFreshFix(), satelliteCount(),
            captureModeName(captureMode), wardriveStarted, currentScanChannel,
            (unsigned long)observationCount, (unsigned long)totalApCount, (unsigned long)apRate,
            (unsigned long)totalBtCount, nodes.online, nodes.configured, axonDetectionEnabled,
            (unsigned long)axonDetectionCount,
            ui_battery_percent(batteryMillivolts, BATTERY_EMPTY_MV, BATTERY_FULL_MV),
            batteryMillivolts, themeName(), ledModeName(), screenSaverName(),
            (unsigned long)interpolatedNodeRows,
            (unsigned long)ESP.getFreeHeap());
        Serial.printf("NODE_OTA_STATUS active=%u node=%u completed=%u failed=%u total=%u error=%u "
                      "sent=%lu/%lu\n",
                      nodeUpdate.active, nodeUpdate.node, nodeUpdate.completed, nodeUpdate.failed,
                      nodeUpdate.total, nodeUpdate.error, (unsigned long)nodeUpdate.sent,
                      (unsigned long)nodeUpdate.size);
    } else
        Serial.println("Unknown maintenance command");
    refreshUi(true);
}
void handleSerialCommands() {
    static String maintenance;
    static bool readingMaintenance, overflow;
    while (USB_CONSOLE.available()) {
        char command = static_cast<char>(USB_CONSOLE.read());
        if (readingMaintenance) {
            if (command == '\n') {
                readingMaintenance = false;
                if (!overflow)
                    maintenanceCommand(maintenance);
                maintenance = "";
            } else if (command != '\r') {
                if (maintenance.length() < 192)
                    maintenance += command;
                else
                    overflow = true;
            }
            continue;
        }
        if (command == '!') {
            readingMaintenance = true;
            overflow = false;
            maintenance = "";
            continue;
        }
        // Drain conflicting single-key commands instead of replaying a reboot,
        // SD operation or upload once the node job has finished.
        if (advNodesUpdateStatus().active || confirmNodeUpdate || cleanup.active() ||
            filePrompt.open || forgetPrompt.open || showRecovery || keyLock.locked) continue;
        if (command == 'L' || command == 'l') {
            printSdLogSummary();
        } else if (command == 'G' || command == 'g') {
            printGpsStatus();
        } else if (command == 'W' || command == 'w') {
            printWifiStatus();
        } else if (command == 'B' || command == 'b') {
            printBleStatus();
        } else if (command == 'M' || command == 'm') {
            toggleCaptureMode();
        } else if (command == 'C' || command == 'c') {
            testWifiLink();
        } else if (command == 'Q' || command == 'q') {
            printUploadQueueSummary();
        } else if (command == 'F' || command == 'f') {
            setScreen(SCREEN_STORAGE);
            refreshUi(true);
        } else if ((command == 'D' || command == 'd' || command == 'T' || command == 't') &&
                   (advNodeWritesPending() || trips.finishing())) {
            USB_CONSOLE.println("SD busy / wait for writes");
        } else if (command == 'D' || command == 'd') {
            dumpSdToSerial();
        } else if (command == 'T' || command == 't') {
            runSdSelfTest();
        } else if (command == 'R' || command == 'r') {
            if (wardriveStarted || advNodeWritesPending() || uploadRequested || uploadRunning) {
                USB_CONSOLE.println("SD REINIT busy / stop and wait for writes");
                continue;
            }
            Serial.println("--- SD REINIT ---");
            if (localLogActive) {
                finalizeActiveLogFile();
            }
            Serial.println("SD REINIT rebooting for a clean mount");
            USB_CONSOLE.flush();
            delay(20);
            ESP.restart();
            return;
        } else if (command == 'P' || command == 'p') {
            printButtonStatus();
        } else if (command == 'U' || command == 'u') {
            uploadRequested = true;
            setScreen(SCREEN_UPLOADS);
            refreshUi(true);
        }
    }
}

void setup() {
    USB_CONSOLE.setRxBufferSize(1024);
    USB_CONSOLE.setTxBufferSize(8192);
    USB_CONSOLE.begin(115200);
    lastUserInputMs = millis();
    delay(200);
    Serial.println();
    Serial.println("M5Stack Cardputer ADV Wardriver");
    WiFi.onEvent(onWifiEvent);

    rgb.begin();
    rgb.setBrightness(32);
    setRgb(0, 0, 16);
    pinMode(PIN_LORA_CS, OUTPUT);
    digitalWrite(PIN_LORA_CS, HIGH);
    pinMode(PIN_LORA_RST, OUTPUT);
    digitalWrite(PIN_LORA_RST, LOW);
    analogReadResolution(12);
    analogSetAttenuation(ADC_11db);
    updateBattery();
    Serial.printf("ADV battery=%u%% voltage_mv=%u\n",
                  ui_battery_percent(batteryMillivolts, BATTERY_EMPTY_MV, BATTERY_FULL_MV),
                  batteryMillivolts);
    initButtons();
    initSpeaker();
    initImu();

    sharedSpi.begin(PIN_SD_SCLK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
    initDisplay();
    initStorage();
    drawBootScreen(sdReady ? "SD MOUNTED" : "NO SD CARD");
    drawBootScreen("STARTING GNSS");
    initGps();
    drawBootScreen("STARTING RADIOS");
    meshRadioBegin(sharedSpi);
    restoreCaptureRadio();
    advNodesInit();
    Serial.printf(
        "Capture profile=AP/BT switchable default=%s wifi_dwell_ms=%lu wifi_channels=%u "
        "wifi_slice=%u/%luus wifi_watchdog_ms=%lu ble_duration_s=%lu rollover=%lu csv=readback\n",
        captureModeName(captureMode), static_cast<unsigned long>(WIFI_MAX_MS_PER_CHANNEL),
        static_cast<unsigned int>(sizeof(CAPTURE_CHANNEL_PLAN) / sizeof(CAPTURE_CHANNEL_PLAN[0])),
        WIFI_RESULTS_PER_LOOP, static_cast<unsigned long>(WIFI_RESULT_SLICE_BUDGET_US),
        static_cast<unsigned long>(WIFI_SCAN_WATCHDOG_MS),
        static_cast<unsigned long>(BLE_SCAN_DURATION_SECONDS),
        static_cast<unsigned long>(LOG_ROLLOVER_COUNT));
    // Use the mount and capacity check already performed by initStorage().
    // Leave the full storage test and recovery to T or R.
    if (!sdReady) lastCheck = drive::Check::NoCard;
    switch (esp_reset_reason()) {
    case ESP_RST_BROWNOUT: resetCause = controls::Reset::Power; break;
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: resetCause = controls::Reset::Watchdog; break;
    case ESP_RST_PANIC: resetCause = controls::Reset::Fault; break;
    default: resetCause = controls::Reset::Normal; break;
    }
    showRecovery = controls::review(resetCause, trips.interrupted(), trips.historyError(),
                                    settingsRecoveryError);
    showDriveCheck = bootCheck = true;
    refreshUi(true);
}

void loop() {
    feedGps();
    rememberFix();
    serviceMeshRadio();
    handleSerialCommands();
    serviceG0Button();
    serviceButtons();
    if (forgetPrompt.open) handleForget(0);
    if (filePrompt.open) handleFilePrompt(0);
    if (cleanup.active()) serviceCleanup();
    serviceScreenSaver();
    if (scanRunning && advNodesStatus().enabled && !advNodesCanScan(0))
        stopCaptureScan();
    // Drain the stopped trip before admitting more work. Otherwise idle
    // node traffic can refill the writer queue and starve the final save.
    serviceTrip();
    if (captureChangePending && wardriveStarted) {
        advNodesDrainWrites();
        if (!localWritesPending()) setCaptureMode(requestedCaptureMode);
    }
    if (!trips.finishing())
        advNodesService(wardriveStarted && captureMode == CAPTURE_AP && !uploadMode && sdReady);
    finishNodeMaintenance();
    serviceTripAlerts();
    serviceUploadRequest();
    if (!uploadRunning && !uploadMode && !cleanup.active()) {
        serviceStorageFileIndex();
    }
    serviceNodeAutoDetect();
    serviceAxonDetector();

    if (!wardriveStarted) {
        updateDiscoLed();
        refreshUi();
        delay(2);
        return;
    }

    if (captureMode == CAPTURE_AP) {
        if (wifiResultsProcessing) {
            serviceWifiResults();
        } else {
            int16_t scanState = WiFi.scanComplete();
            if (scanState >= 0) {
                handleScanResults(scanState);
            } else if (scanState == WIFI_SCAN_RUNNING && scanRunning && lastScanStartedMs != 0 &&
                       millis() - lastScanStartedMs > WIFI_SCAN_WATCHDOG_MS) {
                uint8_t stalledChannel = currentScanChannel;
                ++scanStartFailureCount;
                Serial.printf("WiFi scan watchdog channel=%u elapsed_ms=%lu failures=%lu\n",
                              stalledChannel,
                              static_cast<unsigned long>(millis() - lastScanStartedMs),
                              static_cast<unsigned long>(scanStartFailureCount));
                stopCaptureScan();
            } else if (scanState != WIFI_SCAN_RUNNING && scanRunning) {
                ++scanStartFailureCount;
                Serial.printf("WiFi scan stalled channel=%u failures=%lu\n", currentScanChannel,
                              static_cast<unsigned long>(scanStartFailureCount));
                stopCaptureScan();
            }
        }

        if (!scanRunning && !wifiResultsProcessing &&
            millis() - lastScanFinishedMs > SCAN_RESTART_DELAY_MS) {
            startScan();
        }
    } else {
        serviceBleResults();
        serviceBleWatchdog();
        if (!bleScanRunning && !bleResultsReady && !bleResultsProcessing &&
            millis() - lastBleScanFinishedMs > BLE_SCAN_RESTART_DELAY_MS) {
            startBleScan();
        }
    }
    serviceLocalWrites();
    updateDiscoLed();
    refreshUi();
    if (millis() - lastSerialHelpMs > 60000) {
        lastSerialHelpMs = millis();
        Serial.println(
            "Serial commands: M=toggle AP/BT, W=WiFi status, B=BLE status, L=SD log check, G=GPS "
            "status, C=WiFi+WDG TLS test, F=open files screen, Q=WDG queue, U=WDG upload, D=dump "
            "SD logs, T=SD self test, R=SD reinit, P=button status");
    }
    delay(2);
}
