#pragma once
#include <inttypes.h>
#include <stddef.h>
#include <stdio.h>

namespace triplog {

// Deliberately aggregate only. No text, coordinates, wall clock or identifiers.
struct Summary {
    uint32_t seconds = 0, meters = 0;
    uint32_t ap = 0, bt = 0, nodes = 0, mesh = 0, duplicates = 0;
    uint32_t rows = 0, gpsRows = 0, files = 0;
    bool writeError = false, complete = false;
};

enum class State { Empty, Live, Finishing, Complete, Interrupted, Unsaved };

struct Report {
    Summary values;
    State state = State::Empty;
    uint8_t slot = 0, count = 0;
    bool historyError = false;
};

inline const char *label(State state) {
    switch (state) {
    case State::Live:        return "LIVE";
    case State::Finishing:   return "FINISHING";
    case State::Complete:    return "COMPLETE";
    case State::Interrupted: return "INTERRUPTED";
    case State::Unsaved:     return "UNSAVED";
    default:                 return "EMPTY";
    }
}

inline uint32_t gpsPercent(const Summary &s) {
    return s.rows ? uint32_t(uint64_t(s.gpsRows) * 100 / s.rows) : 0;
}

// Fixed field list for a single copyable USB line. Never emit a partial report.
inline bool formatReport(const Report &r, char *out, size_t capacity) {
    if (!out || !capacity) return false;
    const auto &s = r.values;
    int n = snprintf(out, capacity,
        "ADV_TRIP v=1 state=%s slot=%u count=%u seconds=%" PRIu32 " meters=%" PRIu32
        " ap=%" PRIu32 " bt=%" PRIu32 " nodes=%" PRIu32 " mesh=%" PRIu32
        " duplicates=%" PRIu32 " rows=%" PRIu32 " gps_rows=%" PRIu32 " files=%" PRIu32
        " write_error=%u history_error=%u", label(r.state), unsigned(r.slot), unsigned(r.count),
        s.seconds, s.meters, s.ap, s.bt, s.nodes, s.mesh, s.duplicates, s.rows, s.gpsRows,
        s.files, unsigned(s.writeError), unsigned(r.historyError));
    if (n > 0 && size_t(n) < capacity) return true;
    out[0] = 0;
    return false;
}
} // namespace triplog
