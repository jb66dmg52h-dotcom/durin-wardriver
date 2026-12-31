#include "observation.h"
#include <inttypes.h>
#include <stdio.h>
bool observation_has_fix(const observation *o) {
    return o->position.valid && o->received_us >= o->position.fix_us &&
           o->received_us - o->position.fix_us <= 3000000;
}
size_t observation_csv(const observation *o, char *out, size_t capacity) {
    char position[160] = ",,,,,,";
    bool fix = observation_has_fix(o);
    if (fix) {
        char alt[24] = "", hdop[24] = "";
        if (o->position.altitude_valid) snprintf(alt, sizeof(alt), "%.2f", o->position.altitude);
        if (o->position.hdop_valid) snprintf(hdop, sizeof(hdop), "%.2f", o->position.hdop);
        snprintf(position, sizeof(position), "%" PRId64 ",%.7f,%.7f,%s,%s,%u,%s",
                 (o->received_us - o->position.fix_us) / 1000, o->position.latitude,
                 o->position.longitude, alt, hdop, o->position.satellites, o->position.utc);
    }
    int n = snprintf(out, capacity, "1,%" PRId64 ",%02X:%02X:%02X:%02X:%02X:%02X,%u,%d,%u,%s\r\n",
                     o->received_us, o->bssid[0], o->bssid[1], o->bssid[2], o->bssid[3],
                     o->bssid[4], o->bssid[5], o->channel, o->rssi, fix, position);
    return n > 0 && (size_t)n < capacity ? (size_t)n : 0;
}
