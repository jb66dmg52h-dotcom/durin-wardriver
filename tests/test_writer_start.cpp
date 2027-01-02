#include "drive_check.h"
#include "../firmware/adv-wardriver/src/node_writer.cpp"
#include <cstdio>

// No scheduler, hardware or filesystem is needed for these failure paths.
NodeResult persistNodeRow(const char *, NodeWrite &, JournalStamp *) { return CL_SD_ERROR; }

static void workerStartup() {
    NodeWrite j{};
    for (int failure = 1; failure <= 3; ++failure) {
        allocations = 0;
        failAt = failure;
        failTask = failure == 3;
        assert(!nodeWriterStart());
        assert(!liveQueues && !tasks && !nodeWriterOffer(j) && !nodeWriterPoll(j));
    }
    failAt = 0;
    failTask = false;
    allocations = 0;
    assert(nodeWriterStart() && nodeWriterStart());
    assert(allocations == 2 && liveQueues == 2 && tasks == 1 && nodeWriterOffer(j));
    vQueueDelete(jobs);
    vQueueDelete(results);
    jobs = results = nullptr;
    running = false;
    puts("Writer PASS: both queue failures, task failure, leak-free retry and single worker");
}

static void checkDrive() {
    using drive::Check;
    assert(drive::space(0, 0) == Check::Capacity);
    assert(drive::space(12, 13) == Check::Capacity);
    assert(drive::space(drive::reserve, 1) == Check::LowSpace);
    assert(drive::space(drive::reserve + 1, 1) == Check::Ready);
    unsigned calls = 0;
    auto check = [&](Check fault, bool cluster = true) {
        calls = 0;
        return drive::run(fault == Check::Busy, fault == Check::Draining, cluster,
            [&]() { assert(++calls == 1); return fault != Check::NoCard; },
            [&]() { assert(++calls == 2); return fault == Check::LowSpace ? fault : Check::Ready; },
            [&]() { assert(++calls == 3); return fault != Check::Verify; },
            [&]() { assert(++calls == 4); return fault != Check::Journal; },
            [&]() { assert(++calls == 5); return fault != Check::Writer; });
    };
    assert(check(Check::Busy) == Check::Busy && !calls);
    assert(check(Check::Draining) == Check::Draining && !calls);
    assert(check(Check::NoCard) == Check::NoCard && calls == 1);
    assert(check(Check::LowSpace) == Check::LowSpace && calls == 2);
    assert(check(Check::Verify) == Check::Verify && calls == 3);
    assert(check(Check::Journal) == Check::Journal && calls == 4);
    assert(check(Check::Writer) == Check::Writer && calls == 5);
    assert(check(Check::Writer, false) == Check::Ready && calls == 4);
    assert(check(Check::Ready) == Check::Ready && calls == 5);
    puts("Pre-drive PASS: busy, draining, capacity, card test, recovery, solo and cluster");
}

int main() {
    workerStartup();
    checkDrive();
}
