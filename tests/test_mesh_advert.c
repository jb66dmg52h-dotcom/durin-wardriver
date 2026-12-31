#include "mesh_advert.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static size_t make_advert(uint8_t *out, uint8_t route, uint8_t hops, uint8_t width,
                          int32_t lat, int32_t lon, const char *name) {
    size_t i = 0;
    out[i++] = (0x04 << 2) | route;
    if (route == 0 || route == 3) {
        out[i++] = 1; out[i++] = 2; out[i++] = 3; out[i++] = 4;
    }
    out[i++] = (uint8_t)(((width - 1) << 6) | hops);
    for (uint8_t p = 0; p < hops * width; ++p) out[i++] = p;
    for (uint8_t k = 0; k < 32; ++k) out[i++] = (uint8_t)(0xc0 + k);
    out[i++] = 0x78; out[i++] = 0x56; out[i++] = 0x34; out[i++] = 0x12;
    memset(out + i, 0xaa, 64); i += 64;
    out[i++] = 0x02 | 0x10 | 0x80;
    memcpy(out + i, &lat, 4); i += 4;
    memcpy(out + i, &lon, 4); i += 4;
    size_t name_len = strlen(name);
    memcpy(out + i, name, name_len); i += name_len;
    return i;
}

int main(void) {
    uint8_t packet[255];
    mesh_advert advert;
    size_t length = make_advert(packet, 1, 3, 1, 43653000, -79383000, "Toronto relay");
    assert(mesh_decode_advert(packet, length, &advert));
    assert(advert.role == 2);
    assert(advert.path_hops == 3 && advert.path_bytes == 3);
    assert(advert.advertised_at == 0x12345678);
    assert(advert.latitude_e6 == 43653000 && advert.longitude_e6 == -79383000);
    assert(strcmp(advert.name, "Toronto relay") == 0);
    assert(advert.public_key[0] == 0xc0 && advert.public_key[31] == 0xdf);
    assert(mesh_advert_wdg_eligible(&advert));
    advert.has_location = false;
    assert(!mesh_advert_wdg_eligible(&advert));

    length = make_advert(packet, 0, 4, 2, 45100000, -75100000, "transport");
    assert(mesh_decode_advert(packet, length, &advert));
    assert(advert.path_hops == 4 && advert.path_bytes == 8);

    packet[0] = (0x02 << 2) | 1;
    assert(!mesh_decode_advert(packet, length, &advert));
    length = make_advert(packet, 1, 3, 1, 43653000, -79383000, "bad path");
    packet[1] = 0xc1; /* Reserved four-byte path hashes. */
    assert(!mesh_decode_advert(packet, length, &advert));
    length = make_advert(packet, 1, 0, 1, 0, 0, "bad position");
    assert(!mesh_decode_advert(packet, length, &advert));
    length = make_advert(packet, 1, 0, 1, 43653000, -79383000, "truncated");
    assert(!mesh_decode_advert(packet, 50, &advert));

    puts("MeshCore advert decoding and WDG eligibility: PASS");
}
