#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef struct {
    bool valid, altitude_valid, hdop_valid;
    int64_t fix_us;
    double latitude, longitude, altitude, hdop;
    unsigned satellites;
    char utc[9];
} observation_position;
typedef struct {
    int64_t received_us;
    uint8_t bssid[6], channel;
    int8_t rssi;
    observation_position position;
} observation;
#define OBS_HEADER "schema,mono_us,bssid,channel,rssi,fix_valid,fix_age_ms,latitude,longitude,altitude_m,hdop,satellites,fix_utc\r\n"
bool observation_has_fix(const observation *o);
/* Returns byte count, or zero for insufficient space. Native CSV, not WiGLE format. */
size_t observation_csv(const observation *o, char *out, size_t capacity);
