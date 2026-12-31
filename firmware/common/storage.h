#pragma once
#include "gnss.h"
enum { SD_STARTING, SD_LOGGING, SD_ERROR, SD_EJECTING, SD_EJECTED, SD_FULL };
typedef struct {
    unsigned state;
    uint32_t saved, dropped, no_fix, queued, free_mb;
    char filename[13];
} storage_status;
void storage_init(void);
void storage_gnss(const gnss_state *g);
void storage_capture(const uint8_t bssid[6], uint8_t channel, int8_t rssi, int64_t now);
void storage_eject(void);
storage_status storage_get(void);
