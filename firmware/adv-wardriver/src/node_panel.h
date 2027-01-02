#pragma once
#include "adv_nodes.h"
#include "delivery.h"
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

inline const char *link(const AdvNodeDetail &d, bool enabled) {
    return !enabled ? "IDLE" : d.online ? "UP" : d.ageMs == UINT32_MAX ? "WAIT" : "LOST";
}

inline const char *lastResult(const AdvNodeDetail &d) {
    switch (d.tripOutcome) {
    case CL_QUEUED: return "Last report / waiting for SD";
    case CL_SAVED: return "Last report / saved to SD";
    case CL_DUPLICATE: return "Last report / duplicate";
    case CL_NO_POSITION: return "Last report / no matching GPS fix";
    case CL_SD_ERROR: return "Last report / SD error";
    case CL_WRITER_FULL: return "Last report / writer busy";
    default: return d.tripReports ? "No delivery status" : "No row reports this trip";
    }
}

inline const char *auxiliaryGuide(const AdvNodeDetail &d, bool enabled, bool running) {
    if (!enabled) return "Link idle / AUX has no C5 updates";
    if (d.ageMs == UINT32_MAX) return "No contact / check AP and AUTO JOIN";
    if (!d.online) return "Link quiet / check AP and AUTO JOIN";
    if (d.tripSaved) return "Rows saved / no C5 updates";
    if (d.tripReports) return "Reports received / none saved yet";
    return running ? "Check NODE MODE / no row reports" : "Stopped / AUX has no C5 updates";
}

// A different build may have the same version or be newer. Never
// recommend rewriting it solely on the basis of a different image hash.
inline const char *guide(const AdvNodeDetail &d, bool running, bool checking, bool enabled = true) {
    if (d.node > 4 || d.firmware == NodeFirmware::Auxiliary)
        return auxiliaryGuide(d, enabled, running);
    if (running) return "S stop before checking firmware";
    if (checking || d.firmware == NodeFirmware::Checking) return "Reading versions / keep power on";
    switch (d.firmware) {
    case NodeFirmware::Current: return "Matches bundle / no update needed";
    case NodeFirmware::Different: return "Other build / U review replacement";
    case NodeFirmware::Legacy: return "Legacy / U review update";
    case NodeFirmware::Offline: return "Check node power / I check again";
    case NodeFirmware::Unconfirmed: return "Boot unconfirmed / I check again";
    case NodeFirmware::Failed: return "Check power and link / I retry check";
    default: return "I check versions / no changes";
    }
}

inline bool warning(const AdvNodeDetail &d) {
    return d.error || d.firmware == NodeFirmware::Failed || d.firmware == NodeFirmware::Unconfirmed ||
           d.firmware == NodeFirmware::Offline || d.queueDrops || d.sendErrors || d.discarded;
}

inline void row(char (&line)[39], const AdvNodeDetail &d, bool selected, bool enabled) {
    snprintf(line, sizeof(line), "%cN%c %-4.4s %10lu %-9.9s %-7.7s", selected ? '>' : ' ',
             d.node < 10 ? '0' + d.node : '?', link(d, enabled), (unsigned long)d.tripSaved,
             d.hasInfo ? d.info.version : "--", state(d.firmware));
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
