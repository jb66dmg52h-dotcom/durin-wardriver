#pragma once
#include <stdint.h>
#include <string.h>
extern "C" {
#include "cluster.h"
}

// One check per selected peer. The caller authenticates frames and resolves the
// paired MAC, cluster and node before handing us a HELLO or OTA_STATUS.
struct NodeBootCheck {
    enum Result { WAIT, TRANSFER, CURRENT, VERIFIED, DIFFERENT, OFFLINE, UNCONFIRMED };
    uint32_t started, request = 0;
    uint64_t before = 0;
    bool heard = false, extended = false;

    explicit NodeBootCheck(uint32_t now = 0, uint64_t oldBoot = 0)
        : started(now), before(oldBoot) {}

    bool probe(uint64_t boot, uint32_t capabilities) const {
        return boot && boot != before && (capabilities & CL_CAP_BOOT_REPORT);
    }
    // Only called after the corresponding SYNC was queued successfully.
    Result synced(uint64_t boot, uint32_t capabilities, uint32_t seq) {
        heard = true;
        request = probe(boot, capabilities) ? seq : 0;
        extended = request && (capabilities & CL_CAP_BOOT_INFO);
        // Older nodes have the original five-byte transfer ACKs only. They
        // can be upgraded, but cannot prove a successful reboot.
        if (!before && !(capabilities & CL_CAP_BOOT_REPORT))
            return TRANSFER;
        return WAIT;
    }
    bool matches(const cl_msg &m, uint64_t boot, uint64_t session) const {
        return request && boot && boot != before && session && m.boot == boot &&
               m.session == session && m.type == CL_OTA_STATUS && m.ack == request &&
               m.length == (extended ? CL_BOOT_INFO_BYTES : CL_BOOT_REPORT_BYTES);
    }
    Result report(const cl_msg &m, uint64_t boot, uint64_t session, const uint8_t *elf) {
        if (!matches(m, boot, session)) return WAIT;
        request = 0;
        if (m.payload[0] != CL_BOOT_VALID)
            return WAIT;
        bool same = memcmp(m.payload + 1, elf, 32) == 0;
        if (before)
            return same ? VERIFIED : DIFFERENT;
        return same ? CURRENT : TRANSFER;
    }
    Result timeout(uint32_t now) const {
        if (now - started < (before ? 35000u : 30000u))
            return WAIT;
        return before || heard ? UNCONFIRMED : OFFLINE;
    }
};
