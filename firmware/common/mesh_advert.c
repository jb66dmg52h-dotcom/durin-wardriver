#include "mesh_advert.h"

#include <string.h>

enum {
    MESH_PAYLOAD_ADVERT = 0x04,
    MESH_MAX_PATH_BYTES = 64,
    MESH_ADVERT_FIXED_BYTES = 32 + 4 + 64,
    MESH_ADV_LOCATION = 0x10,
    MESH_ADV_FEATURE_1 = 0x20,
    MESH_ADV_FEATURE_2 = 0x40,
    MESH_ADV_NAME = 0x80,
};

static uint32_t read_le_u32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] |
           ((uint32_t)bytes[1] << 8) |
           ((uint32_t)bytes[2] << 16) |
           ((uint32_t)bytes[3] << 24);
}

static bool key_is_plausible(const uint8_t *key) {
    for (size_t i = 1; i < MESH_ADVERT_PUBLIC_KEY_BYTES; ++i) {
        if (key[i] != key[0]) return true;
    }
    return false;
}

bool mesh_decode_advert(const uint8_t *packet, size_t length, mesh_advert *advert) {
    if (!packet || !advert || length < 2) return false;
    memset(advert, 0, sizeof(*advert));

    uint8_t header = packet[0];
    if (((header >> 2) & 0x0f) != MESH_PAYLOAD_ADVERT) return false;

    size_t offset = 1;
    uint8_t route = header & 0x03;
    if (route == 0 || route == 3) offset += 4;
    if (offset >= length) return false;

    uint8_t packed_path = packet[offset++];
    uint8_t hash_bytes = (packed_path >> 6) + 1;
    uint8_t hops = packed_path & 0x3f;
    if (hash_bytes == 4) return false;
    size_t path_bytes = (size_t)hops * hash_bytes;
    if (path_bytes > MESH_MAX_PATH_BYTES || path_bytes > length - offset) return false;
    offset += path_bytes;

    if (length - offset < MESH_ADVERT_FIXED_BYTES + 1) return false;
    const uint8_t *payload = packet + offset;
    if (!key_is_plausible(payload)) return false;
    memcpy(advert->public_key, payload, sizeof(advert->public_key));
    advert->advertised_at = read_le_u32(payload + 32);
    advert->path_hops = hops;
    advert->path_bytes = (uint8_t)path_bytes;

    const uint8_t *app = payload + MESH_ADVERT_FIXED_BYTES;
    size_t app_length = length - offset - MESH_ADVERT_FIXED_BYTES;
    uint8_t flags = app[0];
    advert->role = flags & 0x0f;
    if (advert->role < 1 || advert->role > 4) return false;

    size_t app_offset = 1;
    if (flags & MESH_ADV_LOCATION) {
        if (app_length - app_offset < 8) return false;
        advert->latitude_e6 = (int32_t)read_le_u32(app + app_offset);
        advert->longitude_e6 = (int32_t)read_le_u32(app + app_offset + 4);
        if (advert->latitude_e6 < -90000000 || advert->latitude_e6 > 90000000 ||
            advert->longitude_e6 < -180000000 || advert->longitude_e6 > 180000000 ||
            (advert->latitude_e6 == 0 && advert->longitude_e6 == 0)) return false;
        advert->has_location = true;
        app_offset += 8;
    }
    if (flags & MESH_ADV_FEATURE_1) app_offset += 2;
    if (flags & MESH_ADV_FEATURE_2) app_offset += 2;
    if (app_offset > app_length) return false;

    if (flags & MESH_ADV_NAME) {
        size_t name_length = app_length - app_offset;
        if (name_length > MESH_ADVERT_NAME_BYTES) name_length = MESH_ADVERT_NAME_BYTES;
        while (name_length && app[app_offset + name_length - 1] == 0) --name_length;
        memcpy(advert->name, app + app_offset, name_length);
        advert->name[name_length] = 0;
    }
    return true;
}

bool mesh_advert_wdg_eligible(const mesh_advert *advert) {
    return advert && advert->has_location &&
           advert->role >= 1 && advert->role <= 4 &&
           key_is_plausible(advert->public_key);
}
