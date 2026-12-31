#pragma once
#include <stdint.h>
extern "C" {
#include "observations.h"
}
struct AdvNodesStatus {
    bool enabled, ready, writerReady, inboxReady;
    uint8_t configured, online;
    uint32_t batches, duplicates, rejected, dropped, saved, skipped;
};
struct AdvNodeDetail {
    uint8_t node;
    bool online;
    int8_t rssi;
    uint32_t ageMs;
    uint32_t batches, observations, duplicates, receipts, queued, saved, nacks;
    uint32_t beacons, queueDrops, sendErrors, discarded, retries;
};
struct AdvNodeUpdateStatus {
    bool active, checking, verifying;
    uint8_t node, completed, failed, total, error, current;
    uint8_t failedMask, unconfirmedMask; // bit 0 = node 1
    uint32_t sent, size;
};
void advNodesInit();
bool advNodesCheckStorage();
bool advNodesRestoreConfigBase64(const char *encoded);
bool advNodesRestoreAuxBase64(const char *encoded);
bool advNodesSet(bool enabled);
void advNodesService(bool capture);
bool advNodesCanScan(uint32_t dwellMs);
void advNodesReturnHome();
AdvNodesStatus advNodesStatus();
uint8_t advNodeDetails(AdvNodeDetail *details, uint8_t capacity);
const char *advNodeImageVersion(const uint8_t *image, uint32_t size);
bool advNodesUpdateStart(const uint8_t *image, uint32_t size);
AdvNodeUpdateStatus advNodesUpdateStatus();
bool advLogNode(const cl_observation &o);
bool advNodeWritesPending();
struct NodeWrite;
void prepareNodeWrite(NodeWrite &job, const cl_observation &obs, bool capture);
