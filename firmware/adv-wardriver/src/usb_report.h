#pragma once
#include "node_panel.h"
#include "trip_summary.h"
#include <stdarg.h>

// The combined report and the individual USB commands use identical lines.
// Write each complete line once. A short USB write must never earn an end marker.
namespace usbReport {

struct Hardware {
    uint32_t reset, batteryMv, heap, largest, minimum;
    bool canvas;
    uint32_t frames, skipped, rows, presentMaxUs, sdHz, flushes, flushMaxUs;
    bool keypad;
    uint32_t polls, errors, overflows, recoveries;
    bool writer, inbox;
};

// Custom node builds may carry operator-chosen labels. Only include
// dotted numeric versions in the shareable block, retaining memory and age.
inline bool numericVersion(const char *text, size_t capacity) {
    unsigned parts = 1, digits = 0;
    for (size_t i = 0; i < capacity; ++i) {
        char c = text[i];
        if (!c) return parts >= 2 && digits != 0;
        if (c == '.' && digits && parts < 3) {
            ++parts;
            digits = 0;
        } else if (c < '0' || c > '9' || ++digits > 3) {
            return false;
        }
    }
    return false;
}

class Output {
    char line[448];
    bool (*send)(const uint8_t *, size_t);

    bool finish(int length) {
        if (length <= 0 || size_t(length) >= sizeof(line)) return false;
        line[length] = '\n';
        return send(reinterpret_cast<const uint8_t *>(line), size_t(length) + 1);
    }

  public:
    explicit Output(bool (*writeLine)(const uint8_t *, size_t)) : send(writeLine) {}

    bool print(const char *format, ...) __attribute__((format(printf, 2, 3))) {
        va_list args;
        va_start(args, format);
        int n = vsnprintf(line, sizeof(line), format, args);
        va_end(args);
        return finish(n);
    }

    bool trip(const triplog::Report &r) {
        return triplog::formatReport(r, line, sizeof(line)) && finish(int(strlen(line)));
    }

    bool hardware(const Hardware &h) {
        return print("ADV_HW reset=%u battery_mv=%u heap=%u largest=%u minimum=%u "
                     "canvas=%u frames=%u skipped=%u rows=%u present_max_us=%u "
                     "sd_hz=%u flushes=%u flush_max_us=%u keypad=%u polls=%u "
                     "errors=%u overflows=%u recoveries=%u writer=%u inbox=%u",
                     unsigned(h.reset), unsigned(h.batteryMv), unsigned(h.heap), unsigned(h.largest),
                     unsigned(h.minimum), h.canvas, unsigned(h.frames), unsigned(h.skipped),
                     unsigned(h.rows), unsigned(h.presentMaxUs), unsigned(h.sdHz), unsigned(h.flushes),
                     unsigned(h.flushMaxUs), h.keypad, unsigned(h.polls), unsigned(h.errors),
                     unsigned(h.overflows), unsigned(h.recoveries), h.writer, h.inbox);
    }

    bool nodes(const char *version, bool link, const AdvNodeUpdateStatus &status,
               const AdvNodeDetail *rows, uint8_t count, bool numericOnly = false) {
        if (count > 5 || !print("ADV_NODES adv=%s link=%u active=%u inventory=%u paired=%u "
                                "completed=%u failed=%u match=%u other=%u legacy=%u",
                                version, link, status.active, status.inventory, count, status.completed,
                                status.failed, status.current, status.different, status.legacy)) return false;
        for (unsigned i = 0; i < count; ++i) {
            const auto &d = rows[i];
            int n = snprintf(line, sizeof(line),
                "ADV_NODE id=%u online=%u build=%s error=%u health=%u "
                "send_errors=%lu drops=%lu discarded=%lu retries=%lu duplicates=%lu batch_duplicates=%lu",
                d.node, d.online, nodePanel::state(d.firmware), d.error, d.hasHealth,
                (unsigned long)d.sendErrors, (unsigned long)d.queueDrops, (unsigned long)d.discarded,
                (unsigned long)d.retries, (unsigned long)d.duplicates, (unsigned long)d.batchDuplicates);
            if (n <= 0 || size_t(n) >= sizeof(line)) return false;
            if (d.hasInfo) {
                const auto &label = d.info.version;
                const char *reported = numericOnly && !numericVersion(label, sizeof(label)) ? "--" : label;
                int extra = snprintf(line + n, sizeof(line) - n,
                    " version=%.*s age_s=%lu uptime_s=%lu free=%lu minimum=%lu reset=%u",
                    int(sizeof(label)), reported, (unsigned long)(d.infoAgeMs / 1000),
                    (unsigned long)d.info.uptime_s, (unsigned long)d.info.free_heap,
                    (unsigned long)d.info.min_heap, d.info.reset_reason);
                if (extra <= 0 || size_t(extra) >= sizeof(line) - n) return false;
                n += extra;
            }
            if (!finish(n)) return false;
        }
        return true;
    }
};

// A fresh marker per boot, never persisted or derived from a device ID.
// The counter is consumed even if the USB cable is pulled partway through.
struct Session {
    uint32_t boot;
    uint32_t sequence = 0;

    bool snapshot(Output &out, const triplog::Report &trip, const Hardware &hw,
                  const char *version, bool link, const AdvNodeUpdateStatus &status,
                  const AdvNodeDetail *rows, uint8_t count) {
        if (sequence == UINT32_MAX || count > 5) return out.print("ADV_REPORT error=UNAVAILABLE");
        ++sequence;
        return out.print("ADV_REPORT v=1 boot=%08lx seq=%lu", (unsigned long)boot, (unsigned long)sequence)
            && out.trip(trip)
            && out.hardware(hw)
            && out.nodes(version, link, status, rows, count, true)
            && out.print("ADV_END v=1 boot=%08lx seq=%lu", (unsigned long)boot, (unsigned long)sequence);
    }
};

inline const char *blocked(bool recording, bool finishing, bool busy) {
    if (recording) return "RECORDING";
    if (finishing) return "FINISHING";
    if (busy) return "BUSY";
    return nullptr;
}

} // namespace usbReport
