#pragma once
// Minimal FreeRTOS surface for the worker startup test only.
#include <cassert>
#include <cstddef>
static unsigned long micros() { return 0; }

using QueueHandle_t = int *;
constexpr int pdPASS = 1, pdTRUE = 1, portMAX_DELAY = 0x7fffffff;
static int allocations, liveQueues, tasks, failAt;
static bool failTask;

static QueueHandle_t xQueueCreate(size_t depth, size_t) {
    assert(depth == 6); // Five peers plus a reserved local block.
    if (++allocations == failAt) return nullptr;
    ++liveQueues;
    return new int(0);
}
static void vQueueDelete(QueueHandle_t q) {
    assert(q && liveQueues > 0);
    --liveQueues;
    delete q;
}
static int xTaskCreate(void (*)(void *), const char *, int, void *, int, void *) {
    assert(liveQueues == 2);
    if (failTask) return 0;
    ++tasks;
    return pdPASS;
}
static int xQueueSend(QueueHandle_t q, const void *, int) { return q ? pdTRUE : 0; }
static int xQueueReceive(QueueHandle_t, void *, int) { return 0; }
