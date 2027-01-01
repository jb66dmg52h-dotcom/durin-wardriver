#include "adv_keypad.h"
#include "display_bands.h"
#include "node_boot_check.h"
#include "node_panel.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <deque>

static void checkBoot() {
    using B = NodeBootCheck;
    constexpr uint32_t cap = CL_CAP_BOOT_REPORT;
    static_assert(!(cap & (CL_SYNC_CAP_HEALTH | CL_2G_NODE_MASK)), "independent capability");
    uint8_t target[32] = {7};
    cl_msg m = {};
    m.type = CL_OTA_STATUS;
    m.length = CL_BOOT_REPORT_BYTES;
    m.ack = 42;
    m.boot = 9;
    m.session = 11;
    m.payload[0] = CL_BOOT_VALID;
    memcpy(m.payload + 1, target, 32);

    B legacy;
    assert(legacy.timeout(29999) == B::WAIT && legacy.timeout(30000) == B::OFFLINE);
    assert(!legacy.probe(9, 0));
    assert(legacy.synced(9, 0, 42) == B::TRANSFER);
    B first;
    assert(first.probe(9, cap));
    assert(first.synced(9, cap, 42) == B::WAIT);
    assert(first.report(m, 9, 11, target) == B::CURRENT); // No erase or retransmit.
    assert(first.report(m, 9, 11, target) == B::WAIT); // Consumed.
    assert(first.synced(9, cap, 42) == B::WAIT);
    m.payload[32] ^= 1;
    assert(first.report(m, 9, 11, target) == B::TRANSFER);
    m.payload[32] ^= 1;

    // The same post-boot check runs after END ACK, lost ACK, or new HELLO.
    B extended;
    assert(extended.synced(9, cap | CL_CAP_BOOT_INFO, 42) == B::WAIT);
    assert(extended.report(m, 9, 11, target) == B::WAIT); // No short reply to an info request.
    m.length = CL_BOOT_INFO_BYTES;
    assert(extended.report(m, 9, 11, target) == B::CURRENT);
    assert(extended.report(m, 9, 11, target) == B::WAIT);
    m.length = CL_BOOT_REPORT_BYTES;

    B verify(50, 9);
    assert(!verify.probe(9, cap));
    assert(verify.synced(9, cap, 42) == B::WAIT);
    assert(verify.report(m, 9, 11, target) == B::WAIT);
    assert(verify.probe(10, cap));
    m.boot = 10;
    m.session = 12;
    assert(verify.synced(10, cap, 43) == B::WAIT);
    assert(verify.report(m, 10, 12, target) == B::WAIT); // Old SYNC.
    m.ack = 43;
    assert(verify.report(m, 11, 12, target) == B::WAIT);
    assert(verify.report(m, 10, 13, target) == B::WAIT);
    m.length = 5;
    assert(verify.report(m, 10, 12, target) == B::WAIT);
    m.length = CL_BOOT_REPORT_BYTES;
    m.payload[0] = CL_BOOT_UNVERIFIED;
    assert(verify.report(m, 10, 12, target) == B::WAIT);
    m.payload[0] = CL_BOOT_VALID;
    assert(verify.report(m, 10, 12, target) == B::WAIT);
    m.ack = 44;
    assert(verify.synced(10, cap, 44) == B::WAIT);
    assert(verify.report(m, 10, 12, target) == B::VERIFIED);
    B rollback(50, 9);
    m.payload[1] ^= 1;
    assert(rollback.synced(10, cap, 44) == B::WAIT);
    assert(rollback.report(m, 10, 12, target) == B::DIFFERENT);
    B missing(UINT32_MAX - 5000u, 9);
    assert(missing.synced(10, 0, 45) == B::WAIT);
    assert(missing.timeout(29998) == B::WAIT);
    assert(missing.timeout(29999) == B::UNCONFIRMED);
    B silent;
    assert(silent.synced(9, cap, 1) == B::WAIT);
    assert(silent.timeout(30000) == B::UNCONFIRMED);
    puts("Boot check PASS: legacy, skip, pending, replay, changed image, lost report, wrap");
}

