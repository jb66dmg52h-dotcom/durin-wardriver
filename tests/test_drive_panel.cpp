#include "drive_panel.h"
#include <cassert>
#include <cstring>
#include <cstdio>
#include <initializer_list>

using namespace drivePanel;
using triplog::State;

void animatedTotals() {
    Motion motion;
    const uint32_t start = UINT32_MAX - 200;
    // The first displayed count is a baseline, not a burst of new writes.
    assert(!motion.frame(start, 80, true).bars);
    for (unsigned i = 0; i < 32; ++i) {
        auto f = motion.frame(start + 125 * (i + 1), 81, true);
        assert(f.x <= 82 && f.bars == (i < 5 ? 5 - i : 0));
    }
    assert(motion.frame(5000, 83, true).bars == 5);
    assert(!motion.frame(5100, 0, true).bars);
    assert(!motion.frame(5200, 99, false).bars && !motion.primed);
    assert(!motion.frame(5400, 120, true).bars);
    for (uint32_t i = 0; i < 2048; ++i) {
        auto frame = motion.frame(8192 + i, 120, true);
        assert(frame.x <= 82 && !frame.bars);
        if (i == 0) assert(!frame.x);
        if (i == 1024) assert(frame.x == 82);
    }
}

int main() {
    animatedTotals();
    Status s{false, false, true, false, true, false, false, false, true, 0, 4};
    triplog::Report r{};
    auto view = home(s, r);
    assert(!strcmp(view.state, "STOPPED") && !strcmp(view.nodes, "4 PAIRED"));
    assert(!strcmp(view.value, "0") && !strcmp(view.gps, "--"));
    assert(strstr(view.hint, "R start"));
    s.recording = s.link = true;
    s.online = 4;
    r.state = State::Live;
    r.values.ap = 28;
    r.values.nodes = 21;
    r.values.bt = 2;
    r.values.rows = 30;
    r.values.gpsRows = 27;
    r.values.mesh = 5;
    r.values.duplicates = 17;
    r.values.files = 1;
    view = home(s, r);
    assert(!view.bluetooth && !strcmp(view.other, "2"));
    assert(!strcmp(view.mesh, "5") && !strcmp(view.duplicates, "17"));
    assert(!strcmp(view.rows, "30") && !strcmp(view.files, "1"));
    assert(!strcmp(view.value, "28") && !strcmp(view.fromNodes, "21"));
    assert(!strcmp(view.gps, "90%") && !strcmp(view.nodes, "4/4 NODES"));
    assert(!strcmp(view.label, "AP ROWS") && view.nodeTone == Tone::Good);
    s.online = 3;
    assert(strstr(home(s, r).hint, "check nodes"));
    s.gps = false;
    assert(strstr(home(s, r).hint, "GPS"));
    s.sdError = true;
    assert(home(s, r).stateTone == Tone::Fault && strstr(home(s, r).hint, "stop"));
    s.sdError = false;
    r.values.writeError = true;
    assert(home(s, r).stateTone == Tone::Fault);
    r.values.writeError = false;
    s.bluetooth = true;
    view = home(s, r);
    assert(view.bluetooth && !strcmp(view.value, "2") && !strcmp(view.other, "28"));
    assert(!strcmp(view.nodes, "SOLO") && !strcmp(view.rows, "30"));
    s.recording = s.bluetooth = false;
    r.state = State::Finishing;
    assert(strstr(home(s, r).hint, "Keep card"));
    r.state = State::Complete;
    view = home(s, r);
    assert(!strcmp(view.label, "AP ROWS") && !strcmp(view.state, "STOPPED"));
    assert(strstr(view.hint, "R new trip") && strstr(view.hint, "8 history"));
    for (auto counter : {view.value, view.fromNodes, view.rows, view.files, view.mesh,
                         view.other, view.duplicates}) assert(!strcmp(counter, "0"));
    assert(!strcmp(view.gps, "--") && r.values.ap == 28); // History stays intact.
    s.bluetooth = true;
    assert(!strcmp(home(s, r).label, "BT ROWS"));
    s.bluetooth = false;
    r.values.writeError = true;
    assert(!strcmp(home(s, r).label, "LAST AP ROWS"));
    assert(!strcmp(home(s, r).value, "28"));
    r.values.writeError = false;
    r.state = State::Interrupted;
    assert(strstr(home(s, r).hint, "interrupted"));
    r.historyError = true;
    assert(strstr(home(s, r).hint, "history"));
    s.sd = false;
    assert(strstr(home(s, r).hint, "card"));

    // A finalized summary does not imply the data was saved without errors.
    for (bool damaged : {false, true}) {
        for (bool failed : {false, true}) {
            for (uint32_t n : {0u, 1u, UINT32_MAX}) {
                for (auto state : {State::Empty, State::Live, State::Finishing,
                                   State::Complete, State::Interrupted, State::Unsaved}) {
                    triplog::Report report{};
                    report.state = state;
                    report.historyError = damaged;
                    report.values.writeError = failed;
                    report.values.rows = n;
                    const auto v = result(report);
                    assert(strlen(v.title) <= 15 && strlen(v.detail) <= 38);
                    const bool saved = state == State::Complete && !failed && !damaged;
                    assert((!strcmp(v.title, "SAVED")) == saved);
                    if (state == State::Finishing) assert(!strcmp(v.title, "FINISHING"));
                    if (state == State::Interrupted) assert(!strcmp(v.title, "INTERRUPTED"));
                    if (state == State::Unsaved || (state == State::Complete && failed)) {
                        assert(!strcmp(v.title, n ? "PARTIALLY SAVED" : "SAVE FAILED"));
                        assert(v.tone == (n ? Tone::Alert : Tone::Fault));
                    }
                    if (state == State::Complete || state == State::Unsaved ||
                        state == State::Finishing || state == State::Interrupted) {
                        Status stopped{false, false, true, false, false, false, false, false, true, 0, 0};
                        assert(!strcmp(home(stopped, report).state, saved ? "STOPPED" : v.title));
                    }
                    for (auto code : {drive::Check::Ready, drive::Check::Busy, drive::Check::Draining,
                                      drive::Check::NoCard, drive::Check::Capacity, drive::Check::LowSpace,
                                      drive::Check::Verify, drive::Check::Journal, drive::Check::Writer}) {
                        for (bool boot : {false, true}) {
                            const auto c = check(code, boot, report);
                            assert(strlen(c.title) <= 19 && strlen(c.note) <= 38 && strlen(c.keys) <= 38);
                            if (boot) assert(!strstr(c.title, "READY"));
                            if (state == State::Finishing) assert(!strcmp(c.title, "FINISHING"));
                            if (state == State::Interrupted || state == State::Unsaved ||
                                (state == State::Complete && failed)) {
                                assert(!strcmp(c.note, v.title) && strstr(c.keys, "8 review"));
                            }
                        }
                    }
                }
            }
        }
    }
    unsigned cases = 0;
    for (unsigned mask = 0; mask < 1024; ++mask) {
        for (auto state : {State::Empty, State::Live, State::Finishing, State::Complete, State::Interrupted, State::Unsaved}) {
            for (unsigned digits = 1; digits <= 10; ++digits) {
                uint32_t n = 1;
                for (unsigned i = 1; i < digits; ++i) n *= 10;
                if (digits == 10) n = UINT32_MAX;
                Status st{state == State::Live, bool(mask&1), bool(mask&2), bool(mask&4),
                          bool(mask&8), bool(mask&16), bool(mask&32), bool(mask&64), bool(mask&128),
                          uint8_t(mask%6), 5};
                triplog::Report report{};
                report.state = state;
                report.historyError = bool(mask&256);
                auto &t = report.values;
                t.writeError = bool(mask&512);
                t.nodes = t.gpsRows = t.rows = t.mesh = t.duplicates = t.files = n;
                if (st.bluetooth) { t.bt = n; t.nodes = 0; }
                else t.ap = n;
                auto v = home(st, report);
                assert(strlen(v.nodes) * 6 <= 98 && strlen(v.hint) <= 38);
                assert(strlen(v.storage) <= 6);
                const bool clean = st.sd && !st.sdError && !report.historyError &&
                                   !t.writeError && state != State::Unsaved;
                assert((!strcmp(v.storage, "SD OK")) == clean);
                assert((v.storageTone == Tone::Good) == clean);
                assert(strlen(v.label) * 6 <= 96);
                assert(strlen(v.state) * (strlen(v.state) <= 11 ? 12 : 6) <= 136);
                const bool fresh = clean && state == State::Complete;
                unsigned width = fresh ? 1 : digits;
                assert(strlen(v.value) == width && width * 6 * countSize(width) <= 96);
                assert(strlen(v.rows) == width && strlen(v.mesh) == width);
                assert(strlen(v.duplicates) == width && strlen(v.files) == width);
                assert(strlen(v.other) <= 10 && strlen(v.rows) * 6 <= 60);
                assert(!strcmp(v.gps, fresh ? "--" : "100%") && strlen(v.fromNodes) <= 10);
                ++cases;
            }
        }
    }
    printf("Dashboard passed %u state and text width cases\n", cases);
}
