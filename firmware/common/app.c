#include "cluster.h"
#include "observations.h"
#include "delivery.h"
#include "config.h"
#include "driver/gpio.h"
#include "esp_mac.h"
#include "esp_now.h"
#if APP_MASTER
#include "esp_event.h"
#include "esp_netif.h"
#endif
#if !APP_MASTER
#include "esp_app_desc.h"
#include "esp_ota_ops.h"
#include "node_led.h"
#endif
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "mbedtls/md.h"
#if !APP_MASTER
#include "mbedtls/sha256.h"
#endif
#include "nvs_flash.h"
#include "nvs.h"
#include <limits.h>
#include <stdio.h>
#include <string.h>
#if APP_MASTER
#include "display.h"
#include "keyboard.h"
#include "solo_scan.h"
#endif
static app_config cfg;
static uint64_t boot;
static uint32_t tx_seq;
static QueueHandle_t rxq;
static portMUX_TYPE counter_lock = portMUX_INITIALIZER_UNLOCKED;
static uint32_t callback_drops;
static uint32_t beacons;
#if !APP_MASTER
static QueueHandle_t observations;
static uint8_t active_scan_channel;
static uint32_t dwell_unique;
static struct { uint8_t mac[6]; uint32_t at; bool pending; } recent[256];
static unsigned recent_next;
static void finish_observation(const uint8_t *mac, bool committed) {
    portENTER_CRITICAL(&counter_lock);
    for (unsigned i=0;i<256;++i) if (recent[i].pending && !memcmp(recent[i].mac,mac,6)) {
        recent[i].pending=false;
        if (committed) recent[i].at=(uint32_t)(esp_timer_get_time()/1000);
        else memset(recent[i].mac,0,6);
        break;
    }
    portEXIT_CRITICAL(&counter_lock);
}
typedef struct {
    bool active, sha_started, complete;
    esp_ota_handle_t handle;
    const esp_partition_t *partition;
    uint32_t size, written;
    uint8_t hash[32];
    int64_t last_us, reboot_at;
    mbedtls_sha256_context sha;
} node_ota_state;
static node_ota_state ota;
static bool ota_verify_pending;
static int64_t ota_verify_at;
static int64_t node_led_tx_until, node_led_error_until;
static bool node_led_ever_synced;