static void checkDisplay() {
    DisplayBands bands;
    static_assert(sizeof(bands) <= 80, "no second canvas");
    uint8_t pixels[240 * 135] = {};
    uint16_t palette[256] = {}, panel[240 * 135] = {};
    for (unsigned i = 0; i < 256; ++i) palette[i] = i * 257;
    unsigned calls = 0;
    auto draw = [&](int y, int height, uint8_t *source, uint16_t *colors) {
        assert(y >= 0 && height > 0 && y + height <= 135 && source == pixels + y * 240);
        for (int i = 0; i < height * 240; ++i)
            panel[y * 240 + i] = colors[source[i]];
        ++calls;
    };
    auto render = [&](uint32_t now, bool force = false) {
        calls = 0;
        unsigned rows = bands.present(now, force, pixels, palette, draw);
        for (unsigned i = 0; i < sizeof(pixels); ++i)
            assert(panel[i] == palette[pixels[i]]);
        return rows;
    };
    unsigned unchanged = 0, ticking = 0;
    for (unsigned t = 0; t < 10000; t += 250)
        unchanged += render(t);
    assert(unchanged == 2 * 135);
    bands.invalidate();
    for (unsigned t = 0; t < 10000; t += 250) {
        ++pixels[0];
        ticking += render(t);
    }
    assert(ticking == 2 * 135 + 38 * 9);
    ++pixels[240 * 9];
    ++pixels[240 * 18];
    ++pixels[sizeof(pixels) - 1];
    assert(render(9800) == 27 && calls == 2);
    ++palette[0];
    assert(render(9801) == 135 && calls == 1);
    assert(render(9802) == 0 && !calls);
    assert(render(UINT32_MAX - 100, true) == 135);
    assert(render(4898) == 0);
    assert(render(4899) == 135);
    uint32_t seed = 24;
    for (unsigned t = 0; t < 400; ++t) {
        for (unsigned n = 0; n < t % 21; ++n) {
            seed = seed * 1664525u + 1013904223u;
            ++pixels[seed % sizeof(pixels)];
        }
        if (t % 17 == 0) ++palette[t % 256];
        if (t % 73 == 0) bands.invalidate();
        render(5000 + t * 250, t % 59 == 0);
    }
    printf("Display PASS: 40 frames full=%u static=%u single_band=%u bytes, cache=%u bytes\n",
           40u * 135 * 480, unchanged * 480, ticking * 480, static_cast<unsigned>(sizeof(bands)));
}

static void checkKeys() {
    AdvKeypad k;
    std::deque<int> fifo;
    int flags = 0, badReg = -1;
    bool writeOk = true;
    unsigned reads = 0, writes = 0;
    auto read = [&](int reg) {
        ++reads;
        if (reg == badReg) return -1;
        if (reg == 2) return flags;
        if (reg == 3) return (int)fifo.size();
        assert(reg == 4);
        if (fifo.empty()) return 0;
        int key = fifo.front();
        fifo.pop_front();
        return key;
    };
    auto write = [&](int reg, int value) {
        ++writes;
        if (!writeOk) return false;
        if (reg == 2) flags &= ~value;
        return true;
    };
    auto tick = [&](uint32_t now, bool irq = false) {
        return k.poll(now, irq, read, write);
    };
    assert(k.begin(0, read, write));
    reads = writes = 0;
    for (unsigned t = 1; t <= 10000; ++t) assert(!tick(t));
    assert(reads == 50 && !writes);
    printf("Keyboard idle 10 s: %u count reads, %u clears\n", reads, writes);
    fifo = {0x81, 0x01};
    flags = 1;
    assert(tick(10020, true) == 0x81 && flags == 1);
    assert(tick(10040) == 1 && flags == 1);
    assert(tick(10060) == 0 && !flags);
    fifo = {0x82};
    assert(!tick(10100) && tick(10260) == 0x82); // Missed line.
    flags = 1;
    writeOk = false;
    assert(tick(10280, true) < 0);
    badReg = 3;
    assert(tick(10300) < 0);
    assert(tick(10320) < 0 && !k.ready);
    writes = 0;
    assert(!tick(12319) && !writes);
    assert(!tick(12320) && writes == 1 && !k.ready);
    writeOk = true;
    badReg = -1;
    fifo = {0x8d}; // No stale key after reinitialization.
    assert(!tick(14320) && k.ready && fifo.empty() && k.recoveries == 1);
    flags = 9;
    fifo = {0x83};
    assert(tick(14340, true) < 0 && !k.ready && k.overflows == 1);
    assert(!tick(16340) && k.ready && flags == 0 && fifo.empty());
    assert(k.begin(UINT32_MAX - 10, read, write));
    badReg = 4;
    fifo = {0x84};
    assert(tick(9, true) < 0);
    badReg = -1;
    assert(tick(29, true) == 0x84 && k.faults == 4);
    puts("Keypad PASS: IRQ, fallback, overflow, read/write failure, timed recovery, wrap");
}

