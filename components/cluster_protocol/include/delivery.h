#pragma once
#include <stdbool.h>
#include <stdint.h>
// Versioned independently of receipt-only batches. A legacy ACK cannot release a row.
#define CL_DELIVERY_VERSION 0xa2
#define CL_POSITION_RETRY_HORIZON_MS 360000u
enum cl_delivery_code {
    CL_QUEUED=1, CL_SAVED, CL_DUPLICATE, CL_NO_POSITION, CL_SD_ERROR, CL_WRITER_FULL, CL_INACTIVE
};
static inline bool cl_terminal(uint8_t code) {
    return code==CL_SAVED || code==CL_DUPLICATE;
}
static inline uint32_t cl_retry_delay_ms(uint8_t code) {
    return code==CL_QUEUED ? 10000u : 1000u;
}
static inline bool cl_position_expired(uint32_t now_ms, uint32_t seen_ms) {
    return (uint32_t)(now_ms - seen_ms) >= CL_POSITION_RETRY_HORIZON_MS;
}
static inline bool cl_delivery_ack(const uint8_t *payload, unsigned length) {
    return length==2 && payload[0]==CL_DELIVERY_VERSION &&
        payload[1]>=CL_QUEUED && payload[1]<=CL_INACTIVE;
}
