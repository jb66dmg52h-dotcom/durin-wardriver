#pragma once
#include <cstdint>
// Only the prefix used by advNodeImageVersion.
constexpr uint32_t ESP_APP_DESC_MAGIC_WORD = 0xabcd5432;
struct esp_app_desc_t {
    uint32_t magic;
    uint8_t reserved[12];
    char version[32];
    uint8_t metadata[96], app_elf_sha256[32];
};