static void checkNodePanel() {
    uint8_t id = 9;
    for (const char *bad : {"", "0", "5", "12", "-1", "all", "ALL ", "1x", "1 "})
        assert(!nodePanel::target(bad, id) && id == 9);
    assert(nodePanel::target("4", id) && id == 4);
    assert(nodePanel::target("ALL", id) && !id);
    AdvNodeDetail d = {};
    char line[39];
    d.node = 4;
    d.firmware = NodeFirmware::Legacy;
    d.ageMs = UINT32_MAX;
    nodePanel::row(line, d, true, true);
    assert(strstr(line, ">N4") && strstr(line, "WAIT") && strstr(line, "LEGACY"));
    d.online = d.hasHealth = d.hasInfo = true;
    d.queueDrops = d.sendErrors = d.discarded = UINT32_MAX;
    strcpy(d.info.version, "0.4.2-long-version-for-testing");
    d.firmware = NodeFirmware::Unconfirmed;
    d.tripSaved = UINT32_MAX;
    nodePanel::row(line, d, false, true);
    assert(strstr(line, "UP") && strstr(line, "0.4.2") && strstr(line, "UNKNOWN"));
    assert(nodePanel::warning(d) && strlen(line) <= 38 && strstr(line, "4294967295"));
    assert(strstr(nodePanel::guide(d, false, false), "unconfirmed"));
    assert(strstr(nodePanel::guide(d, false, true), "Reading"));
    assert(strstr(nodePanel::guide(d, true, false), "stop"));
    for (unsigned i = 0; i <= static_cast<unsigned>(NodeFirmware::Auxiliary); ++i) {
        d.firmware = static_cast<NodeFirmware>(i);
        const auto *tip = nodePanel::guide(d, false, false);
        assert(*tip && strlen(tip) <= 38);
        if (d.firmware == NodeFirmware::Different) assert(strstr(tip, "Other build"));
        if (d.firmware == NodeFirmware::Current) assert(strstr(tip, "no update"));
        if (d.firmware == NodeFirmware::Failed) assert(strstr(tip, "retry"));
        d.node = 5;
        assert(strstr(nodePanel::guide(d, false, false, false), "no C5"));
        d.node = 4;
    }
    d = {};
    d.node = 5;
    d.firmware = NodeFirmware::Auxiliary;
    d.ageMs = UINT32_MAX;
    assert(strstr(nodePanel::guide(d, false, false), "No contact"));
    assert(!strcmp(nodePanel::link(d, true), "WAIT"));
    d.ageMs = 7600;
    assert(strstr(nodePanel::guide(d, true, false), "quiet"));
    nodePanel::row(line, d, true, true);
    assert(strstr(line, "LOST") && strstr(line, "AUX"));
    d.ageMs = 500;
    d.online = true;
    assert(strstr(nodePanel::guide(d, true, false), "no row reports"));
    d.batches = 1; // Prior link statistics never stand in for this trip.
    assert(strstr(nodePanel::guide(d, true, false), "NODE MODE"));
    assert(strstr(nodePanel::lastResult(d), "No row reports"));
    const char *results[] = {"", "waiting", "saved", "duplicate", "GPS", "SD error", "busy"};
    for (uint8_t code = CL_QUEUED; code <= CL_WRITER_FULL; ++code) {
        d.tripOutcome = code;
        assert(strlen(nodePanel::lastResult(d)) <= 38);
        assert(strstr(nodePanel::lastResult(d), results[code]));
    }
    d.tripReports = 3;
    assert(strstr(nodePanel::guide(d, true, false), "none saved"));
    d.tripSaved = 2;
    assert(strstr(nodePanel::guide(d, true, false), "Rows saved"));
    nodePanel::row(line, d, true, true);
    assert(strstr(line, ">N5 UP") && strstr(line, " 2 ") && strstr(line, "AUX"));
    puts("Node panel PASS: targets, confirmed trip rows, AUX link and guidance");
}

int main() {
    checkNodePanel();
    checkBoot();
    checkDisplay();
    checkKeys();
}
