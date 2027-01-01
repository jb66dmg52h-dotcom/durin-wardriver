#pragma once
#include <stdint.h>

namespace controls {
constexpr uint32_t confirmMs = 20000;

enum class Choice { Wait, Accept, Cancel, Expired };
struct Prompt {
    bool open = false;
    uint32_t since = 0;
    void arm(uint32_t now) { open = true; since = now; }
    void cancel() { open = false; }
    // A single Enter can only accept a low-risk action. Editing, destructive
    // actions and key faults cannot inherit an earlier confirmation.
    Choice input(uint32_t now, char key, bool shift, bool requireShift) {
        if (!open) return Choice::Cancel;
        if (now - since >= confirmMs) {
            open = false;
            return Choice::Expired;
        }
        if (!key) return Choice::Wait;
        open = false;
        return key == '\r' && (!requireShift || shift) ? Choice::Accept : Choice::Cancel;
    }
};

struct KeyLock {
    bool locked = false;
    bool latched = false;
    void releaseShift() { latched = false; }
    // One transition per physical Shift press. Ignore repeats until release.
    bool consume(char key, bool shift, bool home) {
        if (shift && key == 'l' && (home || locked || latched)) {
            if (!latched) locked = !locked;
            latched = true;
            return true;
        }
        return locked || latched;
    }
};

constexpr uint8_t visibleRows = 10;
inline uint8_t firstRow(uint8_t selected) {
    return selected < visibleRows ? 0 : selected + 1 - visibleRows;
}

inline const char *displayName(uint8_t level) {
    return level == 2 ? "NIGHT" : level == 1 ? "DIM" : "DAY";
}

inline uint8_t brightness(uint8_t level) {
    return level == 2 ? 32 : level == 1 ? 112 : 255;
}

enum class Reset { Normal, Power, Fault, Watchdog };
inline const char *resetHint(Reset reason) {
    switch (reason) {
    case Reset::Power: return "Low voltage / check power";
    case Reset::Fault: return "Firmware error / check SD";
    case Reset::Watchdog: return "Watchdog restart / check SD";
    default: return "Check the previous trip";
    }
}
inline bool review(Reset reason, bool interrupted, bool historyError, bool settingsError) {
    return reason != Reset::Normal || interrupted || historyError || settingsError;
}
} // namespace controls
