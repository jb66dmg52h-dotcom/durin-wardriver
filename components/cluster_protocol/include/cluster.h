#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define CL_MAX_FRAME 240
#define CL_HEADER 48
#define CL_TAG 16
#define CL_MAX_PAYLOAD (CL_MAX_FRAME - CL_HEADER - CL_TAG)
#define CL_OTA_META 36
#define CL_OTA_CHUNK (CL_MAX_PAYLOAD - 4)
#define CL_NODES 4
#define CL_MAX_NODE_ID 7
#define CL_EPOCH_MS 2000
#define CL_HOME 6
#define CL_2G_NODE_MASK 0x07
#define CL_HELLO_BASE_BYTES 8
#define CL_HELLO_HEALTH_BYTES 28
#define CL_SYNC_CAP_HEALTH 0x80000000u
/* HELLO advertises support. SYNC requests one boot report from this peer.
 * CL_OTA_STATUS still uses 5 bytes for transfers. Reports echo the SYNC seq. */
#define CL_CAP_BOOT_REPORT 0x40000000u
#define CL_CAP_BOOT_INFO 0x20000000u
/* SYNC only. Requires both boot capabilities and never starts a session. */
#define CL_SYNC_INFO_ONLY 0x10000000u
#define CL_BOOT_REPORT_BYTES 33
#define CL_BOOT_INFO_BYTES 78
#define CL_BOOT_VALID 1
#define CL_BOOT_UNVERIFIED 0
/* Wire integers are little endian. No packed structs or native struct copies. */
enum cl_type {
    CL_HELLO = 1,
    CL_SYNC = 2,
    CL_BATCH = 3,
    CL_ACK = 4,
    CL_OTA_BEGIN = 5,
    CL_OTA_DATA = 6,
    CL_OTA_END = 7,
    CL_OTA_STATUS = 8
};
enum cl_ota_status {
    CL_OTA_READY = 0,
    CL_OTA_COMPLETE = 1,
    CL_OTA_ERR_REQUEST = 128,
    CL_OTA_ERR_PARTITION = 129,
    CL_OTA_ERR_WRITE = 130,
    CL_OTA_ERR_OFFSET = 131,
    CL_OTA_ERR_HASH = 132,
    CL_OTA_ERR_IMAGE = 133
};
typedef struct {
    uint8_t type, node;
    uint32_t cluster, seq, ack, epoch;
    uint64_t boot, session, time_us;
    uint16_t length;
    uint8_t payload[CL_MAX_PAYLOAD];
} cl_msg;
typedef bool (*cl_mac_fn)(const uint8_t key[16], const uint8_t *data, size_t len, uint8_t tag[16]);
size_t cl_encode(const cl_msg *m, const uint8_t key[16], cl_mac_fn mac, uint8_t out[CL_MAX_FRAME]);
bool cl_decode(const uint8_t *data, size_t len, const uint8_t key[16], cl_mac_fn mac, cl_msg *out);
void cl_put32(uint8_t *p, uint32_t v);
uint32_t cl_get32(const uint8_t *p);
void cl_put64(uint8_t *p, uint64_t v);
uint64_t cl_get64(const uint8_t *p);
/* Strict monotonic order. A new random boot/session resets this state only via HELLO/SYNC. */
bool cl_new_seq(uint32_t seq, uint32_t last);
enum cl_window {
    CL_SYNC_WINDOW,
    CL_WIFI_WINDOW,
    CL_GUARD_WINDOW,
    CL_REPORT_WINDOW
};
enum cl_window cl_window_at(uint32_t offset);
bool cl_own_slot(uint32_t offset, uint8_t slot);
/* Keep master-side Wi-Fi work inside the node scan window with time to return home. */
bool cl_master_scan_fits(uint32_t offset, uint32_t dwell_ms, uint32_t return_guard_ms);
/* Nodes 1-3 sweep Canadian 2.4 GHz channels; node 4 sweeps Canadian 5 GHz channels. */
uint8_t cl_scan_channel(uint8_t node, uint32_t scan_step);
/* Active-mask scheduling keeps 2.4 GHz scanners on different channels, revisits 1/6/11 three
 * times as often, and still makes every active node cover all channels over a 17-dwell cycle. */
uint8_t cl_scan_channel_mask(uint8_t node, uint32_t scan_step, uint8_t active_2g_mask);
typedef struct {
    uint32_t beacons, queue_drops, send_errors, discarded, retries;
} cl_node_health;
bool cl_hello_health(const cl_msg *m, cl_node_health *out);
/* Optional extension to the unchanged boot report. Version is NUL-padded ASCII,
 * followed by three little-endian counters and the ESP reset reason byte. */
typedef struct {
    char version[32];
    uint32_t uptime_s, free_heap, min_heap;
    uint8_t reset_reason;
} cl_boot_info;
bool cl_write_boot_info(cl_msg *report, const cl_boot_info *info);
bool cl_read_boot_info(const cl_msg *report, cl_boot_info *out);
typedef struct {
    uint64_t boot, session, challenge;
    uint32_t hello_seq, batch_seq;
    int64_t last_us;
} cl_peer_state;
bool cl_peer_hello(cl_peer_state *p, const cl_msg *m, uint64_t fresh_session);
/* 0=rejected, 1=new receipt, 2=duplicate of latest receipt */
unsigned cl_peer_batch(cl_peer_state *p, const cl_msg *m);
bool cl_sync_matches(const cl_msg *m, uint64_t node_boot, uint64_t challenge, uint64_t master_boot,
                     uint32_t last_seq);
