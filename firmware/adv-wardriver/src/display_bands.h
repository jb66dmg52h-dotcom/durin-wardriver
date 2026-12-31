#pragma once
#include <esp_crc.h>
#include <stdint.h>

// The ADV has a 240 x 135 ST7789 and a single indexed canvas. Keep only
// fingerprints for the palette and 15 full-width strips. Resend every five
// seconds to bound any stale pixels from CRC collisions or a missed SPI write.
class DisplayBands {
    static constexpr int width = 240, rows = 9, bands = 15;
    uint32_t previous[bands] = {}, colors = 0, lastFull = 0;
    bool valid = false;

  public:
    void invalidate() { valid = false; }

    template <typename Draw>
    unsigned present(uint32_t now, bool force, uint8_t *pixels, uint16_t *palette, Draw draw) {
        uint32_t nextColors = esp_crc32_le(0, reinterpret_cast<const uint8_t *>(palette),
                                           256 * sizeof(uint16_t));
        bool full = force || !valid || now - lastFull >= 5000 || colors != nextColors;
        if (full) lastFull = now;
        colors = nextColors;
        valid = true;
        unsigned sent = 0;
        int first = -1;
        for (int band = 0; band <= bands; ++band) {
            if (band < bands) {
                uint32_t crc = esp_crc32_le(0, pixels + band * width * rows, width * rows);
                if (full || crc != previous[band]) {
                    previous[band] = crc;
                    if (first < 0) first = band;
                    continue;
                }
            }
            if (first >= 0) {
                int y = first * rows, height = (band - first) * rows;
                draw(y, height, pixels + y * width, palette);
                sent += height;
                first = -1;
            }
        }
        return sent;
    }
};
