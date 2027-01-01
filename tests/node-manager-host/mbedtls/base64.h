#pragma once
#include <cstdint>
inline int mbedtls_base64_decode(uint8_t *, size_t, size_t *, const uint8_t *, size_t) {
    return -1; // Provisioning is outside this test.
}
