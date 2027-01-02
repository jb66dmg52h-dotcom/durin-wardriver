#pragma once
#include "trip_summary.h"
#include "drive_check.h"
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

// "Complete" on the SD card means the summary was finalized. It is
// independent of the row-write flag. Keep the archive and USB formats intact.
struct Result {
    const char *title;
    Tone tone;
    const char *detail;
};

inline Result result(const triplog::Report &r) {
    using triplog::State;
    switch (r.state) {
    case State::Live:
        if (r.values.writeError) return {"WRITE ALERT", Tone::Fault, "SD write error   S stop"};
        if (r.historyError) return {"RECORDING", Tone::Alert, "Check trip history   S stop"};
        return {"RECORDING", Tone::Good, "Trip in progress"};
    case State::Finishing:
        return {"FINISHING", Tone::Alert, "Saving rows   Keep card inserted"};
    case State::Interrupted:
        return {"INTERRUPTED", Tone::Alert,
                r.values.writeError ? "Checkpoint only   SD write error" :
                                      "Checkpoint only   Totals may be low"};
    case State::Complete:
    case State::Unsaved:
        if (r.state == State::Unsaved || r.values.writeError) {
            const char *detail = r.state == State::Unsaved
                ? (r.values.writeError ? "SD error   Copy totals before restart" :
                                         "Summary unconfirmed   Copy totals now")
                : "SD write error   Check files";
            if (r.values.rows || r.values.mesh) return {"PARTIALLY SAVED", Tone::Alert, detail};
            return {"SAVE FAILED", Tone::Fault, detail};
        }
        // Damage elsewhere in the archive is not evidence that this
        // particular trip lost rows. Avoid an unconditional all-clear.
        if (r.historyError) return {"CHECK HISTORY", Tone::Alert, "Check trip history and SD card"};
        return {"SAVED", Tone::Good, (r.values.rows || r.values.mesh) ? "Trip saved" : "Summary saved   No rows"};
    case State::Empty:
        if (r.historyError) return {"CHECK HISTORY", Tone::Alert, "Check trip history on SD"};
        return {"NO TRIPS", Tone::Normal, "R starts a new trip"};
    }
    return {"CHECK HISTORY", Tone::Alert, "Check SD card"};
}

struct CheckView {
    const char *title;
    Tone tone;
    const char *note;
    Tone noteTone;
    const char *keys;
};

// Boot displays the existing mount result only. T and R run the full check.
// GPS, power and node readiness remain advisory. Never turn them into
// automatic start signals.
inline CheckView check(drive::Check checked, bool boot, const triplog::Report &last) {
    const bool ok = checked == drive::Check::Ready;
    CheckView v{ok ? (boot ? "STOPPED" : "STORAGE READY") : drive::reason(checked),
                ok ? (boot ? Tone::Normal : Tone::Good) : Tone::Fault,
                boot ? "T tests storage   R checks and starts" : "Stopped   R starts a new trip",
                Tone::Normal, ok ? "R start   T check   1 home" : "T retry   1 home"};
    if (last.state == triplog::State::Finishing) {
        v.title = "FINISHING";
        v.tone = v.noteTone = Tone::Alert;
        v.note = "Keep power on and card inserted";
        v.keys = "8 trip   1 home";
    } else {
        auto outcome = result(last);
        if (outcome.tone == Tone::Alert || outcome.tone == Tone::Fault) {
            v.note = outcome.title;
            v.noteTone = outcome.tone;
            v.keys = "8 review trip   T check   1 home";
        } else if (!ok) {
            v.note = checked == drive::Check::Draining ? "Keep power on and card inserted" :
                     checked == drive::Check::Writer ? "Check node storage" :
                     "Check SD card before starting";
            v.noteTone = Tone::Alert;
        }
    }
    return v;
}

struct View {
    char nodes[15]{};
    Tone nodeTone = Tone::Normal;
    const char *state = "STOPPED";
    Tone stateTone = Tone::Normal;
    const char *storage = "SD OK";
    Tone storageTone = Tone::Good;
    const char *label = "AP ROWS";
    bool bluetooth = false;
    char value[11]{}, fromNodes[11]{}, gps[6]{};
    char other[11]{}, mesh[11]{}, duplicates[11]{}, rows[11]{}, files[11]{};
    const char *hint = "R start  T check  5 WDG  Shift+L lock";
    Tone hintTone = Tone::Normal;
};

