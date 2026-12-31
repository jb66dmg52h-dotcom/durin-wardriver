#pragma once
#include <stddef.h>
#include <stdint.h>
static inline uint32_t esp_crc32_le(uint32_t crc, const uint8_t *p, size_t length) {
    crc = ~crc;
    while (length--) {
        crc ^= *p++;
        for (unsigned b = 0; b < 8; ++b)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0u);
    }
    return ~crc;
}
