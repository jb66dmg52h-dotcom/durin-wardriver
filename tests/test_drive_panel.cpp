#include "drive_panel.h"
#include <cassert>
#include <cstring>
#include <cstdio>
#include <initializer_list>

using namespace drivePanel;
using triplog::State;

int main() {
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
    view = home(s, r);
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
    assert(!strcmp(home(s, r).value, "2") && !strcmp(home(s, r).nodes, "SOLO"));
    s.recording = s.bluetooth = false;
    r.state = State::Finishing;
    assert(strstr(home(s, r).hint, "Keep card"));
    r.state = State::Complete;
    assert(!strcmp(home(s, r).label, "LAST AP ROWS"));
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
                        assert(!strcmp(home(stopped, report).state, v.title));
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
                t.nodes = t.gpsRows = t.rows = n;
                if (st.bluetooth) { t.bt = n; t.nodes = 0; }
                else t.ap = n;
                auto v = home(st, report);
                assert(strlen(v.nodes) * 6 <= 98 && strlen(v.hint) <= 38);
                assert(strlen(v.label) * 6 <= 140);
                assert(strlen(v.state) * (strlen(v.state) <= 11 ? 12 : 6) <= 136);
                assert(strlen(v.value) == digits && digits * 6 * countSize(digits) <= 140);
                assert(!strcmp(v.gps, "100%") && strlen(v.fromNodes) <= 10);
                ++cases;
            }
        }
    }
    printf("Dashboard passed %u state and text width cases\n", cases);
}
