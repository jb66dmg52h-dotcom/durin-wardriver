#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// ADV_CONFIG=1 stays readable by older firmware. Only the network name and
// non-secret preferences belong here. A partial/corrupt file must never turn
// into a valid zero setting through atoi() or a truncated line.
namespace deviceSettings {
constexpr size_t backupCapacity = 512;
constexpr uint8_t themeCount = 5, ledCount = 3, displayCount = 3;

inline int digit(const char *s, int limit, int fallback = -1) {
    return s && s[0] >= '0' && s[0] < '0' + limit && !s[1] ? s[0] - '0' : fallback;
}

struct Preferences {
    char ssid[33] = {};
    uint8_t theme = 0, led = 2, saver = 0, pickup = 1, mesh = 1, trip = 0, axon = 1, display = 0;
};

inline size_t encode(char (&out)[backupCapacity], const Preferences &p) {
    if (!memchr(p.ssid, 0, sizeof(p.ssid)) || strpbrk(p.ssid, "\r\n") ||
        p.theme >= themeCount || p.led >= ledCount || p.saver > 3 || p.pickup > 1 ||
        p.mesh > 1 || p.trip > 1 || p.axon > 1 || p.display >= displayCount) return 0;
    int n = snprintf(out, sizeof(out),
        "ADV_CONFIG=1\nrevision=2\nssid=%s\ntheme=%u\nled=%u\nsaver=%u\npickup_wake=%u\n"
        "mesh_beep=%u\ntrip_beep=%u\naxon_detect=%u\ndisplay=%u\nend=1\n",
        p.ssid, p.theme, p.led, p.saver, p.pickup, p.mesh, p.trip, p.axon, p.display);
    return n > 0 && static_cast<size_t>(n) < sizeof(out) ? static_cast<size_t>(n) : 0;
}

// Decode in place into a temporary record. Missing optional fields in legacy
// backups keep the current preferences. Duplicate or unknown keys fail closed.
inline bool decode(char (&data)[backupCapacity], size_t size, Preferences &out) {
    if (!size || size >= sizeof(data) || memchr(data, 0, size)) return false;
    data[size] = 0;
    Preferences p = out;
    struct Field { const char *name; uint8_t *dest; uint8_t limit; };
    const Field fields[] = {
        {"theme", &p.theme, themeCount}, {"led", &p.led, ledCount}, {"saver", &p.saver, 4},
        {"pickup_wake", &p.pickup, 2}, {"mesh_beep", &p.mesh, 2}, {"trip_beep", &p.trip, 2},
        {"axon_detect", &p.axon, 2}, {"display", &p.display, displayCount}
    };
    bool haveSsid = false, extended = false, ended = false;
    uint16_t seen = 0;
    for (char *line = data; line < data + size;) {
        char *next = strchr(line, '\n');
        if (next) *next++ = 0;
        else next = data + size;
        size_t n = strlen(line);
        if (n && line[n - 1] == '\r') line[--n] = 0;
        if (strchr(line, '\r') || !n || ended) return false;
        if (line == data) {
            if (strcmp(line, "ADV_CONFIG=1")) return false;
        } else if (!strcmp(line, "revision=2")) {
            if (haveSsid || extended || seen) return false;
            extended = true;
        } else if (!strncmp(line, "ssid=", 5)) {
            if (haveSsid || n - 5 >= sizeof(p.ssid)) return false;
            memcpy(p.ssid, line + 5, n - 5 + 1);
            haveSsid = true;
        } else if (!strcmp(line, "end=1")) {
            ended = true;
        } else {
            char *value = strchr(line, '=');
            if (!value) return false;
            *value++ = 0;
            size_t i = 0;
            while (i < sizeof(fields) / sizeof(fields[0]) && strcmp(line, fields[i].name)) ++i;
            if (i == sizeof(fields) / sizeof(fields[0]) || (seen & (1u << i))) return false;
            int v = digit(value, fields[i].limit);
            if (v < 0) return false;
            *fields[i].dest = static_cast<uint8_t>(v);
            seen |= 1u << i;
        }
        line = next;
    }
    if (!haveSsid || (seen & 7) != 7 || extended != ended ||
        (extended ? seen != 255 : (seen & 128) != 0)) return false;
    out = p;
    return true;
}
} // namespace deviceSettings
