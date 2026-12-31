#include "gnss.h"
#include "driver/uart.h"
#include "esp_log.h"
static gnss_state state;
static QueueHandle_t events;
bool gnss_init(void) {
    uart_config_t cfg = {.baud_rate = 115200, .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE, .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE, .source_clk = UART_SCLK_DEFAULT};
    esp_err_t err = uart_param_config(UART_NUM_1, &cfg);
    if (err == ESP_OK) err = uart_set_pin(UART_NUM_1, UART_PIN_NO_CHANGE, 15,
                                         UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    if (err == ESP_OK) err = uart_driver_install(UART_NUM_1, 4096, 0, 16, &events, 0);
    state.ready = err == ESP_OK;
    ESP_LOGI("gnss", "RX15 115200 receive-only UART: %s", esp_err_to_name(err));
    return state.ready;
}
void gnss_poll(int64_t now) {
    if (!state.ready) return;
    uart_event_t event;
    for (unsigned i = 0; i < 16 && xQueueReceive(events, &event, 0) == pdTRUE; i++) {
        if (event.type == UART_FIFO_OVF || event.type == UART_BUFFER_FULL ||
            event.type == UART_FRAME_ERR || event.type == UART_PARITY_ERR) {
            uart_flush_input(UART_NUM_1);
            state.fix = false;
            state.used = 0;
            state.bad++;
        }
    }
    uint8_t bytes[512];
    int n = uart_read_bytes(UART_NUM_1, bytes, sizeof(bytes), 0);
    if (n > 0) gnss_feed(&state, bytes, (size_t)n, now);
}
const gnss_state *gnss_get(void) { return &state; }
