#pragma once
#include <cstring>
#include <deque>
#include <vector>

// The receiver posts bytes and the real service loop consumes them, all on one thread.
struct HostInbox {
    size_t capacity, itemSize;
    std::deque<std::vector<uint8_t>> packets;
};
using QueueHandle_t = HostInbox *;
constexpr int pdTRUE = 1;
inline QueueHandle_t xQueueCreate(size_t capacity, size_t itemSize) {
    static HostInbox inbox{capacity, itemSize, {}};
    return &inbox;
}
inline void xQueueReset(QueueHandle_t q) { q->packets.clear(); }
inline int xQueueSend(QueueHandle_t q, const void *p, int) {
    if (q->packets.size() >= q->capacity) return 0;
    auto src = static_cast<const uint8_t *>(p);
    q->packets.emplace_back(src, src + q->itemSize);
    return pdTRUE;
}
inline int xQueueReceive(QueueHandle_t q, void *p, int) {
    if (q->packets.empty()) return 0;
    memcpy(p, q->packets.front().data(), q->itemSize);
    q->packets.pop_front();
    return pdTRUE;
}
