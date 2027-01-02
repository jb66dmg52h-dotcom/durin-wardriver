#include "node_writer.h"
#include "adv_nodes.h"
#include "csv_file.h"
#include <Arduino.h>

namespace {
QueueHandle_t jobs, results;
bool running;
void worker(void *) {
    NodeWrite job;
    JournalStamp last{};
    for (;;)
        if (xQueueReceive(jobs, &job, portMAX_DELAY) == pdTRUE) {
            const uint32_t started = micros();
            if (job.local) {
                verifiedCsv::FileIO io;
                job.localError = job.local->persist(io);
            } else {
                job.result = persistNodeRow("/sd/wardrive", job, &last);
            }
            job.elapsedUs = micros() - started;
            xQueueSend(results, &job, portMAX_DELAY);
        }
}
} // namespace
bool nodeWriterStart() {
    if (running) return true;
    // One outstanding job per peer and one reserved local block.
    constexpr unsigned depth = 6;
    jobs = xQueueCreate(depth, sizeof(NodeWrite));
    if (!jobs) return false;
    results = xQueueCreate(depth, sizeof(NodeWrite));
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