static void node_led_write(bool on) {
    static int last_level = -1;
    int level = on ? 0 : 1; /* Active low on the XIAO C5. */
    if (level != last_level && gpio_set_level(GPIO_NUM_27, level) == ESP_OK)
        last_level = level;
}
static void node_led_init(uint8_t node) {
    ESP_ERROR_CHECK(gpio_set_direction(GPIO_NUM_27, GPIO_MODE_OUTPUT));
    node_led_write(false);
    for (uint8_t i = 0; i < node; i++) {
        node_led_write(true);
        vTaskDelay(pdMS_TO_TICKS(100));
        node_led_write(false);
        vTaskDelay(pdMS_TO_TICKS(150));
    }
}
static void node_led_service(int64_t now, bool synced) {
    node_led_state state = ota.active || now < node_led_error_until ? NODE_LED_ERROR :
                           now < node_led_tx_until ? NODE_LED_TX :
                           synced ? NODE_LED_ONLINE :
                           node_led_ever_synced ? NODE_LED_LOST : NODE_LED_WAITING;
    node_led_write(node_led_pattern((uint32_t)(now / 1000), state));
}
#endif
#if APP_MASTER
static ap_table aps;
#endif
typedef struct {
    uint8_t mac[6], data[CL_MAX_FRAME];
    uint16_t len;
    int64_t received_us;
} rx_item;
#if APP_MASTER
static cl_peer_state peers[CL_NODES];
#endif
static uint64_t random64(void) {
    uint64_t v;
    do {
        esp_fill_random(&v, sizeof(v));
    } while (!v);
    return v;
}
static uint64_t next_persistent_boot(void) {
    nvs_handle_t h;
    uint64_t current = 0;
    if (nvs_open("durin", NVS_READWRITE, &h) == ESP_OK) {
        esp_err_t read = nvs_get_u64(h, "boot_id", &current);
        if ((read == ESP_OK || read == ESP_ERR_NVS_NOT_FOUND) && current != UINT64_MAX) {
            uint64_t next = current + 1;
            if (nvs_set_u64(h, "boot_id", next) == ESP_OK && nvs_commit(h) == ESP_OK) {
                nvs_close(h);
                return next;
            }
        }
        nvs_close(h);
    }
    return random64();
}
static uint32_t next_seq(void) {
    if (tx_seq == UINT32_MAX)
        esp_restart();
    return ++tx_seq;
}
static bool mac_tag(const uint8_t key[16], const uint8_t *d, size_t n, uint8_t out[16]) {
    uint8_t digest[32];
    const mbedtls_md_info_t *info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (!info || mbedtls_md_hmac(info, key, 16, d, n, digest) != 0)
        return false;
    memcpy(out, digest, 16);
    memset(digest, 0, sizeof(digest));
    return true;
}
#if !APP_MASTER
static void node_ota_reset(bool abort_write) {
    if (abort_write && ota.active)
        esp_ota_abort(ota.handle);
    if (ota.sha_started)
        mbedtls_sha256_free(&ota.sha);
    memset(&ota, 0, sizeof(ota));
}
static uint8_t node_ota_begin(const cl_msg *m, uint32_t *next) {
    if (!m || m->length != CL_OTA_META)
        return CL_OTA_ERR_REQUEST;
    uint32_t size = cl_get32(m->payload);
    if (ota.active && size == ota.size && !memcmp(m->payload + 4, ota.hash, sizeof(ota.hash))) {
        ota.last_us = esp_timer_get_time();
        *next = ota.written;
        return CL_OTA_READY;
    }
    node_ota_reset(true);
    const esp_partition_t *partition = esp_ota_get_next_update_partition(NULL);
    if (size < 4096 || !partition || size > partition->size)
        return partition ? CL_OTA_ERR_REQUEST : CL_OTA_ERR_PARTITION;
    esp_ota_handle_t handle;
    if (esp_ota_begin(partition, size, &handle) != ESP_OK)
        return CL_OTA_ERR_PARTITION;
    ota.active = true;
    ota.handle = handle;
    ota.partition = partition;
    ota.size = size;
    memcpy(ota.hash, m->payload + 4, sizeof(ota.hash));
    mbedtls_sha256_init(&ota.sha);
    ota.sha_started = true;
    if (mbedtls_sha256_starts(&ota.sha, 0) != 0) {
        node_ota_reset(true);
        return CL_OTA_ERR_WRITE;
    }
    ota.last_us = esp_timer_get_time();
    *next = 0;
    return CL_OTA_READY;
}
static uint8_t node_ota_data(const cl_msg *m, uint32_t *next) {
    if (!m || !ota.active || m->length <= 4)
        return CL_OTA_ERR_REQUEST;
    uint32_t offset = cl_get32(m->payload);
    uint32_t bytes = m->length - 4;
    ota.last_us = esp_timer_get_time();
    if (offset < ota.written && offset + bytes <= ota.written) {
        *next = ota.written;
        return CL_OTA_READY;
    }
    if (offset != ota.written || bytes > CL_OTA_CHUNK || bytes > ota.size - ota.written) {
        *next = ota.written;
        return CL_OTA_ERR_OFFSET;
    }
    if (esp_ota_write(ota.handle, m->payload + 4, bytes) != ESP_OK ||
        mbedtls_sha256_update(&ota.sha, m->payload + 4, bytes) != 0) {
        node_ota_reset(true);
        return CL_OTA_ERR_WRITE;
    }
    ota.written += bytes;
    *next = ota.written;
    return CL_OTA_READY;
}
static uint8_t node_ota_end(const cl_msg *m, uint32_t *next) {
    if (!m || m->length != CL_OTA_META) return CL_OTA_ERR_REQUEST;
    if (ota.complete) {
        *next = ota.size;
        return cl_get32(m->payload) == ota.size &&
               !memcmp(m->payload + 4, ota.hash, sizeof(ota.hash))
                   ? CL_OTA_COMPLETE : CL_OTA_ERR_REQUEST;
    }
    if (!ota.active ||
        cl_get32(m->payload) != ota.size || memcmp(m->payload + 4, ota.hash, sizeof(ota.hash)) ||
        ota.written != ota.size) {
        *next = ota.written;
        return CL_OTA_ERR_REQUEST;
    }
    uint8_t digest[32];
    if (mbedtls_sha256_finish(&ota.sha, digest) != 0 || memcmp(digest, ota.hash, sizeof(digest))) {
        memset(digest, 0, sizeof(digest));
        node_ota_reset(true);
        return CL_OTA_ERR_HASH;
    }
    memset(digest, 0, sizeof(digest));
    mbedtls_sha256_free(&ota.sha);
    ota.sha_started = false;
    esp_ota_handle_t handle = ota.handle;
    const esp_partition_t *partition = ota.partition;
    uint32_t size = ota.size;
    ota.active = false;
    if (esp_ota_end(handle) != ESP_OK || esp_ota_set_boot_partition(partition) != ESP_OK) {
        node_ota_reset(false);
        return CL_OTA_ERR_IMAGE;
    }
    ota.handle = 0;
    ota.partition = NULL;
    ota.complete = true;
    ota.reboot_at = esp_timer_get_time() + 750000;
    *next = size;
    return CL_OTA_COMPLETE;
}
#endif
static void receive(const esp_now_recv_info_t *info, const uint8_t *d, int len) {
    if (!info || !d || len < CL_HEADER + CL_TAG || len > CL_MAX_FRAME)
        return;
    rx_item item = {.len = (uint16_t)len, .received_us = esp_timer_get_time()};
    memcpy(item.mac, info->src_addr, 6);
    memcpy(item.data, d, len);
    if (xQueueSend(rxq, &item, 0) != pdTRUE) {
        portENTER_CRITICAL(&counter_lock);
        callback_drops++;
        portEXIT_CRITICAL(&counter_lock);
    }
}
static esp_err_t send_msg(unsigned i, cl_msg *m) {
    uint8_t out[CL_MAX_FRAME];
    m->node = cfg.peers[i].node;
    m->cluster = cfg.cluster;
    m->boot = boot;
    if (!m->seq)
        m->seq = next_seq();
    size_t n = cl_encode(m, cfg.peers[i].lmk, mac_tag, out);
    return n ? esp_now_send(cfg.peers[i].mac, out, n) : ESP_ERR_INVALID_ARG;
}
#if !APP_MASTER
static esp_err_t send_boot_report(const cl_msg *request, bool image_valid) {
    const esp_app_desc_t *app = esp_app_get_description();
    cl_msg report = {.type = CL_OTA_STATUS, .session = request->session,
                     .ack = request->seq, .length = CL_BOOT_REPORT_BYTES};
    report.payload[0] = image_valid ? CL_BOOT_VALID : CL_BOOT_UNVERIFIED;
    memcpy(report.payload + 1, app->app_elf_sha256, 32);
    if (request->ack & CL_CAP_BOOT_INFO) {
        cl_boot_info info = {.uptime_s = (uint32_t)(esp_timer_get_time() / 1000000),
                             .reset_reason = (uint8_t)esp_reset_reason()};
        memcpy(info.version, app->version, sizeof(info.version));
        info.free_heap = esp_get_free_heap_size();
        info.min_heap = esp_get_minimum_free_heap_size();
        if (!cl_write_boot_info(&report, &info))
            return ESP_ERR_INVALID_ARG;
    }
    return send_msg(0, &report);
}
#endif
static void home(void) {
#if !APP_MASTER
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous(false));
    ESP_ERROR_CHECK(esp_wifi_set_band_mode(WIFI_BAND_MODE_2G_ONLY));
