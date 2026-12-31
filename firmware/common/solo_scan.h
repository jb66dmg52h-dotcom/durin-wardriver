#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#define AP_CAP 256u
#define SOLO_DWELL_US 250000
typedef struct {
    uint8_t channel;
    int64_t next_us;
} solo_sweep;
/* Advance once, never skip channels to catch up after a delayed worker iteration. */
static inline bool solo_advance(solo_sweep *s, int64_t now) {
    if (s->channel && now < s->next_us) return false;
    s->channel = s->channel % 11 + 1;
    s->next_us = now + SOLO_DWELL_US;
    return true;
}
typedef struct {
    uint8_t bssids[AP_CAP][6];
    uint32_t count;
    bool overflow;
} ap_table;
/* BSSID is a unicast address; reject zero/multicast values from malformed beacons. */
static inline void solo_observe(ap_table *t, const uint8_t bssid[6]) {
    static const uint8_t zero[6];
    if ((bssid[0] & 1) || !memcmp(bssid, zero, 6)) return;
    for (unsigned i = 0; i < t->count; i++)
        if (!memcmp(t->bssids[i], bssid, 6)) return;
    if (t->count == AP_CAP) t->overflow = true;
    else memcpy(t->bssids[t->count++], bssid, 6);
}