inline unsigned countSize(size_t digits) {
    return digits <= 4 ? 4 : digits <= 5 ? 3 : digits <= 8 ? 2 : 1;
}

// The animation stays in one 9-pixel display band. Actual totals are
// never interpolated, even on the first frame, after sleep or on a reset.
struct Frame {
    uint8_t x = 0;
    uint8_t bars = 0;
};

struct Motion {
    uint32_t previous = 0;
    uint32_t changed = 0;
    bool primed = false;
    bool pulse = false;

    Frame frame(uint32_t now, uint32_t rows, bool animate) {
        if (!animate) {
            *this = {};
            return {};
        }
        if (primed && rows > previous) {
            changed = now;
            pulse = true;
        }
        const uint32_t age = now - changed;
        if (rows < previous || age >= 625) pulse = false;
        previous = rows;
        primed = true;
        // A soft back-and-forth motion with a short tail after a write.
        // Unsigned phase and age keep both animations continuous at wrap.
        const unsigned phase = (now >> 7) & 15u;
        const unsigned step = phase <= 8 ? phase : 16 - phase;
        const unsigned x = (step * step * (24 - 2 * step) * 82 + 256) / 512;
        return {uint8_t(x), uint8_t(pulse ? 5 - age / 125 : 0)};
    }
};

inline View home(const Status &s, const triplog::Report &r) {
    using triplog::State;
    View v;
    // Stop opens the full result on 8. Returning Home after a clean save
    // previews the next trip. Never hide a warning or a pending save.
    const bool fresh = !s.recording && r.state == State::Complete &&
                       !r.values.writeError && !r.historyError && s.sd && !s.sdError;
    const triplog::Summary zero{};
    const auto &t = fresh ? zero : r.values;
    if (!s.sd || s.sdError || t.writeError || r.state == State::Unsaved) {
        v.storage = s.sd ? "SD ERR" : "NO SD";
        v.storageTone = Tone::Fault;
    } else if (r.historyError) {
        v.storage = "SD ?";
        v.storageTone = Tone::Alert;
    }
    const bool empty = fresh || r.state == State::Empty;
    const bool live = s.recording;
    const bool current = live || r.state == State::Finishing;
    const bool bt = current || empty ? s.bluetooth : t.bt && !t.ap;
    v.bluetooth = bt;
    snprintf(v.other, sizeof(v.other), "%lu", (unsigned long)(bt ? t.ap : t.bt));
    snprintf(v.mesh, sizeof(v.mesh), "%lu", (unsigned long)t.mesh);
    snprintf(v.duplicates, sizeof(v.duplicates), "%lu", (unsigned long)t.duplicates);
    snprintf(v.rows, sizeof(v.rows), "%lu", (unsigned long)t.rows);
    snprintf(v.files, sizeof(v.files), "%lu", (unsigned long)t.files);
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
        v.hint = "S stop  2 nodes  8 trip  Shift+L lock";
    } else if (s.bluetooth) {
        v.hint = "BT   R start   T check   Shift+L lock";
    }
    const auto outcome = result(r);
    if (fresh) {
        v.hint = "R new trip  8 history   Shift+L lock";
    } else if (!live && r.state == State::Complete) {
        v.state = outcome.title;
        v.stateTone = outcome.tone;
    }
    if (!live && (r.state == State::Finishing || r.state == State::Interrupted ||
                  r.state == State::Unsaved || (r.state == State::Complete && t.writeError))) {
        v.state = outcome.title;
        v.stateTone = v.hintTone = outcome.tone;
        v.hint = r.state == State::Finishing ? outcome.detail :
                 !s.sd ? "Keep card   8 check trip" :
                 r.state == State::Unsaved ? "8 copy totals before restart" :
                 r.historyError ? "8 check trip history   T check SD" :
                 r.state == State::Interrupted ? "8 interrupted trip   T check SD" :
                 "8 review trip   4 check files";
    } else if (!s.sd || s.sdError || (live && t.writeError)) {
        v.state = live ? "WRITE ALERT" : "CHECK SD";
        v.stateTone = v.hintTone = Tone::Fault;
        v.hint = live ? "S stop   Check SD before restarting" :
                        "Check card   T retry   4 files";
    } else if (r.historyError) {
        v.state = outcome.title;
        v.stateTone = v.hintTone = Tone::Alert;
        v.hint = live ? "S stop   Trip history error" : "8 check trip history   T check SD";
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