#endif
    ESP_ERROR_CHECK(esp_wifi_set_channel(CL_HOME, WIFI_SECOND_CHAN_NONE));
}
static void wifi_init(void) {
#if APP_MASTER
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
#endif
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    /* Canadian passive scan plan. No AP connection or active scan. */
    ESP_ERROR_CHECK(esp_wifi_set_country_code("CA", false));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
    home();
    if (cfg.count) {
        ESP_ERROR_CHECK(esp_now_init());
        ESP_ERROR_CHECK(esp_now_set_pmk(cfg.pmk));
        for (unsigned i = 0; i < cfg.count; i++) {
            esp_now_peer_info_t p = {.channel = CL_HOME, .ifidx = WIFI_IF_STA, .encrypt = true};
            memcpy(p.peer_addr, cfg.peers[i].mac, 6);
            memcpy(p.lmk, cfg.peers[i].lmk, 16);
            ESP_ERROR_CHECK(esp_now_add_peer(&p));
        }
        ESP_ERROR_CHECK(esp_now_register_recv_cb(receive));
    }
}
static void capture(void *buf, wifi_promiscuous_pkt_type_t type) {
    if (!buf || type != WIFI_PKT_MGMT)
        return;
    const wifi_promiscuous_pkt_t *p = buf;
    /* AP management metadata only; no data-frame payload capture. */
    if (p->rx_ctrl.sig_len < 36) return;
    uint8_t subtype = p->payload[0] & 0xfc;
    if (subtype != 0x80 && subtype != 0x50) return;
    portENTER_CRITICAL(&counter_lock);
    if (beacons < UINT32_MAX)
        beacons++;
#if APP_MASTER
    solo_observe(&aps, p->payload + 16);
#endif
    portEXIT_CRITICAL(&counter_lock);
#if APP_MASTER
    storage_capture(p->payload + 16, p->rx_ctrl.channel, p->rx_ctrl.rssi, esp_timer_get_time());
#else
    cl_observation o = {.channel = p->rx_ctrl.channel, .rssi = p->rx_ctrl.rssi,
        .seen_ms = (uint32_t)(esp_timer_get_time() / 1000)};
    /* sig_len includes the four-byte FCS. */
    if (p->rx_ctrl.sig_len < 40 ||
        !cl_obs_ap(p->payload, p->rx_ctrl.sig_len - 4, &o)) return;
    portENTER_CRITICAL(&counter_lock);
    for (unsigned i=0;i<256;++i) {
        if (!memcmp(recent[i].mac,o.bssid,6) &&
            (recent[i].pending || o.seen_ms-recent[i].at<10000)) {
            portEXIT_CRITICAL(&counter_lock);
            return;
        }
    }
    // The queue and the pending window together hold at most 129 entries.
    while (recent[recent_next].pending) recent_next=(recent_next+1)%256;
    memcpy(recent[recent_next].mac,o.bssid,6);
    recent[recent_next].pending=true;
    recent_next=(recent_next+1)%256;
    portEXIT_CRITICAL(&counter_lock);
    if (xQueueSend(observations, &o, 0) == pdTRUE) {
        if (o.channel > 14) {
            portENTER_CRITICAL(&counter_lock);
            if (dwell_unique < UINT32_MAX) dwell_unique++;
            portEXIT_CRITICAL(&counter_lock);
        }
    } else {
        finish_observation(o.bssid,false);
        portENTER_CRITICAL(&counter_lock); callback_drops++; portEXIT_CRITICAL(&counter_lock);
    }
#endif
}
static void scan_channel(uint8_t channel) {
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous(false));
#if !APP_MASTER
    ESP_ERROR_CHECK(
        esp_wifi_set_band_mode(channel > 14 ? WIFI_BAND_MODE_5G_ONLY : WIFI_BAND_MODE_2G_ONLY));
