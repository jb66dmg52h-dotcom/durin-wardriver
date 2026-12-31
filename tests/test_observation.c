#include "observation.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static unsigned commas(const char *s) {
    unsigned n = 0;
    for (; *s; s++) if (*s == ',') n++;
    return n;
}
int main(void) {
    observation o = {.received_us = 1500000, .bssid = {2,1,2,3,4,5}, .channel = 6, .rssi = -42,
        .position = {.valid = true, .fix_us = 1000000, .latitude = 48.1173, .longitude = 11.51667,
                     .utc = "12:35:19", .satellites = 8}};
    char row[256];
    assert(observation_csv(&o, row, sizeof(row)) > 0);
    assert(strstr(row, "02:01:02:03:04:05,6,-42,1,500,48.1173000,11.5166700,,,8,12:35:19\r\n"));
    assert(commas(row) == commas(OBS_HEADER));
    o.received_us = 4000001;
    assert(!observation_has_fix(&o));
    assert(observation_csv(&o, row, sizeof(row)) > 0);
    assert(!strstr(row, "48.117") && !strstr(row, "12:35:19"));
    assert(commas(row) == commas(OBS_HEADER));
    o.received_us = 999999;
    assert(!observation_has_fix(&o));
    o.received_us = 1500000; o.position.valid = false;
    assert(!observation_has_fix(&o));
    assert(observation_csv(&o, row, 2) == 0);
    puts("Storage CSV column consistency, observation-time fix gating and bounds: PASS");
}
