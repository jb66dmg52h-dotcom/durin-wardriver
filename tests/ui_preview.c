/* Render the exact firmware UI to a six-panel PPM for desktop visual review. */
#include "display.h"
#include <stdio.h>
#include <string.h>
#include <assert.h>
static unsigned page;
static unsigned char rgb[270][720][3];
void ui_preview_stripe(int y, int height, const uint16_t *data) {
    assert(y >= 0 && y + height <= 135);
    for (int dy = 0; dy < height; dy++)
        for (int x = 0; x < 240; x++) {
            uint16_t v = data[dy * 240 + x];
            v = (v >> 8) | (v << 8);
            unsigned char *p = rgb[(page / 3) * 135 + y + dy][(page % 3) * 240 + x];
            p[0] = ((v >> 11) & 31) * 255 / 31;
            p[1] = ((v >> 5) & 63) * 255 / 63;
            p[2] = (v & 31) * 255 / 31;
        }
}
int main(int argc, char **argv) {
    (void)argv;
    /* Illustrative values, never hardware evidence. */
    display_data d = {.ui = {.cluster = true}, .aps = 42, .channel = 6,
        .nodes = 1, .configured_nodes = 1, .batches = 123, .seconds = 73,
        .heap_kb = 250, .keyboard = true, .node_ids = {1}, .node_online = {true}};
    if (argc > 1) {
        d.ui.cluster = false;
        d.nodes = 0;
        d.node_online[0] = false;
    }
    if (argc > 2) {
        /* Synthetic renderer fixture only, not a device observation. */
        d.now_us = 1500000;
        d.gps = (gnss_state){.ready = true, .fix = true, .quality = 1,
            .satellites = 8, .latitude = 48.1173, .longitude = 11.51667,
            .fix_us = 1000000, .gga_us = 1000000, .hdop_valid = true, .hdop = 0.9,
            .altitude_valid = true, .altitude_m = 545.4, .utc = "12:35:19"};
        d.sd = (storage_status){.state = SD_LOGGING, .saved = 1234, .free_mb = 16000,
                               .filename = "ABCDEF01.CSV", .no_fix = 7};
    }
    for (page = 0; page < 6; page++) {
        d.ui.page = page;
        display_status(&d);
    }
    printf("P6\n720 270\n255\n");
    return fwrite(rgb, sizeof(rgb), 1, stdout) == 1 ? 0 : 1;
}
