#include "gnss.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

bool gnss_fresh(const gnss_state *g, int64_t now) {
    return g->fix && now >= g->fix_us && now - g->fix_us <= 3000000;
}
static int hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}
static bool number(const char *s, double lo, double hi, double *v) {
    if (!*s) return false;
    const char *p = s;
    if (*p == '-') p++;
    unsigned digits = 0, dots = 0;
    for (; *p; p++) {
        if (*p >= '0' && *p <= '9') digits++;
        else if (*p != '.' || ++dots > 1) return false;
    }
    if (!digits) return false;
    *v = strtod(s, NULL);
    return isfinite(*v) && *v >= lo && *v <= hi;
}
static bool coordinate(const char *s, const char *hemi, bool lat, double *v) {
    size_t whole = strcspn(s, ".");
    if (whole != (lat ? 4u : 5u) || strlen(hemi) != 1 || *s == '-') return false;
    double raw;
    if (!number(s, 0, lat ? 9000 : 18000, &raw)) return false;
    unsigned degrees = (unsigned)(raw / 100);
    double minutes = raw - degrees * 100;
    if (minutes >= 60 || (degrees == (lat ? 90u : 180u) && minutes != 0)) return false;
    if (*hemi != (lat ? 'N' : 'E') && *hemi != (lat ? 'S' : 'W')) return false;
    *v = degrees + minutes / 60;
    if (*hemi == 'S' || *hemi == 'W') *v = -*v;
    return true;
}
static bool utc(const char *s, char out[9]) {
    double raw;
    if (strcspn(s, ".") != 6 || !number(s, 0, 235960.999, &raw)) return false;
    unsigned h = (unsigned)raw / 10000, m = (unsigned)raw / 100 % 100, sec = (unsigned)raw % 100;
    if (h > 23 || m > 59 || sec > 60) return false;
    out[0]=s[0]; out[1]=s[1]; out[2]=':'; out[3]=s[2]; out[4]=s[3];
    out[5]=':'; out[6]=s[4]; out[7]=s[5]; out[8]=0;
    return true;
}
static void sentence(gnss_state *g, int64_t now) {
    char *star = strchr(g->line, '*');
    if (!star || strlen(star) != 3 || hex(star[1]) < 0 || hex(star[2]) < 0) { g->bad++; return; }
    unsigned checksum = 0;
    for (char *p = g->line + 1; p < star; p++) checksum ^= (uint8_t)*p;
    if (checksum != (unsigned)(hex(star[1])*16 + hex(star[2]))) { g->bad++; return; }
    g->sentences++;
    *star = 0;
    /* Ignore supported-checksum non-GGA messages before splitting: multi-GNSS GSV
     * can contain more fields than a GGA, and is not a malformed fix. */
    if (strlen(g->line + 1) < 6 || g->line[6] != ',' || memcmp(g->line + 3, "GGA", 3)) return;
    char *f[20] = {g->line + 1};
    unsigned n = 1;
    for (char *p = f[0]; *p; p++) {
        if (*p == ',') {
            *p = 0;
            if (n == 20) { g->bad++; return; }
            f[n++] = p + 1; /* Preserve empty fields. */
        }
    }
    /* Any unusable GGA revokes the previous position immediately. */
    g->fix = false;
    g->altitude_valid = g->hdop_valid = false;
    g->satellites = g->quality = 0;
    g->utc[0] = 0;
    double q, sats;
    if (n < 11 || !number(f[6], 0, 8, &q) || floor(q) != q ||
        !number(f[7], 0, 99, &sats) || floor(sats) != sats) { g->bad++; return; }
    g->gga_us = now;
    g->satellites = (unsigned)sats;
    g->quality = (unsigned)q;
    g->hdop_valid = number(f[8], 0, 99.99, &g->hdop);
    bool time_ok = utc(f[1], g->utc);
    if (q < 1 || q > 5) return; /* Reject dead reckoning, manual and simulated fixes. */
    double lat, lon;
    if (!time_ok || !coordinate(f[2], f[3], true, &lat) ||
        !coordinate(f[4], f[5], false, &lon)) { g->bad++; return; }
    g->latitude = lat;
    g->longitude = lon;
    g->altitude_valid = !strcmp(f[10], "M") && number(f[9], -1500, 100000, &g->altitude_m);
    g->fix_us = now;
    g->fix = true;
}
void gnss_feed(gnss_state *g, const uint8_t *bytes, size_t len, int64_t now) {
    g->bytes += (uint32_t)len;
    for (size_t i = 0; i < len; i++) {
        char c = (char)bytes[i];
        if (c == '$') { g->used = 0; g->line[g->used++] = c; }
        else if (c == '\n' && g->used) {
            g->line[g->used] = 0;
            sentence(g, now);
            g->used = 0;
        } else if (c != '\r' && g->used) {
            if (g->used + 1 < sizeof(g->line) && c >= 32 && c <= 126)
                g->line[g->used++] = c;
            else { g->used = 0; g->bad++; }
        }
    }
}
