#pragma once
#include "cluster.h"
#include <string.h>
#define CL_OBS_VERSION 0xa1
#define CL_OBS_BYTES 46
#define CL_OBS_MAX 3
#define CL_OBS_MAX_AGE_MS 5000u
/* Local monotonic deadline for an observation already admitted to a batch. */
static inline int64_t cl_obs_retry_deadline(int64_t now_us, uint32_t age_ms) {
    return (now_us / 1000 + CL_OBS_MAX_AGE_MS - age_ms + 1) * 1000;
}
typedef struct {
    uint8_t bssid[6], channel, ssid_len, auth;
    int8_t rssi;
    char ssid[32];
    uint32_t seen_ms; /* Master's estimated monotonic clock, modulo 2^32. */
} cl_observation;
static inline bool cl_obs_valid(const cl_observation *o) {
    static const uint8_t zero[6] = {0};
    return !(o->bssid[0] & 1) && memcmp(o->bssid, zero, 6) &&
           o->ssid_len <= 32 && o->channel >= 1 && o->channel <= 177 &&
           o->rssi <= 0 && (o->auth == 0 || o->auth == 255);
}
static inline size_t cl_obs_encode(uint8_t *out, const cl_observation *items, unsigned count) {
    if (!count || count > CL_OBS_MAX) return 0;
    out[0] = CL_OBS_VERSION;
    out[1] = (uint8_t)count;
    for (unsigned i = 0; i < count; i++) {
        const cl_observation *o = &items[i];
        if (!cl_obs_valid(o)) return 0;
        uint8_t *p = out + 2 + i * CL_OBS_BYTES;
        memset(p, 0, CL_OBS_BYTES);
        memcpy(p, o->bssid, 6);
        p[6] = o->channel; p[7] = (uint8_t)o->rssi;
        p[8] = o->ssid_len; p[9] = o->auth;
        memcpy(p + 10, o->ssid, o->ssid_len);
        cl_put32(p + 42, o->seen_ms);
    }
    return 2 + count * CL_OBS_BYTES;
}
static inline unsigned cl_obs_decode(const uint8_t *in, size_t length, cl_observation *out) {
    if (length < 2 || in[0] != CL_OBS_VERSION || !in[1] || in[1] > CL_OBS_MAX ||
        length != 2u + in[1] * CL_OBS_BYTES) return 0;
    for (unsigned i = 0; i < in[1]; i++) {
        const uint8_t *p = in + 2 + i * CL_OBS_BYTES;
        cl_observation *o = &out[i];
        memset(o, 0, sizeof(*o));
        memcpy(o->bssid, p, 6);
        o->channel = p[6]; o->rssi = (int8_t)p[7];
        o->ssid_len = p[8]; o->auth = p[9];
        memcpy(o->ssid, p + 10, 32);
        o->seen_ms = cl_get32(p + 42);
        if (!cl_obs_valid(o)) return 0;
    }
    return in[1];
}
/* Beacon/probe-response metadata only. Privacy bit does not identify WPA version; preserve UNKNOWN.
 * Caller excludes FCS. Reject malformed information elements, never read beyond frame. */
static inline bool cl_obs_ap(const uint8_t *frame, size_t length, cl_observation *o) {
    if (!frame || length < 36) return false;
    uint8_t subtype = frame[0] & 0xfc;
    if (subtype != 0x80 && subtype != 0x50) return false;
    memcpy(o->bssid, frame + 16, 6);
    o->auth = frame[34] & 0x10 ? 255 : 0;
    o->ssid_len = 0;
    memset(o->ssid, 0, sizeof(o->ssid));
    bool found = false;
    for (size_t i = 36; i < length;) {
        if (length - i < 2) return false;
        unsigned id = frame[i++], n = frame[i++];
        if (n > length - i) return false;
        if (id == 0 && !found) {
            if (n > 32) return false;
            o->ssid_len = (uint8_t)n;
            memcpy(o->ssid, frame + i, n);
            found = true;
        }
        i += n;
    }
    return found && cl_obs_valid(o);
}
