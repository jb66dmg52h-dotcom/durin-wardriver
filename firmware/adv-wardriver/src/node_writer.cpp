#include "node_writer.h"
#include "adv_nodes.h"
#include <Arduino.h>

namespace {
QueueHandle_t jobs, results;
bool running;
void worker(void *) {
    NodeWrite job;
    for (;;)
        if (xQueueReceive(jobs, &job, portMAX_DELAY) == pdTRUE) {
            job.result = persistNodeRow("/sd/wardrive", job);
            xQueueSend(results, &job, portMAX_DELAY);
        }
}
} // namespace
bool nodeWriterStart() {
    if (running) return true;
    jobs = xQueueCreate(5, sizeof(NodeWrite));
    if (!jobs) return false;
    results = xQueueCreate(5, sizeof(NodeWrite));
    if (results && xTaskCreate(worker, "node CSV", 6144, nullptr, 1, nullptr) == pdPASS) {
        running = true;
        return true;
    }
    // A failed start owns no task. Release both queues before a later retry.
    if (results) vQueueDelete(results);
    vQueueDelete(jobs);
    jobs = results = nullptr;
    return false;
}
bool nodeWriterOffer(const NodeWrite &j) {
    return running && xQueueSend(jobs, &j, 0) == pdTRUE;
}
bool nodeWriterPoll(NodeWrite &j) {
    return results && xQueueReceive(results, &j, 0) == pdTRUE;
}
