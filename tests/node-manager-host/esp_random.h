#pragma once
#include <cassert>
#include <cstdint>
#include <cstring>
inline void esp_fill_random(void *p, size_t n) {
    static uint64_t session = 100;
    assert(n == sizeof(session));
    ++session;
    memcpy(p, &session, n);
}
