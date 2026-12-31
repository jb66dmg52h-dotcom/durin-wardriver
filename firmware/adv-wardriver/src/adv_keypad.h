#pragma once
#include <stdint.h>

// TCA8418 on the ADV. Poll the active-low pin, never do I2C in an ISR. The
// fallback catches a missed edge or a key arriving as we clear K_INT.
class AdvKeypad {
    static constexpr uint8_t status = 2, count = 3, event = 4;
    static constexpr uint8_t keyInterrupt = 1, overflow = 8;
    uint32_t last = 0;
    uint8_t errors = 0;
    bool draining = false;

    int fault() {
        ++faults;
        if (++errors >= 3) ready = false;
        return -1;
    }

  public:
    bool ready = false;
    uint32_t polls = 0, faults = 0, recoveries = 0, overflows = 0;

    template <typename Read, typename Write>
    bool begin(uint32_t now, Read readReg, Write writeReg) {
        last = now;
        ready = draining = false;
        errors = 0;
        const uint8_t setup[][2] = {{1, 0}, {0x1d, 0x7f}, {0x1e, 0xff}, {0x1f, 0},
                                    {0x29, 0}, {0x2a, 0}, {0x2b, 0}, {0x2c, 0},
                                    {0x2d, 0}, {0x2e, 0}, {1, keyInterrupt}};
        for (auto &r : setup)
            if (!writeReg(r[0], r[1])) return false;
        // Drop stale events across a reset. The FIFO holds ten entries.
        for (unsigned i = 0; i < 10; ++i) {
            int value = readReg(event);
            if (value < 0) return false;
            if (!value) break;
        }
        ready = writeReg(status, keyInterrupt | overflow);
        return ready;
    }

    // At most one event per call. A negative result cancels held modifiers
    // and pending confirmations, since an event may have been lost.
    template <typename Read, typename Write>
    int poll(uint32_t now, bool irqLow, Read readReg, Write writeReg) {
        if (!ready) {
            if (now - last >= 2000 && begin(now, readReg, writeReg)) ++recoveries;
            return 0;
        }
        if (now - last < (irqLow || draining || errors ? 20u : 200u)) return 0;
        last = now;
        ++polls;
        int n = readReg(count);
        if (n < 0) return fault();
        n &= 15;
        if (n || irqLow || draining) {
            int flags = readReg(status);
            if (flags < 0) return fault();
            if ((flags & overflow) || n > 10) {
                ++overflows;
                ready = false;
                return -1;
            }
            if (!n && (flags & keyInterrupt) && !writeReg(status, keyInterrupt))
                return fault();
        }
        draining = n != 0;
        int key = n ? readReg(event) : 0;
        if (key < 0) return fault();
        errors = 0;
        return key;
    }
};
