#pragma once
#include "delivery.h"
#include <stdint.h>
#include "csv_batch.h"

enum class NodeFault : uint8_t { None, Directory, Recovery, Receipt, Size, Intent, Row, Confirm, Format };
inline const char *nodeFaultHint(NodeFault stage) {
    switch (stage) {
    case NodeFault::Directory: return "Node folder failed";
    case NodeFault::Recovery: return "Node recovery failed";
    case NodeFault::Receipt: return "Node receipt read failed";
    case NodeFault::Size: return "Cluster CSV size error";
    case NodeFault::Intent: return "Node journal failed";
    case NodeFault::Row: return "Cluster CSV write failed";
    case NodeFault::Confirm: return "Node receipt save failed";
    case NodeFault::Format: return "Node row incomplete";
    default: return "Node SD error";
    }
}
using NodeResult = cl_delivery_code;
struct NodeWrite {
    uint64_t boot, session;
    uint32_t seq, drive;
    uint8_t peer, node, result, bssid[6];
    bool interpolated;
    char row[320];
    const verifiedCsv::Batch *local;
    uint32_t elapsedUs;
    NodeFault fault;
    verifiedCsv::Error localError;
};
bool nodeWriterStart();
bool nodeWriterOffer(const NodeWrite &job);
bool nodeWriterPoll(NodeWrite &job);
// The single writer can recognize its last synced intent by its on-card
// generation and checksum. Never use this as a receipt for an incoming row.
struct JournalStamp { uint32_t drive, generation, crc; };
NodeResult persistNodeRow(const char *directory, NodeWrite &job, JournalStamp *last = nullptr);
void countNodeWrite(const NodeWrite &job);
void countLocalWrite(const NodeWrite &job);
bool localWritesPending();
bool localRowsReady(unsigned count);
bool recoverNodeWrites(const char *directory);
