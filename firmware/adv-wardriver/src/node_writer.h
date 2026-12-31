#pragma once
#include "delivery.h"
#include <stdint.h>
using NodeResult = cl_delivery_code;
struct NodeWrite {
    uint64_t boot, session;
    uint32_t seq, drive;
    uint8_t peer, node, result, bssid[6];
    bool interpolated;
    char row[320];
};
bool nodeWriterStart();
bool nodeWriterOffer(const NodeWrite &job);
bool nodeWriterPoll(NodeWrite &job);
NodeResult persistNodeRow(const char *directory, NodeWrite &job);
void countNodeWrite(const NodeWrite &job);
bool recoverNodeWrites(const char *directory);
