#pragma once

#include <stdint.h>

namespace driveAlerts {

enum class Warning : uint8_t { None, Storage, Nodes, Battery };

struct Input {
    bool active;          // Include the final write result before disarming.
    bool storageError;
    bool monitorNodes;    // False in solo mode, during probes and on intentional disconnect.
    uint8_t online;
    bool batteryKnown;    // A recent valid ADC estimate, not a cached stale value.
    uint8_t batteryPercent;
    bool soundEnabled;
};

struct Status {
    Warning warning = Warning::None;
    bool chirp = false;
};

class Policy {
    static constexpr uint32_t baselineMs = 8000, dropoutMs = 10000, recoveryMs = 3000;
    static constexpr uint32_t lowBatteryMs = 10000, quietMs = 15000;

    // A separate running flag keeps millis() == 0 valid, including at rollover.
    struct Timer {
        uint32_t since = 0;
        bool running = false;

        bool elapsed(uint32_t now, bool condition, uint32_t delayMs) {
            if (condition && !running) since = now;
            running = condition;
            return running && now - since >= delayMs;
        }
    };

    struct NodeWatch {
        uint32_t candidateSince = 0;
        uint8_t expected = 0, candidate = 0;
        Timer change;
        bool missing = false;

        void update(uint32_t now, const Input &in) {
            if (!in.monitorNodes || in.online > 5) {
                *this = {};
                return;
            }
            // Learn only sustained counts during this trip. Paired peers that
            // never came online and momentary increases do not set a baseline.
            if (in.online <= expected) {
                candidate = 0;
            } else if (in.online != candidate) {
                candidate = in.online;
                candidateSince = now;
            } else if (now - candidateSince >= baselineMs) {
                expected = candidate;
                candidate = 0;
            }
            const bool fewer = in.online < expected;
            if (change.elapsed(now, fewer != missing, missing ? recoveryMs : dropoutMs)) {
                missing = fewer;
                change.running = false;
            }
        }
    } nodes;

    Timer low;
    bool batteryLow = false;
    bool announced[4] = {};
    bool cooling = false;
    uint32_t lastChirp = 0;

public:
    void reset() { *this = Policy{}; }

    Status update(uint32_t now, const Input &in) {
        if (!in.active) {
            reset();
            return {};
        }
        nodes.update(now, in);
        const bool known = in.batteryKnown && in.batteryPercent <= 100;
        if (!known || in.batteryPercent >= 20) batteryLow = false;
        if (low.elapsed(now, known && in.batteryPercent <= 15, lowBatteryMs)) batteryLow = true;

        // A write failure is actionable immediately, even on the last save.
        Warning warning = in.storageError ? Warning::Storage :
                          batteryLow ? Warning::Battery :
                          nodes.missing ? Warning::Nodes : Warning::None;
        if (cooling && now - lastChirp >= quietMs) cooling = false;
        if (warning == Warning::None) return {};
        bool &seen = announced[static_cast<uint8_t>(warning)];
        // Muting consumes the notification so unmuting cannot replay it.
        if (!in.soundEnabled) seen = true;
        if (seen || (cooling && warning != Warning::Storage)) return {warning, false};
        seen = cooling = true;
        lastChirp = now;
        return {warning, true};
    }
};

} // namespace driveAlerts
