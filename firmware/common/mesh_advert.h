#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    MESH_ADVERT_PUBLIC_KEY_BYTES = 32,
    MESH_ADVERT_NAME_BYTES = 32,
};

typedef struct {
    uint8_t public_key[MESH_ADVERT_PUBLIC_KEY_BYTES];
    uint32_t advertised_at;
    uint8_t role;
    uint8_t path_hops;
    uint8_t path_bytes;
    bool has_location;
    int32_t latitude_e6;
    int32_t longitude_e6;
    char name[MESH_ADVERT_NAME_BYTES + 1];
} mesh_advert;

/* Decode a complete on-air MeshCore packet when it contains a valid ADVERT. */
bool mesh_decode_advert(const uint8_t *packet, size_t length, mesh_advert *advert);

/* WDGWars can map only adverts carrying a full identity and node position. */
bool mesh_advert_wdg_eligible(const mesh_advert *advert);

#ifdef __cplusplus
}
#endif
