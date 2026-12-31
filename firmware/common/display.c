#include "display.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef UI_PREVIEW
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
static esp_lcd_panel_handle_t panel;
static SemaphoreHandle_t done;
static bool color_done(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *event,
                       void *ctx) {
    (void)io;
    (void)event;
    (void)ctx;
    BaseType_t wake = pdFALSE;
    xSemaphoreGiveFromISR(done, &wake);
    return wake == pdTRUE;
}
#else
void ui_preview_stripe(int y, int height, const uint16_t *data);
#endif
static uint16_t pixels[240 * 8]; /* SPI writes complete before this buffer is reused. */
/* Compact original 3x5 glyphs; enough for the implemented status vocabulary. */
static const uint16_t digits[] = {0x7b6f, 0x2492, 0x73e7, 0x73cf, 0x5bc9,
                                  0x79cf, 0x79ef, 0x7249, 0x7bef, 0x7bcf};
static uint16_t glyph(char c) {
    if (c >= '0' && c <= '9')
        return digits[c - '0'];
    switch (c) {
    case 'A': return 0x2bed;
    case 'B': return 0x6bae;
    case 'C': return 0x7927;
    case 'D': return 0x6b6e;
    case 'E': return 0x79a7;
    case 'F': return 0x79a4;
    case 'G': return 0x796f;
    case 'H': return 0x5bed;
    case 'I': return 0x7497;
    case 'J': return 0x124f;
    case 'K': return 0x5bad;
    case 'L': return 0x4927;
    case 'M': return 0x5fed;
    case 'N': return 0x5ffd;
    case 'O': return 0x7b6f;
    case 'P': return 0x6ba4;
    case 'Q': return 0x7b7b;
    case 'R': return 0x6bad;
    case 'S': return 0x79cf;
    case 'T': return 0x7492;
    case 'U': return 0x5b6f;
    case 'V': return 0x5b6a;
    case 'W': return 0x5bfd;
    case 'X': return 0x5aad;
    case 'Y': return 0x5a92;
    case 'Z': return 0x72a7;
    case '/': return 0x12a4;
    case ':': return 0x0410;
    case '-': return 0x01c0;
    case '+': return 0x05d0;
    case '.': return 0x0002;
    case '[': return 0x6926;
    case ']': return 0x324b;
    case '<': return 0x1544;
    case '>': return 0x4454;
    default: return 0;
    }
}
#define COLOR_BLACK 0x0000
#define COLOR_WHITE 0xffff
#define COLOR_CYAN 0xff07
#define COLOR_GREEN 0xe007
#define COLOR_NAVY 0x0808
#define COLOR_GRAY 0x1084
#define COLOR_YELLOW 0xe0ff
static void draw_text(int stripe_y, int height, int x0, int y0, const char *text, int scale,
                      uint16_t color) {
    for (size_t c = 0; text[c]; c++) {
        uint16_t bits = glyph(text[c]);
        for (int gy = 0; gy < 5; gy++)
            for (int gx = 0; gx < 3; gx++)
                if (bits & (1u << (14 - gy * 3 - gx)))
                    for (int sy = 0; sy < scale; sy++) {
                        int y = y0 + gy * scale + sy;
                        if (y < stripe_y || y >= stripe_y + height)
                            continue;
                        for (int sx = 0; sx < scale; sx++) {
                            int x = x0 + (int)c * scale * 4 + gx * scale + sx;
                            if (x > 0 && x < 239)
                                pixels[(y - stripe_y) * 240 + x] = color;
                        }
                    }
    }
}
void display_init(void) {
#ifndef UI_PREVIEW
    done = xSemaphoreCreateBinary();
    configASSERT(done);
    spi_bus_config_t bus = {.mosi_io_num = 35,
                            .miso_io_num = -1,
                            .sclk_io_num = 36,
                            .quadwp_io_num = -1,
                            .quadhd_io_num = -1,
                            .max_transfer_sz = sizeof(pixels)};
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));
    esp_lcd_panel_io_spi_config_t io_cfg = {.dc_gpio_num = 34,
                                            .cs_gpio_num = 37,
                                            .pclk_hz = 20000000,
                                            .lcd_cmd_bits = 8,
                                            .lcd_param_bits = 8,
                                            .spi_mode = 0,
                                            .trans_queue_depth = 1,
                                            .on_color_trans_done = color_done};
    esp_lcd_panel_io_handle_t io;
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &io_cfg, &io));
    esp_lcd_panel_dev_config_t dev = {
        .reset_gpio_num = 33, .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB, .bits_per_pixel = 16};
    ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(io, &dev, &panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_swap_xy(panel, true));
    ESP_ERROR_CHECK(esp_lcd_panel_mirror(panel, true, false));
    ESP_ERROR_CHECK(esp_lcd_panel_set_gap(panel, 40, 52));
    ESP_ERROR_CHECK(esp_lcd_panel_invert_color(panel, true));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel, true));
    ESP_ERROR_CHECK(gpio_set_direction(GPIO_NUM_38, GPIO_MODE_OUTPUT));
    ESP_ERROR_CHECK(gpio_set_level(GPIO_NUM_38, 1));
