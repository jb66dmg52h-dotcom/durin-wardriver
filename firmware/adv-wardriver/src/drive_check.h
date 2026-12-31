#pragma once
#include <stdint.h>

namespace drive {
constexpr uint64_t reserve = 16ULL * 1024 * 1024;

enum class Check { Ready, Busy, Draining, NoCard, Capacity, LowSpace, Verify, Journal, Writer };

inline const char *reason(Check result) {
    switch (result) {
    case Check::Ready:    return "READY";
    case Check::Busy:     return "BUSY";
    case Check::Draining: return "FINISHING WRITES";
    case Check::NoCard:   return "NO SD CARD";
    case Check::Capacity: return "SD SIZE ERROR";
    case Check::LowSpace: return "NEED 16 MIB FREE";
    case Check::Verify:   return "SD TEST FAILED";
    case Check::Journal:  return "SD RECOVERY FAILED";
    case Check::Writer:   return "NODE STORAGE OFF";
    }
    return "CHECK FAILED";
}

inline Check space(uint64_t total, uint64_t used) {
    if (!total || used > total) return Check::Capacity;
    return total - used >= reserve ? Check::Ready : Check::LowSpace;
}

// Only the idle ADV may mount or test the card. GPS, battery and peer presence
// are advisory. The node transport is optional for an intentional solo drive.
template <typename Mount, typename Capacity, typename Verify, typename Recover, typename Writer>
Check run(bool busy, bool pending, bool cluster, Mount mount, Capacity capacity,
          Verify verify, Recover recover, Writer writer) {
    if (busy) return Check::Busy;
    if (pending) return Check::Draining;
    if (!mount()) return Check::NoCard;
    Check available = capacity();
    if (available != Check::Ready) return available;
    if (!verify()) return Check::Verify;
    if (!recover()) return Check::Journal;
    if (cluster && !writer()) return Check::Writer;
    return Check::Ready;
}
} // namespace drive