#endif
    ESP_ERROR_CHECK(esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE));
#if !APP_MASTER
    active_scan_channel = channel;
#endif
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous(true));
}
#if !APP_MASTER
static uint8_t adaptive_5g_channel(uint32_t key) {
    static uint8_t hot_channel = 36;
    static uint32_t hot_score;
    static uint32_t sweep_step;
    uint32_t unique;
    portENTER_CRITICAL(&counter_lock);
    unique = dwell_unique;
    dwell_unique = 0;
    portEXIT_CRITICAL(&counter_lock);
    if (active_scan_channel > 14 && unique && unique >= hot_score) {
        hot_channel = active_scan_channel;
        hot_score = unique;
    } else if (hot_score) {
        hot_score--;
    }
    if (hot_score && key % 8 == 7) return hot_channel;
    return cl_scan_channel(CL_NODES, sweep_step++);
}
#endif
static int peer_index(const uint8_t *mac) {
    for (unsigned i = 0; i < cfg.count; i++)
        if (!memcmp(mac, cfg.peers[i].mac, 6))
            return (int)i;
    return -1;
}
void app_main(void) {
    /* Never erase NVS automatically on errors: provisioned keys must not disappear silently. */
    ESP_ERROR_CHECK(nvs_flash_init());
#if APP_MASTER
    const gpio_num_t setup_button = GPIO_NUM_0;
    ESP_ERROR_CHECK(gpio_set_direction(GPIO_NUM_5, GPIO_MODE_OUTPUT));
    ESP_ERROR_CHECK(gpio_set_level(GPIO_NUM_5, 1));
    ESP_ERROR_CHECK(gpio_set_direction(GPIO_NUM_3, GPIO_MODE_OUTPUT));
    ESP_ERROR_CHECK(gpio_set_level(GPIO_NUM_3, 0));
#else
    const gpio_num_t setup_button = GPIO_NUM_28; /* Seeed XIAO ESP32-C5 BOOT pin map. */
#endif
    ESP_ERROR_CHECK(gpio_set_direction(setup_button, GPIO_MODE_INPUT));
    ESP_ERROR_CHECK(gpio_set_pull_mode(setup_button, GPIO_PULLUP_ONLY));
    uint8_t own_mac[6];
    ESP_ERROR_CHECK(esp_read_mac(own_mac, ESP_MAC_WIFI_STA));
    printf("Phase-0 %s %s; MAC %02x%02x%02x%02x%02x%02x (local USB provisioning only)\n",
           APP_MASTER ? "master" : "C5 node", esp_get_idf_version(), own_mac[0], own_mac[1],
           own_mac[2], own_mac[3], own_mac[4], own_mac[5]);
#if APP_MASTER
    display_init();
    if (!config_load(&cfg)) {
        memset(&cfg, 0, sizeof(cfg));
        cfg.version = 1;
        puts("No cluster configuration; starting standalone passive scanner.");
    }
    ui_state ui = {0}; /* Standalone first; C explicitly activates provisioned peers. */
    bool keys_ready = keyboard_init();
    gnss_init();
    display_data screen = {.ui = ui, .channel = 1,
                           .configured_nodes = cfg.count, .keyboard = keys_ready};
    display_status(&screen);
#else
    if (!config_load(&cfg))
        config_console();
    node_led_init(cfg.node); /* One to four startup flashes identify the node. */
#endif
    puts("Press BOOT/G0 during the next 2 seconds for trusted USB lab setup.");
    for (unsigned wait = 0; wait < 200; wait++) {
        if (!gpio_get_level(setup_button))
            config_console();
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    rxq = xQueueCreate(16, sizeof(rx_item));
    configASSERT(rxq);
    #if !APP_MASTER
    observations = xQueueCreate(128, sizeof(cl_observation));
    configASSERT(observations);
    #endif
    wifi_init();
#if !APP_MASTER
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t image_state;
    bool image_valid = running && running->subtype == ESP_PARTITION_SUBTYPE_APP_FACTORY;
    if (running && !image_valid && esp_ota_get_state_partition(running, &image_state) == ESP_OK) {
        image_valid = image_state == ESP_OTA_IMG_VALID;
        ota_verify_pending = image_state == ESP_OTA_IMG_PENDING_VERIFY;
    }
    if (ota_verify_pending) {
        ota_verify_at = esp_timer_get_time() + 10000000;
        puts("OTA image pending ten-second boot validation");
    }
#endif
    boot = next_persistent_boot();
#if APP_MASTER
    storage_init();
#endif
    wifi_promiscuous_filter_t filter = {.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT};
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous_filter(&filter));
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous_rx_cb(capture));
#if APP_MASTER
    solo_sweep sweep = {0};
    uint32_t active_channel = CL_HOME;
    int64_t next_screen = 0;
    int64_t next_keys = 0, elapsed_us = 0, last_tick = esp_timer_get_time();
