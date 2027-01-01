#pragma once
#include "trip_summary.h"
#include <stdio.h>

// Presentation only. The dashboard and the trip page use the same saved-row
// counters. Node APs are a subset of AP rows. GPS coverage spans all CSV rows.
namespace drivePanel {

struct Status {
    bool recording, bluetooth, sd, sdError, gps;
    bool link, suppressed, probing, nodeStorage;
    uint8_t online, paired;
};

enum class Tone { Normal, Good, Alert, Fault };

struct View {
    char nodes[15]{};
    Tone nodeTone = Tone::Normal;
    const char *state = "STOPPED";
    Tone stateTone = Tone::Normal;
    const char *label = "AP ROWS";
    char value[11]{}, fromNodes[11]{}, gps[6]{};
    const char *hint = "R start   T check   5 WDG";
    Tone hintTone = Tone::Normal;
};

inline unsigned countSize(size_t digits) {
    return digits <= 4 ? 5 : digits <= 5 ? 4 : digits <= 7 ? 3 : 2;
}

inline View home(const Status &s, const triplog::Report &r) {
    using triplog::State;
    View v;
    const auto &t = r.values;
    const bool empty = r.state == State::Empty;
    const bool live = s.recording;
    const bool current = live || r.state == State::Finishing;
    const bool bt = current || empty ? s.bluetooth : t.bt && !t.ap;
    if (bt) v.label = current || empty ? "BT ROWS" : "LAST BT ROWS";
    else if (!current && !empty) v.label = "LAST AP ROWS";
    snprintf(v.value, sizeof(v.value), "%lu", (unsigned long)(bt ? t.bt : t.ap));
    snprintf(v.fromNodes, sizeof(v.fromNodes), "%lu", (unsigned long)t.nodes);
    if (t.rows && t.gpsRows <= t.rows) snprintf(v.gps, sizeof(v.gps), "%u%%", uint8_t(triplog::gpsPercent(t)));
    else snprintf(v.gps, sizeof(v.gps), "--");

    if (!s.paired || s.bluetooth || s.suppressed) {
        snprintf(v.nodes, sizeof(v.nodes), "SOLO");
    } else if (!s.nodeStorage) {
        snprintf(v.nodes, sizeof(v.nodes), "NODE SD OFF");
        v.nodeTone = Tone::Fault;
    } else if (s.link) {
        snprintf(v.nodes, sizeof(v.nodes), "%u/%u NODES", s.online, s.paired);
        v.nodeTone = s.online == s.paired ? Tone::Good : Tone::Alert;
    } else if (live) {
        snprintf(v.nodes, sizeof(v.nodes), "SOLO / AUTO");
        v.nodeTone = Tone::Alert;
    } else {
        snprintf(v.nodes, sizeof(v.nodes), "%u PAIRED", s.paired);
    }

    if (live) {
        v.state = "RECORDING";
        v.stateTone = Tone::Good;
        v.hint = "S stop   2 nodes   8 trip";
    } else if (s.bluetooth) {
        v.hint = "BT mode   R start   T check   5 WDG";
    }
    if (!s.sd || s.sdError || (current && t.writeError)) {
        v.state = live ? "WRITE ALERT" : "CHECK SD";
        v.stateTone = v.hintTone = Tone::Fault;
        v.hint = live ? "S stop   Check SD before restarting" :
                        "Check card   T retry   4 files";
    } else if (r.state == State::Finishing) {
        v.state = "FINISHING";
        v.stateTone = v.hintTone = Tone::Alert;
        v.hint = "Saving rows   Keep card inserted";
    } else if (r.historyError || r.state == State::Unsaved) {
        v.hint = live ? "S stop   Trip history error" : "8 check trip history   T check SD";
        v.hintTone = Tone::Alert;
    } else if (!live && (t.writeError || r.state == State::Interrupted)) {
        v.hint = t.writeError ? "8 write error   T check SD" : "8 interrupted trip   T check SD";
        v.hintTone = Tone::Alert;
    } else if (s.paired && !s.bluetooth && !s.suppressed && !s.nodeStorage) {
        v.hint = live ? "S stop   Node storage unavailable" : "T check SD   2 nodes";
        v.hintTone = Tone::Fault;
    } else if (live && !s.gps) {
        v.hint = "Waiting for GPS   3 details   S stop";
        v.hintTone = Tone::Alert;
    } else if (live && v.nodeTone == Tone::Alert) {
        v.hint = s.probing ? "Checking nodes   S stop" : "2 check nodes   S stop";
        v.hintTone = Tone::Alert;
    }
    return v;
}
} // namespace drivePanel
