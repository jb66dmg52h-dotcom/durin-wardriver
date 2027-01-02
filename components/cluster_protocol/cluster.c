#include "cluster.h"
#include "observations.h"
#include <string.h>
void cl_put32(uint8_t *p, uint32_t v) {
    for (unsigned i = 0; i < 4; i++)
        p[i] = (uint8_t)(v >> (8 * i));
}
uint32_t cl_get32(const uint8_t *p) {
    uint32_t v = 0;
    for (unsigned i = 0; i < 4; i++)
        v |= (uint32_t)p[i] << (8 * i);
    return v;
}
void cl_put64(uint8_t *p, uint64_t v) {
    for (unsigned i = 0; i < 8; i++)
        p[i] = (uint8_t)(v >> (8 * i));
}
uint64_t cl_get64(const uint8_t *p) {
    uint64_t v = 0;
    for (unsigned i = 0; i < 8; i++)
        v |= (uint64_t)p[i] << (8 * i);
    return v;
}
static bool valid(const cl_msg *m) {
    return m && m->node >= 1 && m->node <= CL_MAX_NODE_ID && m->type >= CL_HELLO &&
           m->type <= CL_OTA_STATUS &&
           m->length <= CL_MAX_PAYLOAD && m->seq && m->boot;
}
size_t cl_encode(const cl_msg *m, const uint8_t key[16], cl_mac_fn mac, uint8_t out[CL_MAX_FRAME]) {
    if (!valid(m) || !key || !mac || !out)
        return 0;
    memset(out, 0, CL_HEADER);
    out[0] = 'C';
    out[1] = 'W';
    out[2] = 1;
    out[3] = m->type;
    out[4] = m->node;
    cl_put32(out + 8, m->cluster);
    cl_put64(out + 12, m->boot);
    cl_put64(out + 20, m->session);
    cl_put32(out + 28, m->seq);
    cl_put32(out + 32, m->ack);
    cl_put32(out + 36, m->epoch);
    cl_put64(out + 40, m->time_us);
    out[6] = (uint8_t)m->length;
    out[7] = (uint8_t)(m->length >> 8);
    memcpy(out + CL_HEADER, m->payload, m->length);
    size_t n = CL_HEADER + m->length;
    if (!mac(key, out, n, out + n))
        return 0;
    return n + CL_TAG;
}
bool cl_decode(const uint8_t *d, size_t n, const uint8_t key[16], cl_mac_fn mac, cl_msg *out) {
    if (!d || !key || !mac || !out || n < CL_HEADER + CL_TAG || n > CL_MAX_FRAME)
        return false;
    if (d[0] != 'C' || d[1] != 'W' || d[2] != 1 || d[5] != 0)
        return false;
    uint16_t length = (uint16_t)d[6] | ((uint16_t)d[7] << 8);
    if (length > CL_MAX_PAYLOAD || n != (size_t)CL_HEADER + length + CL_TAG)
        return false;
    uint8_t tag[CL_TAG];
    if (!mac(key, d, n - CL_TAG, tag))
        return false;
    unsigned diff = 0;
    for (unsigned i = 0; i < CL_TAG; i++)
        diff |= tag[i] ^ d[n - CL_TAG + i];
    if (diff)
        return false;
    cl_msg m = {.type = d[3],
                .node = d[4],
                .cluster = cl_get32(d + 8),
                .boot = cl_get64(d + 12),
                .session = cl_get64(d + 20),
                .seq = cl_get32(d + 28),
                .ack = cl_get32(d + 32),
                .epoch = cl_get32(d + 36),
                .time_us = cl_get64(d + 40),
                .length = length};
    if (!valid(&m))
        return false;
    memcpy(m.payload, d + CL_HEADER, length);
    *out = m;
    return true;
}
bool cl_new_seq(uint32_t seq, uint32_t last) {
    return seq != 0 && seq > last;
}
enum cl_window cl_window_at(uint32_t o) {
    o %= CL_EPOCH_MS;
    if (o < 100)
        return CL_SYNC_WINDOW;
    if (o < 1300)
        return CL_WIFI_WINDOW;
    if (o < 1400)
        return CL_GUARD_WINDOW;
    return CL_REPORT_WINDOW;
}
bool cl_own_slot(uint32_t o, uint8_t slot) {
    return slot < CL_NODES && o >= 1400 + 150u * slot && o < 1550 + 150u * slot;
}
bool cl_master_scan_fits(uint32_t o, uint32_t dwell_ms, uint32_t return_guard_ms) {
    o %= CL_EPOCH_MS;
    return o >= 100 && o < 1300 && dwell_ms <= 1200 && return_guard_ms <= 1200 &&
           dwell_ms + return_guard_ms <= 1300 - o;
}
uint8_t cl_scan_channel(uint8_t node, uint32_t scan_step) {
    return cl_scan_channel_mask(node, scan_step, CL_2G_NODE_MASK);
}
uint8_t cl_scan_channel_mask(uint8_t node, uint32_t scan_step, uint8_t active_2g_mask) {
    static const uint8_t channels_2g[] = {1, 2, 6, 3, 11, 4, 1, 5, 6,
                                          7, 11, 8, 1, 9, 6, 10, 11};
    static const uint8_t channels_5g[] = {36, 40, 44, 48, 52, 56, 60, 64, 100, 104, 108,
                                          112, 116, 132, 136, 140, 144, 149, 153, 157, 161, 165};
    if (node < 1 || node > CL_NODES)
        return CL_HOME;
    if (node == CL_NODES)
        return channels_5g[scan_step % sizeof(channels_5g)];
    active_2g_mask = (active_2g_mask & CL_2G_NODE_MASK) | (uint8_t)(1u << (node - 1));
    unsigned rank = 0, active = 0;
    for (uint8_t candidate = 1; candidate <= 3; candidate++) {
        if (!(active_2g_mask & (1u << (candidate - 1)))) continue;
        if (candidate < node) rank++;
        active++;
    }
    return channels_2g[(scan_step * active + rank) % sizeof(channels_2g)];
}
bool cl_hello_health(const cl_msg *m, cl_node_health *out) {
    if (!m || !out || m->type != CL_HELLO || m->length != CL_HELLO_HEALTH_BYTES)
        return false;
    out->beacons = cl_get32(m->payload + 8);
    out->queue_drops = cl_get32(m->payload + 12);
    out->send_errors = cl_get32(m->payload + 16);
    out->discarded = cl_get32(m->payload + 20);
    out->retries = cl_get32(m->payload + 24);
    return true;
}
/* Accept ordinary version labels without control characters or markup. */
static size_t version_length(const uint8_t *s) {
    for (size_t i = 0; i < 32; ++i) {
        uint8_t c = s[i];
        if (!c) return i;
        if (!(('0' <= c && c <= '9') || ('A' <= c && c <= 'Z') || ('a' <= c && c <= 'z') ||
              c == '.' || c == '+' || c == '-' || c == '_'))
            return 0;
    }
    return 0;
}
bool cl_write_boot_info(cl_msg *report, const cl_boot_info *info) {
    if (!report || !info || report->type != CL_OTA_STATUS || report->length != CL_BOOT_REPORT_BYTES ||
        report->payload[0] > CL_BOOT_VALID || info->min_heap > info->free_heap)
        return false;
    size_t n = version_length((const uint8_t *)info->version);
    if (!n) return false;
    uint8_t *p = report->payload + CL_BOOT_REPORT_BYTES;
    memset(p, 0, 32);
    memcpy(p, info->version, n);
    cl_put32(p + 32, info->uptime_s);
    cl_put32(p + 36, info->free_heap);
    cl_put32(p + 40, info->min_heap);
    p[44] = info->reset_reason;
    report->length = CL_BOOT_INFO_BYTES;
    return true;
}
bool cl_read_boot_info(const cl_msg *report, cl_boot_info *out) {
    if (!report || !out || report->type != CL_OTA_STATUS || report->length != CL_BOOT_INFO_BYTES ||
        report->payload[0] > CL_BOOT_VALID)
        return false;
    const uint8_t *p = report->payload + CL_BOOT_REPORT_BYTES;
    size_t n = version_length(p);
    if (!n) return false;
    for (size_t i = n + 1; i < 32; ++i)
        if (p[i]) return false;
    cl_boot_info info = {.uptime_s = cl_get32(p + 32), .free_heap = cl_get32(p + 36),
                         .min_heap = cl_get32(p + 40), .reset_reason = p[44]};
    if (info.min_heap > info.free_heap) return false;
    memcpy(info.version, p, n);
    *out = info;
    return true;
}
bool cl_peer_hello(cl_peer_state *p, const cl_msg *m, uint64_t fresh_session) {
    if (!p || !valid(m) || m->type != CL_HELLO ||
        (m->length != CL_HELLO_BASE_BYTES && m->length != CL_HELLO_HEALTH_BYTES) ||
        m->session || !fresh_session ||
        !cl_get64(m->payload))
        return false;
    if (m->boot != p->boot) {
        p->boot = m->boot;
        p->session = fresh_session;
        p->hello_seq = 0;
        p->batch_seq = 0;
    }
    if (!cl_new_seq(m->seq, p->hello_seq))
        return false;
    p->hello_seq = m->seq;
    p->challenge = cl_get64(m->payload);
    return true;
}
unsigned cl_peer_batch(cl_peer_state *p, const cl_msg *m) {
    if (!p || !valid(m) || m->type != CL_BATCH || !p->session ||
        m->boot != p->boot || m->session != p->session)
        return 0;
    cl_observation items[CL_OBS_MAX];
    if (m->length != 16 && !cl_obs_decode(m->payload, m->length, items)) return 0;
    if (cl_new_seq(m->seq, p->batch_seq)) {
        p->batch_seq = m->seq;
        return 1;
    }
    return m->seq == p->batch_seq ? 2 : 0;
}
bool cl_sync_matches(const cl_msg *m, uint64_t node_boot, uint64_t challenge, uint64_t master_boot,
                     uint32_t last_seq) {
    /* Never let an incomplete inventory request become a normal SYNC. */
    if (!valid(m) || m->type != CL_SYNC || m->length != 16 || !challenge || !m->session)
        return false;
    if ((m->ack & CL_SYNC_INFO_ONLY) && !(m->ack & CL_CAP_BOOT_INFO)) return false;
    if ((m->ack & CL_CAP_BOOT_INFO) && !(m->ack & CL_CAP_BOOT_REPORT)) return false;
    return cl_get64(m->payload) == node_boot && cl_get64(m->payload + 8) == challenge &&
           (m->boot != master_boot || cl_new_seq(m->seq, last_seq));
}
