#include "mesh_upload.h"

#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static bool next_field(const char **cursor, char *out, size_t capacity) {
    const char *p = *cursor;
    size_t length = 0;
    bool quoted = *p == '"';
    bool quote_closed = !quoted;
    if (quoted) ++p;
    while (*p) {
        if (quoted && *p == '"') {
            if (p[1] == '"') {
                if (length + 1 >= capacity) return false;
                out[length++] = '"';
                p += 2;
                continue;
            }
            ++p;
            quote_closed = true;
            if (*p && *p != ',' && *p != '\r' && *p != '\n') return false;
            break;
        }
        if (!quoted && (*p == ',' || *p == '\r' || *p == '\n')) break;
        if (length + 1 >= capacity) return false;
        out[length++] = *p++;
    }
    if (!quote_closed) return false;
    out[length] = 0;
    if (*p == ',') ++p;
    *cursor = p;
    return true;
}

static bool valid_timestamp(const char *value) {
    if (strlen(value) != 19) return false;
    for (size_t i = 0; i < 19; ++i) {
        if (i == 4 || i == 7) {
            if (value[i] != '-') return false;
        } else if (i == 10) {
            if (value[i] != ' ' && value[i] != 'T') return false;
        } else if (i == 13 || i == 16) {
            if (value[i] != ':') return false;
        } else if (!isdigit((unsigned char)value[i])) return false;
    }
    return true;
}

static bool valid_key(char *value) {
    if (strlen(value) != 64) return false;
    bool nonzero = false;
    for (size_t i = 0; i < 64; ++i) {
        if (!isxdigit((unsigned char)value[i])) return false;
        value[i] = (char)tolower((unsigned char)value[i]);
        if (value[i] != '0') nonzero = true;
    }
    return nonzero;
}

static bool parse_long(const char *text, long minimum, long maximum, long *value) {
    char *end = NULL;
    long parsed = strtol(text, &end, 10);
    if (!text[0] || !end || *end || parsed < minimum || parsed > maximum) return false;
    *value = parsed;
    return true;
}

bool mesh_parse_mcl_row(const char *line, mesh_wdg_record *record) {
    if (!line || !record) return false;
    memset(record, 0, sizeof(*record));
    char fields[11][66] = {{0}};
    const char *cursor = line;
    for (size_t i = 0; i < 11; ++i) {
        if (!next_field(&cursor, fields[i], sizeof(fields[i]))) return false;
    }
    if (!valid_timestamp(fields[0]) || !valid_key(fields[6])) return false;

    char *end = NULL;
    record->rssi = strtof(fields[1], &end);
    if (!fields[1][0] || !end || *end || !isfinite(record->rssi)) return false;
    record->latitude = strtod(fields[9], &end);
    if (!fields[9][0] || !end || *end || !isfinite(record->latitude)) return false;
    record->longitude = strtod(fields[10], &end);
    if (!fields[10][0] || !end || *end || !isfinite(record->longitude) ||
        record->latitude < -90 || record->latitude > 90 ||
        record->longitude < -180 || record->longitude > 180 ||
        (record->latitude == 0 && record->longitude == 0)) return false;

    long hops = 0, path_length = 0;
    if (!parse_long(fields[4], 0, 63, &hops) ||
        !parse_long(fields[5], 0, 64, &path_length)) return false;
    record->path_hops = (uint8_t)hops;
    record->path_length = (uint8_t)path_length;

    const char *type = fields[7];
    if (!strcmp(type, "CHAT")) type = "COMPANION";
    else if (!strcmp(type, "ROOM")) type = "ROOM_SERVER";
    if (strcmp(type, "COMPANION") && strcmp(type, "REPEATER") &&
        strcmp(type, "ROOM_SERVER") && strcmp(type, "SENSOR")) return false;

    memcpy(record->first_seen, fields[0], sizeof(record->first_seen));
    memcpy(record->public_key, fields[6], sizeof(record->public_key));
    memcpy(record->node_id, fields[6], 16);
    record->node_id[16] = 0;
    strncpy(record->node_type, type, sizeof(record->node_type) - 1);
    strncpy(record->name, fields[8][0] ? fields[8] : record->node_id,
            sizeof(record->name) - 1);
    return true;
}
