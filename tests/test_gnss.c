#include "gnss.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
static void feed(gnss_state *g, const char *body, int64_t now) {
    char line[256];
    unsigned sum = 0;
    for (const char *p = body; *p; p++) sum ^= (unsigned char)*p;
    int n = snprintf(line, sizeof(line), "$%s*%02X\r\n", body, sum);
    /* Feed byte by byte to exercise UART fragmentation. Synthetic test data only. */
    for (int i = 0; i < n; i++) gnss_feed(g, (const uint8_t *)line + i, 1, now);
}
int main(void) {
    gnss_state g = {0};
    feed(&g, "GNGGA,123519.00,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,", 1000000);
    assert(gnss_fresh(&g, 1000000));
    assert(fabs(g.latitude-48.1173) < 1e-7 && fabs(g.longitude-11.5166666667) < 1e-7);
    assert(g.satellites == 8 && g.altitude_valid && g.hdop_valid);
    assert(!strcmp(g.utc, "12:35:19"));
    assert(fabs(g.altitude_m-545.4)<1e-6);
    feed(&g, "GPGSV,3,1,12,01,40,083,41,02,17,308,42,03,25,123,40,04,36,220,43,1", 1000000);
    assert(g.bad == 0 && g.fix); /* Valid long GSV is ignored, not an error. */
    assert(!gnss_fresh(&g, 999999) && !gnss_fresh(&g, 4000001));
    const char *bad = "$GNGGA,123519,,,,,1,08,,,,,,*00\n";
    gnss_feed(&g, (const uint8_t *)bad, strlen(bad), 2000000);
    assert(g.bad == 1 && g.fix_us == 1000000);
    feed(&g, "GPGGA,123520,,,,,0,00,,,,,,,", 2000000);
    assert(!gnss_fresh(&g, 2000000));
    feed(&g, "GNGGA,123521,3450.000,S,05830.000,W,2,12,,10.0,M,,,", 3000000);
    assert(g.fix && g.latitude < 0 && g.longitude == -58.5 && !g.hdop_valid);
    feed(&g, "GNGGA,123521,3460.000,S,05830.000,W,1,12,1.0,10.0,M,,,", 4000000);
    assert(!g.fix);
    feed(&g, "GNGGA,123521,3450.000,S,05830.000,W,6,12,1.0,10.0,M,,,", 4000000);
    assert(!g.fix);
    feed(&g, "GNGGA,246000,3450.000,S,05830.000,W,1,12,1.0,10.0,M,,,", 4000000);
    assert(!g.fix);
    feed(&g, "GNGGA,123521,0000.000,N,00000.000,E,1,12,,10.0,F,,,", 5000000);
    assert(g.fix && g.latitude == 0 && g.longitude == 0 && !g.altitude_valid);
    /* Genuine zero coordinates are allowed only with an explicitly valid fix. */
    char oversized[200];
    memset(oversized, 'a', sizeof(oversized)); oversized[0] = '$';
    gnss_feed(&g, (const uint8_t *)oversized, sizeof(oversized), 6000000);
    feed(&g, "GNGGA,123522,,,,,0,00,,,,,,,", 6000000);
    assert(!g.fix && g.used == 0);
    puts("GNSS checksum, empty fields, ranges, fragmentation, fix loss and stale checks: PASS");
}
