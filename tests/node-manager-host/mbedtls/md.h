#pragma once
#include <cstring>
// Deterministic per-peer fixture. tests/test_protocol.c covers real authentication.
constexpr int MBEDTLS_MD_SHA256 = 1;
inline const int *mbedtls_md_info_from_type(int) { return &MBEDTLS_MD_SHA256; }
inline int mbedtls_md_hmac(const int *, const uint8_t *key, size_t, const uint8_t *, size_t,
                           uint8_t *out) {
    memset(out, key[0], 32);
    return 0;
}
