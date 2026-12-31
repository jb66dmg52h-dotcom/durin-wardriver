#include "keyboard.h"
#include "ui.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
static i2c_master_dev_handle_t device;
static bool ready;
static unsigned failures;
static esp_err_t read_reg(uint8_t reg, uint8_t *value) {
    return i2c_master_transmit_receive(device, &reg, 1, value, 1, 10);
}
static esp_err_t write_reg(uint8_t reg, uint8_t value) {
    uint8_t bytes[] = {reg, value};
    return i2c_master_transmit(device, bytes, sizeof(bytes), 10);
}
bool keyboard_init(void) {
    i2c_master_bus_handle_t bus;
    i2c_master_bus_config_t cfg = {.i2c_port = I2C_NUM_0, .sda_io_num = 8, .scl_io_num = 9,
        .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true};
    if (i2c_new_master_bus(&cfg, &bus) != ESP_OK) return false;
    i2c_device_config_t dev = {.dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = 0x34, .scl_speed_hz = 100000};
    if (i2c_master_bus_add_device(bus, &dev, &device) != ESP_OK) return false;
    /* Matrix selection, hardware debounce, pull-ups, key-event interrupt. Poll FIFO at 50 Hz. */
    const uint8_t setup[][2] = {{0x01,0}, {0x1d,0x7f}, {0x1e,0xff}, {0x1f,0},
        {0x29,0}, {0x2a,0}, {0x2b,0}, {0x2c,0}, {0x2d,0}, {0x2e,0}, {0x01,1}};
    for (unsigned i = 0; i < sizeof(setup)/sizeof(setup[0]); i++)
        if (write_reg(setup[i][0], setup[i][1]) != ESP_OK) return false;
    uint8_t event;
    for (unsigned i = 0; i < 10; i++)
        if (read_reg(0x04, &event) != ESP_OK) return false;
    ready = write_reg(0x02, 0x1f) == ESP_OK;
    ESP_LOGI("keyboard", "TCA8418 %s", ready ? "ready" : "unavailable");
    return ready;
}
bool keyboard_ready(void) { return ready; }
int keyboard_poll(void) {
    if (!ready) return -1;
    uint8_t count, event;
    esp_err_t err = read_reg(0x03, &count);
    if (err == ESP_OK && (count & 15)) {
        err = read_reg(0x04, &event);
        if (err == ESP_OK) {
            failures = 0;
            return ui_key(event);
        }
    } else if (err == ESP_OK) {
        err = write_reg(0x02, 0x1f);
    }
    if (err == ESP_OK) failures = 0;
    else if (++failures >= 3) {
        ready = false;
        ESP_LOGW("keyboard", "I2C failed; keyboard disabled until restart");
    }
    return -1;
}
