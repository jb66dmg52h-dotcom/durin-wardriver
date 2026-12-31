#include "storage.h"
#include "observation.h"
#include "driver/spi_master.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#define ROOT "/sdcard"
#define LOG_DIR ROOT "/SCAN"
#define ROTATE_BYTES (8u * 1024 * 1024)
#define RESERVE_BYTES (16u * 1024 * 1024)
static QueueHandle_t queue;
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static storage_status status;
static observation_position position;
static bool accepting, eject_requested;
static void set_state(unsigned value) {
    portENTER_CRITICAL(&lock);
    status.state = value;
    if (value != SD_LOGGING) accepting = false;
    portEXIT_CRITICAL(&lock);
}
void storage_gnss(const gnss_state *g) {
    observation_position p = {.valid = g->fix, .fix_us = g->fix_us,
        .latitude = g->latitude, .longitude = g->longitude, .altitude = g->altitude_m,
        .hdop = g->hdop, .satellites = g->satellites,
        .altitude_valid = g->altitude_valid, .hdop_valid = g->hdop_valid};
    memcpy(p.utc, g->utc, sizeof(p.utc));
    portENTER_CRITICAL(&lock);
    position = p;
    portEXIT_CRITICAL(&lock);
}
void storage_capture(const uint8_t bssid[6], uint8_t channel, int8_t rssi, int64_t now) {
    static const uint8_t zero[6];
    if ((bssid[0] & 1) || !memcmp(bssid, zero, 6)) return;
    observation o = {.received_us = now, .channel = channel, .rssi = rssi};
    memcpy(o.bssid, bssid, 6);
    /* No filesystem work in the Wi-Fi callback. Serialize send with eject to avoid
     * a late enqueue after the writer has drained and closed the session. */
    portENTER_CRITICAL(&lock);
    if (queue && accepting) {
        o.position = position;
        if (xQueueSend(queue, &o, 0) != pdTRUE) status.dropped++;
    } else if (status.state != SD_EJECTED && status.state != SD_EJECTING) status.dropped++;
    portEXIT_CRITICAL(&lock);
}
void storage_eject(void) {
    portENTER_CRITICAL(&lock);
    accepting = false;
    eject_requested = true;
    if (status.state == SD_LOGGING) status.state = SD_EJECTING;
    portEXIT_CRITICAL(&lock);
}
storage_status storage_get(void) {
    portENTER_CRITICAL(&lock);
    storage_status s = status;
    portEXIT_CRITICAL(&lock);
    s.queued = queue ? uxQueueMessagesWaiting(queue) : 0;
    return s;
}
static FILE *new_file(void) {
    char path[48], name[13];
    int fd = -1;
    for (unsigned i = 0; i < 32; i++) {
        snprintf(name, sizeof(name), "%08lX.CSV", (unsigned long)esp_random());
        snprintf(path, sizeof(path), LOG_DIR "/%s", name);
        fd = open(path, O_CREAT | O_EXCL | O_RDWR, 0600);
        if (fd >= 0 || errno != EEXIST) break;
    }
    if (fd < 0) return NULL;
    FILE *f = fdopen(fd, "w+");
    if (!f) { close(fd); return NULL; }
    const char header[] = OBS_HEADER;
    char check[sizeof(header)] = {0};
    bool ok = fwrite(header, 1, sizeof(header)-1, f) == sizeof(header)-1 &&
              fflush(f) == 0 && fsync(fd) == 0 && fseek(f, 0, SEEK_SET) == 0 &&
              fread(check, 1, sizeof(header)-1, f) == sizeof(header)-1 &&
              !memcmp(check, header, sizeof(header)-1) && fseek(f, 0, SEEK_END) == 0;
    if (!ok) { fclose(f); return NULL; }
    portENTER_CRITICAL(&lock);
    memcpy(status.filename, name, sizeof(name));
    portEXIT_CRITICAL(&lock);
    ESP_LOGI("storage", "Session %s header write/read verified", name);
    return f;
}
static bool space_available(void) {
    uint64_t total, free_bytes;
    if (esp_vfs_fat_info(ROOT, &total, &free_bytes) != ESP_OK) return false;
    portENTER_CRITICAL(&lock);
    status.free_mb = (uint32_t)(free_bytes / 1024 / 1024);
    portEXIT_CRITICAL(&lock);
    return free_bytes >= RESERVE_BYTES;
}
static void writer(void *arg) {
    (void)arg;
    sdmmc_card_t *card = NULL;
    FILE *file = NULL;
    uint32_t pending = 0, pending_no_fix = 0, bytes = 0;
    spi_bus_config_t bus = {.mosi_io_num = 14, .miso_io_num = 39, .sclk_io_num = 40,
        .quadwp_io_num = -1, .quadhd_io_num = -1, .max_transfer_sz = 4096};
    esp_err_t err = spi_bus_initialize(SPI3_HOST, &bus, SPI_DMA_CH_AUTO);
    if (err != ESP_OK) goto failed;
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SPI3_HOST;
    host.max_freq_khz = 10000;
    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.host_id = SPI3_HOST;
    slot.gpio_cs = 12;
    esp_vfs_fat_sdmmc_mount_config_t mount = {.format_if_mount_failed = false,
        .max_files = 2, .allocation_unit_size = 16384};
    err = esp_vfs_fat_sdspi_mount(ROOT, &host, &slot, &mount, &card);
    if (err != ESP_OK) goto failed;
    if (!space_available()) { set_state(SD_FULL); goto cleanup; }
    if (mkdir(LOG_DIR, 0700) != 0 && errno != EEXIST) goto failed;
    file = new_file();
    if (!file) goto failed;
    portENTER_CRITICAL(&lock);
    accepting = !eject_requested;
    status.state = eject_requested ? SD_EJECTING : SD_LOGGING;
    portEXIT_CRITICAL(&lock);
    int64_t next_sync = esp_timer_get_time() + 1000000;
    int64_t next_space = esp_timer_get_time() + 10000000;
    for (;;) {
        observation o;
        if (xQueueReceive(queue, &o, pdMS_TO_TICKS(100)) == pdTRUE) {
            char row[256];
            size_t n = observation_csv(&o, row, sizeof(row));
            pending++;
            if (!n || fwrite(row, 1, n, file) != n) goto failed;
            bytes += n;
            if (!observation_has_fix(&o)) pending_no_fix++;
        }
        portENTER_CRITICAL(&lock);
        bool eject = eject_requested;
        portEXIT_CRITICAL(&lock);
        bool drained = eject && uxQueueMessagesWaiting(queue) == 0;
        int64_t now = esp_timer_get_time();
        if (pending && (now >= next_sync || pending >= 64 || drained || bytes >= ROTATE_BYTES)) {
            if (fflush(file) != 0 || fsync(fileno(file)) != 0) goto failed;
            portENTER_CRITICAL(&lock);
            status.saved += pending;
            status.no_fix += pending_no_fix;
            portEXIT_CRITICAL(&lock);
            pending = pending_no_fix = 0;
            next_sync = now + 1000000;
        }
        if (drained) {
            if (fclose(file) != 0) { file = NULL; goto failed; }
            file = NULL;
            err = esp_vfs_fat_sdcard_unmount(ROOT, card);
            card = NULL;
            if (err != ESP_OK) goto failed;
            set_state(SD_EJECTED);
            ESP_LOGI("storage", "Flushed, closed and unmounted; safe to remove card");
            goto cleanup;
        }
        if (now >= next_space || bytes >= ROTATE_BYTES) {
            if (!space_available()) { set_state(SD_FULL); goto cleanup; }
            next_space = now + 10000000;
        }
        if (bytes >= ROTATE_BYTES) {
            if (fclose(file) != 0) { file = NULL; goto failed; }
            file = new_file();
            if (!file) goto failed;
            bytes = 0;
        }
    }
failed:
    ESP_LOGE("storage", "SD mount/write failed: %s errno=%d; no formatting attempted", esp_err_to_name(err), errno);
    set_state(SD_ERROR);
cleanup:
    /* Stop enqueueing before counting unsaved records. Existing files are retained. */
    portENTER_CRITICAL(&lock);
    accepting = false;
    portEXIT_CRITICAL(&lock);
    if (file) fclose(file);
    if (card) esp_vfs_fat_sdcard_unmount(ROOT, card);
    portENTER_CRITICAL(&lock);
    status.dropped += pending + uxQueueMessagesWaiting(queue);
    portEXIT_CRITICAL(&lock);
    xQueueReset(queue);
    vTaskDelete(NULL);
}
void storage_init(void) {
    queue = xQueueCreate(128, sizeof(observation));
    if (!queue || xTaskCreate(writer, "sd_writer", 6144, NULL, 2, NULL) != pdPASS)
        set_state(SD_ERROR);
}