#endif
}
void display_status(const display_data *d) {
    static const char *titles[] = {"SESSION", "NODES", "GNSS", "STORAGE", "UPLOADS", "SETTINGS"};
    char lines[4][48] = {{0}}, footer[32], page[8];
    uint16_t colors[4] = {COLOR_WHITE, COLOR_WHITE, COLOR_WHITE, COLOR_WHITE};
    unsigned selected = d->ui.page < 6 ? d->ui.page : 0;
    snprintf(page, sizeof(page), "%u/6", selected + 1);
    snprintf(footer, sizeof(footer), "1-6 PAGES  TAB NEXT");
    if (selected == 0) {
        const char *state = d->ui.state == UI_RUNNING ? "RUN" :
                            d->ui.state == UI_PAUSED ? "PAUSED" : "STOPPED";
        snprintf(lines[0], sizeof(lines[0]), "%s %s %02lu:%02lu:%02lu", d->ui.cluster ? "CLUSTER" : "SOLO",
                 state, (unsigned long)(d->seconds / 3600), (unsigned long)(d->seconds / 60 % 60),
                 (unsigned long)(d->seconds % 60));
        colors[0] = d->ui.state == UI_RUNNING ? COLOR_GREEN : COLOR_YELLOW;
        snprintf(lines[1], sizeof(lines[1]), "LOCAL AP %lu%s  CH %lu", (unsigned long)d->aps,
                 d->ap_limit ? "+" : "",
                 (unsigned long)d->channel);
        snprintf(lines[2], sizeof(lines[2]), "NODES %lu/%lu  RX %lu", (unsigned long)d->nodes,
                 (unsigned long)d->configured_nodes, (unsigned long)d->batches);
        if (!d->ui.cluster)
            snprintf(lines[2], sizeof(lines[2]), "%s", d->ui.state == UI_RUNNING ?
                     "SWEEP 1-11  DWELL 250MS" : "SOLO CAPTURE OFF");
        snprintf(lines[3], sizeof(lines[3]), "GPS %s SD %s", gnss_fresh(&d->gps, d->now_us) ? "FIX" : "WAIT",
                 d->sd.state == SD_LOGGING ? "LOG" : d->sd.state == SD_EJECTED ? "EJECTED" : "CHECK");
        colors[3] = d->sd.state == SD_LOGGING ? COLOR_GREEN : COLOR_YELLOW;
        if (d->ap_limit) {
            snprintf(lines[3], sizeof(lines[3]), "AP COUNT LIMIT - SEE SD");
            colors[1] = colors[3] = COLOR_YELLOW;
        }
        snprintf(footer, sizeof(footer), "P PAUSE  S STOP  R RUN");
    } else if (selected == 1) {
        for (unsigned i = 0; i < 4; i++) {
            if (i < d->configured_nodes) {
                snprintf(lines[i], sizeof(lines[i]), "NODE %u  %s", d->node_ids[i],
                         !d->ui.cluster ? "DISABLED" : d->node_online[i] ? "ONLINE" : "WAITING");
                colors[i] = d->node_online[i] ? COLOR_GREEN : COLOR_YELLOW;
            } else {
                snprintf(lines[i], sizeof(lines[i]), "SLOT %u  NOT PAIRED", i + 1);
                colors[i] = COLOR_GRAY;
            }
        }
    } else if (selected == 2) {
        const gnss_state *g = &d->gps;
        bool fresh = gnss_fresh(g, d->now_us);
        bool recent = g->gga_us && d->now_us >= g->gga_us && d->now_us - g->gga_us <= 3000000;
        if (fresh) {
            snprintf(lines[0], sizeof(lines[0]), "FIX Q%u  SATS %u", g->quality, g->satellites);
            snprintf(lines[1], sizeof(lines[1]), "LAT %+.5f", g->latitude);
            snprintf(lines[2], sizeof(lines[2]), "LON %+.5f", g->longitude);
            if (g->hdop_valid)
                snprintf(lines[3], sizeof(lines[3]), "AGE %.1fS HDOP %.2f",
                         (double)(d->now_us - g->fix_us) / 1000000, g->hdop);
            else snprintf(lines[3], sizeof(lines[3]), "AGE %.1fS HDOP --",
                          (double)(d->now_us - g->fix_us) / 1000000);
            if (g->altitude_valid)
                snprintf(footer, sizeof(footer), "ALT %.0fM UTC %s", g->altitude_m, g->utc);
            else snprintf(footer, sizeof(footer), "ALT -- UTC %s", g->utc);
        } else {
            snprintf(lines[0], sizeof(lines[0]), "%s", !g->ready ? "UART ERROR" :
                     !g->bytes ? "NO RECEIVER DATA" : g->fix ? "FIX STALE" : "SEARCHING FOR FIX");
            snprintf(lines[1], sizeof(lines[1]), "RX %lu NMEA %lu", (unsigned long)g->bytes,
                     (unsigned long)g->sentences);
            if (recent) snprintf(lines[2], sizeof(lines[2]), "SATS %u  NO VALID POSITION", g->satellites);
            else snprintf(lines[2], sizeof(lines[2]), "SATS -- NO VALID POSITION");
            snprintf(lines[3], sizeof(lines[3]), "OPEN SKY FOR SATELLITES");
        }
        colors[0] = fresh ? COLOR_GREEN : COLOR_YELLOW;
    } else if (selected == 3) {
        static const char *states[] = {"SD MOUNTING", "SD LOGGING", "SD ERROR - REBOOT",
                                      "SD EJECTING", "SAFE TO REMOVE SD", "SD FULL - STOPPED"};
        unsigned state = d->sd.state <= SD_FULL ? d->sd.state : SD_ERROR;
        snprintf(lines[0], sizeof(lines[0]), "%s", states[state]);
        snprintf(lines[1], sizeof(lines[1]), "FREE %luMB SAVED %lu", (unsigned long)d->sd.free_mb,
                 (unsigned long)d->sd.saved);
        snprintf(lines[2], sizeof(lines[2]), "QUEUE %lu DROP %lu", (unsigned long)d->sd.queued,
                 (unsigned long)d->sd.dropped);
        snprintf(lines[3], sizeof(lines[3]), "%s NOFIX %lu", d->sd.filename,
                 (unsigned long)d->sd.no_fix);
        colors[0] = state == SD_LOGGING || state == SD_EJECTED ? COLOR_GREEN : COLOR_YELLOW;
        if (d->sd.dropped) colors[2] = COLOR_YELLOW;
        snprintf(footer, sizeof(footer), "E FLUSH AND EJECT");
    } else if (selected == 4) {
        snprintf(lines[0], sizeof(lines[0]), "UPLOAD NOT IMPLEMENTED");
        snprintf(lines[1], sizeof(lines[1]), "NATIVE CSV ON SD /SCAN");
        snprintf(lines[2], sizeof(lines[2]), "WIGLE / WDGWARS IDLE");
        snprintf(lines[3], sizeof(lines[3]), "BLE NOT IMPLEMENTED");
        colors[0] = COLOR_YELLOW;
    } else {
        snprintf(lines[0], sizeof(lines[0]), "C MODE  %s", d->ui.cluster ? "CLUSTER" : "SOLO");
        snprintf(lines[1], sizeof(lines[1]), "%s", d->configured_nodes ? "ENTER SWITCHES MODE" : "PAIR VIA USB FOR CLUSTER");
        snprintf(lines[2], sizeof(lines[2]), "CA  SOLO 1-11  HOME 6");
        snprintf(lines[3], sizeof(lines[3]), "KEYBOARD %s", d->keyboard ? "READY" : "UNAVAILABLE");
        colors[3] = d->keyboard ? COLOR_GREEN : COLOR_YELLOW;
    }
    if (!d->keyboard) snprintf(footer, sizeof(footer), "KEYBOARD ERROR - RESTART");
    for (int y = 0; y < 135; y += 8) {
        int height = y + 8 > 135 ? 135 - y : 8;
        for (int dy = 0; dy < height; dy++)
            for (int x = 0; x < 240; x++) {
                int yy = y + dy;
                uint16_t color = yy < 24 ? COLOR_CYAN : COLOR_NAVY;
                if (x == 0 || x == 239 || yy == 0 || yy == 23 || yy == 46 || yy == 67 ||
                    yy == 88 || yy == 112 || yy == 134)
                    color = yy == 0 || yy == 23 || yy == 134 || x == 0 || x == 239 ? COLOR_CYAN
                                                                                   : COLOR_GRAY;
                pixels[dy * 240 + x] = color;
            }
        draw_text(y, height, 8, 4, titles[selected], 3, COLOR_BLACK);
        draw_text(y, height, 208, 7, page, 2, COLOR_BLACK);
        for (unsigned row = 0; row < 4; row++)
            draw_text(y, height, 8, 31 + row * 21, lines[row], strlen(lines[row]) > 28 ? 1 : 2, colors[row]);
        draw_text(y, height, 8, 120, footer, 2, d->keyboard ? COLOR_CYAN : COLOR_YELLOW);
#ifdef UI_PREVIEW
        ui_preview_stripe(y, height, pixels);
#else
        ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(panel, 0, y, 240, y + height, pixels));
        if (xSemaphoreTake(done, pdMS_TO_TICKS(1000)) != pdTRUE)
            abort();
#endif
    }
}
