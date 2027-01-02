#pragma once
#include <cstdint>
constexpr uint8_t ESP_IMAGE_HEADER_MAGIC = 0xe9;
constexpr uint16_t ESP_CHIP_ID_ESP32C5 = 23;
struct esp_image_header_t { uint8_t prefix[12]; uint16_t chip_id; uint8_t rest[10]; };
struct esp_image_segment_header_t { uint32_t address, size; };
