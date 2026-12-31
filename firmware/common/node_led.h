#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    NODE_LED_WAITING,
    NODE_LED_ONLINE,
    NODE_LED_TX,
    NODE_LED_LOST,
    NODE_LED_ERROR,
} node_led_state;

static inline bool node_led_pattern(uint32_t ms, node_led_state state) {
    uint32_t phase;
    switch (state) {
    case NODE_LED_WAITING:
        return ms % 2000 < 120;
    case NODE_LED_ONLINE:
        return true;
    case NODE_LED_TX:
        return false; /* Brief wink against the solid online state. */
    case NODE_LED_LOST:
        phase = ms % 1000;
        return phase < 100 || (phase >= 200 && phase < 300);
    case NODE_LED_ERROR:
        return ms % 200 < 100;
    default:
        return false;
    }
}
