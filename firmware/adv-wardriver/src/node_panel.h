#pragma once
#include "adv_nodes.h"
#include <stdio.h>
#include <string.h>

// Text at size 1 fits 38 columns between the ADV screen margins.
namespace nodePanel {
inline const char *state(NodeFirmware status) {
    switch (status) {
    case NodeFirmware::Checking: return "CHECK";
    case NodeFirmware::Current: return "MATCH";
    case NodeFirmware::Different: return "OTHER";
    case NodeFirmware::Legacy: return "LEGACY";
    case NodeFirmware::Offline: return "OFFLINE";
    case NodeFirmware::Unconfirmed: return "UNKNOWN";
    case NodeFirmware::Failed: return "FAILED";
    case NodeFirmware::Auxiliary: return "AUX";
    default: return "--";
    }
}

inline bool warning(const AdvNodeDetail &d) {
    return d.error || d.firmware == NodeFirmware::Unconfirmed ||
           d.firmware == NodeFirmware::Offline || d.queueDrops || d.sendErrors || d.discarded;
}

inline void row(char (&line)[39], const AdvNodeDetail &d, bool selected, bool enabled) {
    char errors[5] = "--";
    if (d.hasHealth) {
        uint64_t total = static_cast<uint64_t>(d.sendErrors) + d.queueDrops + d.discarded;
        if (total > 999) strcpy(errors, "999+");
        else snprintf(errors, sizeof(errors), "%u", static_cast<unsigned>(total));
    }
    const char *link = !enabled ? "IDLE" : d.online ? "UP" : d.ageMs == UINT32_MAX ? "WAIT" : "LOST";
    snprintf(line, sizeof(line), "%cN%u   %-4s  %-9.9s  %-7s %4s", selected ? '>' : ' ',
             d.node, link, d.hasInfo ? d.info.version : "--", state(d.firmware), errors);
}

// Only an explicit ALL or a single base node can arm the physical prompt.
// In particular a malformed argument must never fall back to the group.
inline bool target(const char *arg, uint8_t &id) {
    if (!strcmp(arg, "ALL")) id = 0;
    else if (arg[0] >= '1' && arg[0] <= '4' && !arg[1]) id = arg[0] - '0';
    else return false;
    return true;
}
} // namespace nodePanel
