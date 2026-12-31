#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef struct {
    bool ready, fix, altitude_valid, hdop_valid;
    unsigned satellites, quality;
    double latitude, longitude, altitude_m, hdop;
    char utc[9];
    int64_t fix_us, gga_us;
    uint32_t bytes, sentences, bad;
    char line[128];
    size_t used;
} gnss_state;
bool gnss_fresh(const gnss_state *g, int64_t now);
void gnss_feed(gnss_state *g, const uint8_t *bytes, size_t len, int64_t now);
bool gnss_init(void);
void gnss_poll(int64_t now);
const gnss_state *gnss_get(void);
