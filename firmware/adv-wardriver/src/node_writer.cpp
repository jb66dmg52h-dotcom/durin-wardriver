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
    jobs = xQueueCreate(5, sizeof(NodeWrite));
    results = xQueueCreate(5, sizeof(NodeWrite));
    return running = jobs && results &&
                     xTaskCreate(worker, "node CSV", 6144, nullptr, 1, nullptr) == pdPASS;
}
bool nodeWriterOffer(const NodeWrite &j) {
    return running && xQueueSend(jobs, &j, 0) == pdTRUE;
}
bool nodeWriterPoll(NodeWrite &j) {
    return results && xQueueReceive(results, &j, 0) == pdTRUE;
}