#else
    uint64_t challenge = 0, session = 0, master_boot = 0;
    uint32_t sync_seq = 0, sync_epoch = 0, last_hello_epoch = UINT32_MAX,
             channel_step = UINT32_MAX, pending_attempts = 0, retries = 0;
    uint8_t active_2g_mask = CL_2G_NODE_MASK;
    int64_t epoch_start = 0, last_sync = 0, hello_due = 0, next_report = 0;
    cl_msg pending = {0};
    int64_t resume_send_us = 0;
    bool pending_valid = false, synced = false, health_hello = false;
    uint32_t acked = 0, send_errors = 0, discarded = 0, dropped_no_position = 0;
#endif
    int64_t next_log = 0;
    uint32_t rejected = 0;
#if APP_MASTER
    uint32_t accepted = 0, duplicates = 0;
#endif
    for (;;) {
        int64_t now = esp_timer_get_time();
#if !APP_MASTER
        if (ota_verify_pending && now >= ota_verify_at) {
            ESP_ERROR_CHECK(esp_ota_mark_app_valid_cancel_rollback());
            ota_verify_pending = false;
            image_valid = true;
            puts("OTA image validated after stable boot");
        }
#endif
#if APP_MASTER
        gnss_poll(now);
        storage_gnss(gnss_get());
        if (ui.state == UI_RUNNING) elapsed_us += now - last_tick;
        last_tick = now;
        if (now >= next_keys) {
            next_keys = now + 20000;
            ui_state before = ui;
            /* Drain at most one hardware FIFO capacity; held keys never auto-repeat actions. */
            for (unsigned k = 0; k < 10; k++) {
                int key = keyboard_poll();
                if (key < 0) break;
                if (key) {
                    if (key == 'e' && ui.page == 3) storage_eject();
                    ui_press(&ui, key, cfg.count != 0);
                    next_screen = 0;
                    printf("ui page=%u state=%u mode=%s\n", ui.page + 1, ui.state,
                           ui.cluster ? "cluster" : "solo");
                }
            }
            if (before.cluster != ui.cluster || before.state != ui.state) {
                ESP_ERROR_CHECK(esp_wifi_set_promiscuous(false));
                memset(peers, 0, sizeof(peers));
                xQueueReset(rxq);
                sweep = (solo_sweep){0};
                home();
                active_channel = CL_HOME;
                if (ui.cluster && ui.state == UI_RUNNING)
                    ESP_ERROR_CHECK(esp_wifi_set_promiscuous(true));
            }
        }
#endif
        rx_item rx;
        /* Bound worker service so a flood cannot monopolize scheduling. */
        for (unsigned work = 0; work < 8 && xQueueReceive(rxq, &rx, 0) == pdTRUE; work++) {
#if APP_MASTER
            /* No sync/ACK while paused or solo. Nodes stop their scan on sync expiry (4 s). */
            if (!ui.cluster || ui.state != UI_RUNNING) continue;
#endif
            int i = peer_index(rx.mac);
            cl_msg m;
            if (i < 0 || !cl_decode(rx.data, rx.len, cfg.peers[i].lmk, mac_tag, &m) ||
                m.cluster != cfg.cluster || m.node != cfg.peers[i].node) {
                rejected++;
                continue;
            }
#if APP_MASTER
            cl_peer_state *p = &peers[i];
            if (m.type == CL_HELLO &&
                (m.length == CL_HELLO_BASE_BYTES || m.length == CL_HELLO_HEALTH_BYTES) &&
                m.session == 0) {
                if (!cl_peer_hello(p, &m, random64())) {
                    rejected++;
                    continue;
                }
                p->last_us = now;
                int64_t sent = esp_timer_get_time();
                cl_msg reply = {.type = CL_SYNC,
                                .session = p->session,
                                .epoch = (uint32_t)(sent / 2000000),
                                .time_us = (uint64_t)sent,
                                .length = 16};
                uint8_t active_2g_mask = 0;
                for (unsigned peer = 0; peer < cfg.count; peer++)
                    if (cfg.peers[peer].node <= 3 && peers[peer].last_us &&
                        sent - peers[peer].last_us < 6000000)
                        active_2g_mask |= (uint8_t)(1u << (cfg.peers[peer].node - 1));
                /* The SYNC ack field was previously unused, so legacy nodes safely ignore this. */
                reply.ack = CL_SYNC_CAP_HEALTH | active_2g_mask;
                cl_put64(reply.payload, p->boot);
                cl_put64(reply.payload + 8, p->challenge);
                if (send_msg((unsigned)i, &reply) != ESP_OK)
                    rejected++;
            } else if (m.type == CL_BATCH && m.length == 16 && m.boot == p->boot &&
                       m.session == p->session && p->session) {
                /* Diagnostic receipt only. A later storage component must own PERSISTED ACK. */
                unsigned result = cl_peer_batch(p, &m);
                if (result == 1)
                    accepted++;
                else if (result == 2)
                    duplicates++;
                else {
                    rejected++;
                    continue;
                }
                p->last_us = now;
                cl_msg reply = {.type = CL_ACK, .session = p->session, .ack = m.seq, .length = 1};
                reply.payload[0] = 0; /* RECEIVED_VOLATILE */
                if (send_msg((unsigned)i, &reply) != ESP_OK)
                    rejected++;
            } else
                rejected++;
#else
            if (cl_sync_matches(&m, boot, challenge, master_boot, sync_seq)) {
                challenge = 0;
                if ((m.ack & CL_CAP_BOOT_REPORT) && send_boot_report(&m, image_valid) != ESP_OK)
                    send_errors++;
                /* A one-shot inventory request must neither start nor refresh a session.
                 * Keep pending writes and any in-progress OTA transfer untouched. */
                if (m.ack & CL_SYNC_INFO_ONLY)
                    continue;
                if (m.session != session) {
                    if (pending_valid) pending.session = m.session;
                    resume_send_us = 0;
                    pending_attempts = 0;
                }
                session = m.session;
                master_boot = m.boot;
                sync_seq = m.seq;
                sync_epoch = m.epoch;
                /* One-way estimate only: RF/queue delay uncertainty is bench-measured later. */
                epoch_start = rx.received_us - (int64_t)(m.time_us % 2000000);
                last_sync = rx.received_us;
                synced = true;
                node_led_ever_synced = true;
                health_hello = (m.ack & CL_SYNC_CAP_HEALTH) != 0;
                active_2g_mask = (m.ack & CL_2G_NODE_MASK) ?
                    (uint8_t)(m.ack & CL_2G_NODE_MASK) : CL_2G_NODE_MASK;
            } else if ((m.type == CL_OTA_BEGIN || m.type == CL_OTA_DATA ||
                        m.type == CL_OTA_END) &&
                       m.boot == master_boot && m.session == session && session) {
                uint32_t next = 0;
                uint8_t result = m.type == CL_OTA_BEGIN ? node_ota_begin(&m, &next) :
                    m.type == CL_OTA_DATA ? node_ota_data(&m, &next) : node_ota_end(&m, &next);
                cl_msg reply = {.type = CL_OTA_STATUS, .session = session,
                                .ack = m.seq, .length = 5};
                reply.payload[0] = result;
                cl_put32(reply.payload + 1, next);
                if (send_msg(0, &reply) != ESP_OK) {
                    send_errors++;
                    node_led_error_until = now + 3000000;
                }
                /* Avoid a blocking console line for each 172-byte DATA packet. */
                if (m.type != CL_OTA_DATA || result != CL_OTA_READY ||
                    (next & 0xffffu) < CL_OTA_CHUNK)
                    printf("node=%u ota status=%u next=%lu\n", cfg.node, result,
                           (unsigned long)next);
            } else if (m.type == CL_ACK && cl_delivery_ack(m.payload,m.length) &&
                       m.boot == master_boot && m.session == session && pending_valid &&
                       m.ack == pending.seq) {
                uint8_t outcome = m.payload[1];
                if (outcome == CL_NO_POSITION) {
                    uint32_t seen_ms = cl_get32(pending.payload + 2 + 42);
                    if (cl_position_expired((uint32_t)(now / 1000), seen_ms)) {
                        finish_observation(pending.payload + 2, false);
                        pending_valid = false;
                        pending_attempts = 0;
                        resume_send_us = 0;
                        dropped_no_position++;
                        discarded++;
                        continue;
                    }
                }
                if (cl_terminal(outcome)) {
                    finish_observation(pending.payload+2,true);
                    pending_valid = false;
                    pending_attempts = 0;
                    resume_send_us = 0;
                    acked++;
                } else {
                    resume_send_us = now + 1000LL * cl_retry_delay_ms(outcome);
                }
            } else
                rejected++;
#endif
        }
        now = esp_timer_get_time();
#if APP_MASTER
        if (!ui.cluster && ui.state == UI_RUNNING) {
            if (solo_advance(&sweep, now)) {
                scan_channel(sweep.channel);
                active_channel = sweep.channel;
                /* Dwell starts only after the radio has actually changed channels. */
                sweep.next_us = esp_timer_get_time() + SOLO_DWELL_US;
                next_screen = 0;
            }
        }
#endif
#if !APP_MASTER
        if (ota.reboot_at && now >= ota.reboot_at)
            esp_restart();
        if (ota.active && now - ota.last_us > 30000000) {
            puts("OTA transfer timed out; keeping current firmware");
            node_ota_reset(true);
        }
        if (synced && !ota.active && now - last_sync > 4000000) {
            synced = false;
            health_hello = false;
            home();
            channel_step = UINT32_MAX;
        }
        uint32_t offset = synced ? (uint32_t)((now - epoch_start) / 1000) % CL_EPOCH_MS : 0;
        uint32_t epoch = synced ? sync_epoch + (uint32_t)((now - epoch_start) / 2000000) : 0;
        bool hello_window =
            synced && offset >= 15u * (cfg.node - 1) && offset < 15u * (cfg.node - 1) + 12;
        if ((!synced && now >= hello_due) || (hello_window && epoch != last_hello_epoch)) {
            home();
            challenge = random64();
            cl_msg hello = {.type = CL_HELLO, .ack = CL_CAP_BOOT_REPORT | CL_CAP_BOOT_INFO,
                            .length = health_hello ? CL_HELLO_HEALTH_BYTES : CL_HELLO_BASE_BYTES};
            uint32_t health_beacons, health_drops;
            portENTER_CRITICAL(&counter_lock);
            health_beacons = beacons;
            health_drops = callback_drops;
            portEXIT_CRITICAL(&counter_lock);
            cl_put64(hello.payload, challenge);
            if (health_hello) {
                cl_put32(hello.payload + 8, health_beacons);
                cl_put32(hello.payload + 12, health_drops);
                cl_put32(hello.payload + 16, send_errors);
                cl_put32(hello.payload + 20, discarded);
                cl_put32(hello.payload + 24, retries);
            }
            if (send_msg(0, &hello) != ESP_OK) {
                send_errors++;
                node_led_error_until = now + 3000000;
            }
            hello_due = now + 2000000 + (esp_random() % 100000);
            last_hello_epoch = epoch;
        }
        if (synced && !ota.active) {
            if (offset >= 100 && offset < 1300) {
                uint32_t step = (offset - 100) / 200;
                uint32_t key = epoch * 6 + step;
                if (key != channel_step) {
                    uint8_t channel = cfg.node == CL_NODES
                        ? adaptive_5g_channel(key)
                        : cl_scan_channel_mask(cfg.node, key, active_2g_mask);
                    scan_channel(channel);
                    channel_step = key;
                }
            } else if (channel_step != UINT32_MAX) {
                home();
                channel_step = UINT32_MAX;
            }
            /* BLE interval is reserved but idle in this first slice; coexistence is a later bench
             * probe. */
            if (cl_own_slot(offset, cfg.node - 1) && now >= next_report) {
                home();
                next_report = now + 20000;
                if (!pending_valid) {
                    cl_observation items[CL_OBS_MAX], o;
                    unsigned count = 0;
                    for (unsigned work = 0; work < 32 && count < 1 &&
                         xQueueReceive(observations, &o, 0) == pdTRUE; work++) {
                        uint32_t age = (uint32_t)(now / 1000) - o.seen_ms;
                        if (age > CL_OBS_MAX_AGE_MS) { finish_observation(o.bssid,false); discarded++; continue; }
                        /* Convert local capture time to the master's SYNC timebase. */
                        int64_t captured = now - (int64_t)age * 1000;
                        o.seen_ms = (uint32_t)((int64_t)sync_epoch * 2000 +
                                               (captured - epoch_start) / 1000);
                        items[count++] = o;
                    }
                    if (count) {
                        pending = (cl_msg){.type = CL_BATCH, .seq = next_seq(),
                            .session = session, .epoch = epoch, .time_us = (uint64_t)now};
                        pending.length = (uint16_t)cl_obs_encode(pending.payload, items, count);
                        pending_valid = pending.length != 0;
                        pending.payload[0] = CL_DELIVERY_VERSION;
                        pending_attempts = 0;
                    }
                }
                if (pending_valid && now >= resume_send_us) {
                    if (pending_attempts++) retries++;
                    if (send_msg(0, &pending) != ESP_OK) {
                        send_errors++;
                        node_led_error_until = now + 3000000;
                    } else {
                        node_led_tx_until = now + 80000;
                    }
                }
            }
        }
#endif
#if APP_MASTER
        if (now >= next_screen) {
            next_screen = now + 250000;
#else
        if (now >= next_log) {
            next_log = now + 2000000;
#endif
            uint32_t drops;
            portENTER_CRITICAL(&counter_lock);
            drops = callback_drops;
            portEXIT_CRITICAL(&counter_lock);
#if APP_MASTER
            uint32_t online = 0;
            uint32_t local_beacons, local_aps;
            bool ap_limit;
            portENTER_CRITICAL(&counter_lock);
            local_beacons = beacons;
            local_aps = aps.count;
            ap_limit = aps.overflow;
            portEXIT_CRITICAL(&counter_lock);
            for (unsigned i = 0; i < cfg.count; i++)
                if (peers[i].last_us && now - peers[i].last_us < 6000000)
                    online++;
            if (now >= next_log) {
            next_log = now + 2000000;
            printf("master mode=%s state=%u ap_limit=%u channel=%lu unique_aps=%lu local_beacons=%lu nodes=%lu/%u "
                   "volatile_batches=%lu duplicates=%lu rejected=%lu queue_drops=%lu heap=%lu\n",
                   ui.cluster ? "cluster" : "solo", ui.state, ap_limit, (unsigned long)active_channel,
                   (unsigned long)local_aps, (unsigned long)local_beacons, (unsigned long)online,
                   cfg.count,
                   (unsigned long)accepted, (unsigned long)duplicates, (unsigned long)rejected,
                   (unsigned long)drops, (unsigned long)esp_get_free_heap_size());
            const gnss_state *gps = gnss_get();
            printf("gnss uart=%u bytes=%lu nmea=%lu bad=%lu fix=%u sats=%u\n",
                   gps->ready, (unsigned long)gps->bytes, (unsigned long)gps->sentences,
                   (unsigned long)gps->bad, gnss_fresh(gps, now), gps->satellites);
            storage_status sd = storage_get();
            printf("sd state=%u saved=%lu queued=%lu dropped=%lu no_fix=%lu free_mb=%lu file=%s\n",
                   sd.state, (unsigned long)sd.saved, (unsigned long)sd.queued,
                   (unsigned long)sd.dropped, (unsigned long)sd.no_fix,
                   (unsigned long)sd.free_mb, sd.filename);
            }
            screen = (display_data){.ui = ui, .aps = local_aps, .channel = active_channel,
                .nodes = online, .configured_nodes = cfg.count, .batches = accepted,
                .errors = rejected + drops, .seconds = (uint32_t)(elapsed_us / 1000000),
                .heap_kb = esp_get_free_heap_size() / 1024, .keyboard = keyboard_ready(),
                .ap_limit = ap_limit, .gps = *gnss_get(), .now_us = now, .sd = storage_get()};
            for (unsigned i = 0; i < cfg.count && i < 4; i++) {
                screen.node_ids[i] = cfg.peers[i].node;
                screen.node_online[i] = peers[i].last_us && now - peers[i].last_us < 6000000;
            }
            display_status(&screen);
#else
            printf("node=%u sync=%d pending=%d acked=%lu rejects=%lu send_errors=%lu "
                   "queue_drops=%lu discarded=%lu dropped_no_position=%lu heap=%lu\n",
                   cfg.node, synced, pending_valid, (unsigned long)acked, (unsigned long)rejected,
                   (unsigned long)send_errors, (unsigned long)drops, (unsigned long)discarded,
                   (unsigned long)dropped_no_position,
                   (unsigned long)esp_get_free_heap_size());
#endif
        }
#if !APP_MASTER
        node_led_service(now, synced);
#endif
        vTaskDelay(pdMS_TO_TICKS(2));
    }
}
