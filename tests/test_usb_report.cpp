#include "usb_report.h"
#include <cassert>
#include <cstdio>
#include <string>

// Pretend to unplug the console at any byte boundary, including in a node row.
namespace {
std::string wire;
size_t limit = SIZE_MAX;
bool disconnected = false;

bool sendLine(const uint8_t *data, size_t size) {
    assert(!disconnected);
    assert(size && size <= 448 && data[size - 1] == '\n');
    size_t available = limit - wire.size();
    if (size > available) {
        disconnected = true;
        size = available;
    }
    wire.append(reinterpret_cast<const char *>(data), size);
    return !disconnected;
}

void reset(size_t bytes = SIZE_MAX) {
    wire.clear();
    limit = bytes;
    disconnected = false;
}

void testReports(bool emit) {
    using namespace usbReport;
    for (unsigned flags = 0; flags < 8; ++flags) {
        const char *reason = blocked(flags & 1, flags & 2, flags & 4);
        if (!flags) assert(!reason);
        else assert(reason && std::string(reason) == (flags & 1 ? "RECORDING" : flags & 2 ? "FINISHING" : "BUSY"));
    }
    Output out(sendLine);
    triplog::Report trip{};
    trip.state = triplog::State::Complete;
    trip.slot = trip.count = 1;
    trip.values = {42, 123, 4, 1, 2, 1, 0, 5, 3, 1, false, true};
    Hardware hw{1, 3950, 87100, 32768, 60416, true, 98, 14, 1856, 21900, 4000000, 4,
                3400, true, 52, 0, 0, 0, true, true};
    AdvNodeUpdateStatus status{};
    AdvNodeDetail peers[5] = {};
    for (unsigned i = 0; i < 5; ++i) {
        auto &p = peers[i];
        p.node = uint8_t(i + 1);
        p.firmware = i == 4 ? NodeFirmware::Auxiliary : NodeFirmware::Current;
        p.hasInfo = p.hasHealth = i < 4;
        p.sendErrors = p.queueDrops = p.discarded = p.retries = p.duplicates = p.batchDuplicates = UINT32_MAX;
        p.infoAgeMs = p.info.uptime_s = p.info.free_heap = p.info.min_heap = UINT32_MAX;
        strcpy(p.info.version, "0.4.2");
    }
    status.inventory = true;
    status.completed = status.current = 4;
    for (const char *v : {"", "dev", "0", "1.", "1..2", "1.2.3.4", "0.4.2-dev", "1000.20"})
        assert(!numericVersion(v, strlen(v) + 1));
    assert(numericVersion("0.54", 5) && numericVersion("0.4.2", 6) && !numericVersion("0.4.2", 5));
    strcpy(peers[1].info.version, "PRIVATE");
    Session session{0x0123abcd};
    auto snapshot = [&]() {
        return session.snapshot(out, trip, hw, "0.54", false, status, peers, 5);
    };
    assert(snapshot());
    std::string expected = wire;
    assert(expected.find("ADV_REPORT v=1 boot=0123abcd seq=1\nADV_TRIP ") == 0);
    assert(expected.find("\nADV_HW reset=1 battery_mv=3950 heap=87100") != std::string::npos);
    assert(expected.find("\nADV_NODES adv=0.54 link=0 active=0 inventory=1 paired=5") != std::string::npos);
    assert(expected.find("\nADV_NODE id=5 online=0 build=AUX") != std::string::npos);
    assert(expected.find("batch_duplicates=4294967295 version=0.4.2") != std::string::npos);
    assert(expected.find("\nADV_END v=1 boot=0123abcd seq=1\n") != std::string::npos);
    assert(expected.find("PRIVATE") == std::string::npos && expected.find(" version=-- age_s=") != std::string::npos);
    assert(expected.size() < 8192);
    reset();
    assert(out.nodes("0.54", false, status, peers, 5));
    assert(wire.find(" version=PRIVATE ") != std::string::npos); // Standalone !NODE_STATUS is unchanged.

    reset();
    ++hw.frames;
    assert(snapshot());
    assert(wire.find("ADV_REPORT v=1 boot=0123abcd seq=2\n") == 0);
    if (emit) {
        std::printf("Before\n%sAfter\n%s", expected.c_str(), wire.c_str());
        return;
    }
    --hw.frames;
    for (size_t n = 0; n < expected.size(); ++n) {
        session.sequence = 0;
        reset(n);
        assert(!snapshot() && disconnected && session.sequence == 1);
        assert(wire == expected.substr(0, n));
    }
    reset();
    assert(snapshot() && session.sequence == 2);
    reset();
    Session last{0, UINT32_MAX - 1};
    assert(last.snapshot(out, {}, {}, "0.54", false, {}, nullptr, 0));
    assert(wire.find("boot=00000000 seq=4294967295") != std::string::npos);
    assert(wire.find("state=EMPTY") != std::string::npos && wire.find("paired=0") != std::string::npos);
    reset();
    assert(last.snapshot(out, {}, {}, "0.54", false, {}, nullptr, 0));
    assert(wire == "ADV_REPORT error=UNAVAILABLE\n");
    reset();
    assert(session.snapshot(out, {}, {}, "0.54", false, status, peers, 6));
    assert(wire == "ADV_REPORT error=UNAVAILABLE\n");
    reset();
    assert(!out.print("%s", std::string(448, 'a').c_str()) && wire.empty());
    std::printf("USB reports passed five peers, %u cable cuts, refusal cases and sequence limits\n", unsigned(expected.size()));
}
} // namespace

int main(int argc, char **argv) {
    testReports(argc == 2 && std::string(argv[1]) == "--emit");
}
