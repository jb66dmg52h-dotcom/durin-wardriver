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
enum class NodeFirmware : uint8_t {
    Unknown, Checking, Current, Different, Legacy, Unconfirmed, Offline, Failed, Auxiliary
};
struct AdvNodeDetail {
    uint8_t node;
    bool online;
    int8_t rssi;
    uint32_t ageMs;
    uint32_t batches, observations, duplicates, receipts, queued, saved, nacks;
    uint32_t beacons, queueDrops, sendErrors, discarded, retries, batchDuplicates;
    NodeFirmware firmware;
    bool hasInfo, hasHealth;
    uint8_t error;
    uint32_t infoAgeMs;
    cl_boot_info info;
    uint32_t tripReports, tripSaved; // Local display only, reset at the next Start.
    uint8_t tripOutcome; // Last local disposition for this trip, zero if none.
};
struct AdvNodeUpdateStatus {
    bool active, checking, verifying, inventory;
    uint8_t legacy, different;
    uint8_t node, completed, failed, total, error, current;
    uint8_t failedMask, unconfirmedMask; // bit 0 = node 1
    uint32_t sent, size;
};
void advNodesInit();
void advNodesBeginTrip(uint32_t drive);
bool advNodesCheckStorage();
bool advNodesRestoreConfigBase64(const char *encoded);
bool advNodesRestoreAuxBase64(const char *encoded);
bool advNodesSet(bool enabled);
void advNodesDrainWrites();
void advNodesService(bool capture);
bool advNodesCanScan(uint32_t dwellMs);
void advNodesReturnHome();
AdvNodesStatus advNodesStatus();
uint8_t advNodeDetails(AdvNodeDetail *details, uint8_t capacity);
const char *advNodeImageVersion(const uint8_t *image, uint32_t size);
// The inventory path cannot begin a transfer. Node 0 selects the whole base group
// for an explicitly confirmed update. Other values are paired IDs, not row numbers.
bool advNodesInventoryStart(const uint8_t *image, uint32_t size);
bool advNodesUpdateStart(const uint8_t *image, uint32_t size, uint8_t node = 0);
AdvNodeUpdateStatus advNodesUpdateStatus();
bool advLogNode(const cl_observation &o, uint8_t peer);
void advNodesLegacySaved(uint8_t peer);
bool advNodeWritesPending();
struct NodeWrite;
void prepareNodeWrite(NodeWrite &job, const cl_observation &obs, bool capture);
