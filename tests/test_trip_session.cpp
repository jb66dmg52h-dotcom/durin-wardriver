#include "trip_archive.h"
#include "trip_session.h"
#include "drive_panel.h"
#include <cassert>
#include <map>
#include <string>

using namespace triplog;

namespace {
struct Card {
    std::map<std::string, std::string> data;
    bool fail = false;
    unsigned writes = 0;
    struct File {
        std::string *text;
        operator bool() const { return text != nullptr; }
        size_t size() const { return text->size(); }
        size_t read(uint8_t *p, size_t n) {
            assert(n == size());
            memcpy(p, text->data(), n);
            return n;
        }
        size_t write(const uint8_t *p, size_t n) {
            text->assign(reinterpret_cast<const char *>(p), n);
            return n;
        }
        void close() {}
    };
    bool exists(const char *path) const { return data.count(path); }
    File open(const char *path, const char *mode) {
        if (*mode == 'w') {
            if (fail) return {nullptr};
            ++writes;
        } else if (!exists(path)) return {nullptr};
        return {&data[path]};
    }
};
using Trips = Session<Archive>;

std::string line(const Report &report) {
    char buffer[320];
    assert(formatReport(report, buffer, sizeof(buffer)));
    return buffer;
}

void checkpointAndStop() {
    Card card;
    Trips trips;
    trips.mount(card);
    assert(!trips.count() && !trips.interrupted() && !card.writes);
    assert(trips.report({}).state == State::Empty);
    // Run across millis rollover and hardware counter rollover.
    constexpr uint64_t start = UINT32_MAX - 1000ULL;
    trips.begin(card, {start, UINT32_MAX, UINT32_MAX - 2, 0});
    assert(trips.live() && card.writes == 1);
    trips.row(Row::Wifi, true);
    trips.row(Row::Bluetooth, false);
    trips.row(Row::Node, true);
    trips.file();
    assert(!trips.due(start + 29999) && trips.due(start + 30000));
    Sample sample{start + 30000, 2, 4, 735};
    trips.service(card, sample, true);
    assert(card.writes == 1);
    trips.service(card, sample, false);
    trips.service(card, sample, false);
    assert(card.writes == 2);
    auto live = trips.report(sample);
    assert(line(live) == "ADV_TRIP v=1 state=LIVE slot=1 count=1 seconds=30 meters=735"
                         " ap=2 bt=1 nodes=1 mesh=3 duplicates=7 rows=3 gps_rows=2 files=1"
                         " write_error=0 history_error=0");
    assert(gpsPercent(live.values) == 66);

    Trips restart;
    restart.mount(card);
    assert(!restart.live() && restart.interrupted() && card.writes == 2);
    auto recovered = restart.report({});
    assert(recovered.values.seconds == 30 && recovered.values.rows == 3);
    assert(recovered.state == State::Interrupted && !recovered.values.complete);
    restart.service(card, sample, false);
    assert(card.writes == 2);

    sample.now += 2000;
    trips.writeFailed();
    trips.stop(sample);
    trips.service(card, sample, true);
    assert(trips.finishing() && !trips.live() && card.writes == 2);
    trips.begin(card, sample); // Can't start another trip while draining.
    trips.row(Row::Node, true);
    trips.row(Row::Wifi, true); // After stop, only a late node completion counts.
    trips.file();
    Sample idle{sample.now + 500000, 99, 99, 90000};
    trips.stop(idle);
    assert(trips.report(idle).state == State::Finishing);
    trips.service(card, idle, false);
    assert(card.writes == 3 && !trips.finishing());
    trips.row(Row::Node, true);
    trips.service(card, idle, false);
    assert(card.writes == 3);
    auto done = trips.report(idle);
    assert(done.values.complete);
    assert(line(done) == "ADV_TRIP v=1 state=COMPLETE slot=1 count=1 seconds=32 meters=735"
                         " ap=3 bt=1 nodes=2 mesh=3 duplicates=7 rows=4 gps_rows=3 files=1"
                         " write_error=1 history_error=0");
    restart.mount(card);
    assert(line(restart.report({})) == line(done));
    restart.clear();
    assert(!restart.count() && restart.report({}).state == State::Empty);
}

void historyAndErrors() {
    Card card;
    Trips trips;
    for (uint32_t i = 1; i <= 6; ++i) {
        trips.begin(card, {});
        trips.browse(true);
        assert(trips.report({}).slot == 1);
        trips.stop({1000 * i, 0, 0, i});
        trips.service(card, {}, false);
    }
    assert(trips.count() == 4);
    for (int i = 0; i < 10; ++i) trips.browse(true);
    assert(trips.report({}).values.seconds == 3 && trips.report({}).slot == 4);
    assert(trips.report({}, true).values.seconds == 6);
    trips.newest();
    trips.browse(true);
    trips.browse(false);
    trips.browse(false);
    assert(trips.report({}).slot == 1);
    trips.begin(card, {});
    trips.row(Row::Wifi, true);
    trips.service(card, {30000, 0, 0, 0}, false);
    card.fail = true;
    trips.row(Row::Wifi, true);
    trips.stop({31000, 0, 0, 0});
    trips.service(card, {}, false);
    assert(trips.historyError() && trips.report({}).state == State::Unsaved);
    assert(trips.report({}).values.rows == 2 && !trips.report({}).values.complete);
    trips.browse(true);
    assert(trips.report({}).values.seconds == 6); // Don't list the failed trip twice.
    trips.mount(card);
    assert(trips.interrupted() && trips.report({}).values.rows == 1);
    trips.begin(card, {}); // Failed start keeps the four older entries.
    trips.stop({81000, 0, 0, 0});
    trips.service(card, {}, false);
    assert(trips.count() == 5 && trips.report({}).state == State::Unsaved);
    trips.browse(true);
    assert(trips.report({}).state == State::Interrupted);
    Card other;
    trips.mount(other);
    assert(!trips.count() && !trips.historyError());
    trips.begin(other, {});
    other.fail = true;
    trips.service(other, {30000, 0, 0, 0}, false);
    assert(trips.historyError() && trips.summaryWriteFailed() && !trips.due(60000));
    trips.stop({});
    trips.service(other, {}, false);
    assert(trips.report({}).state == State::Unsaved);
}

void ejectAfterFailedSave() {
    Card card;
    Trips trip;
    trip.mount(card);
    trip.begin(card, {});
    trip.stop({});
    trip.service(card, {}, false);
    trip.begin(card, {});
    trip.row(Row::Wifi, true);
    trip.stop({1000, 0, 0, 0});
    card.fail = true;
    trip.service(card, {}, false);
    trip.browse(true);
    assert(trip.report({}).state == State::Complete);
    trip.ejected();
    const auto retained = trip.report({});
    assert(retained.count == 1 && retained.slot == 1);
    assert(retained.state == State::Unsaved && retained.values.rows == 1);
    assert(retained.values.seconds == 1 && trip.summaryWriteFailed());
    assert(!strcmp(drivePanel::result(retained).title, "PARTIALLY SAVED"));
    Card next;
    trip.mount(next);
    assert(!trip.count() && !trip.historyError());
    trip.begin(next, {});
    trip.stop({});
    trip.service(next, {}, false);
    trip.ejected();
    assert(!trip.count());
}

void closedFiles() {
    Card card;
    assert(!closedLogMatches(card, nullptr, 5));
    assert(!closedLogMatches(card, "", 5));
    assert(!closedLogMatches(card, "test", 5));
    card.data["test"] = "12345";
    assert(closedLogMatches(card, "test", 5));
    assert(!closedLogMatches(card, "test", 0));
    assert(!closedLogMatches(card, "test", 4));
    assert(!closedLogMatches(card, "test", 6));
    assert(card.writes == 0 && card.data["test"] == "12345");
}

void saveLabels() {
    // Exercise real archive reloads. A failed late write must remain visible
    // even when the last SD operation (the final summary) was successful.
    for (bool rows : {false, true}) {
        for (bool dataError : {false, true}) {
            for (bool summaryError : {false, true}) {
                Card card;
                Trips trip;
                trip.mount(card);
                trip.begin(card, {});
                trip.stop({});
                trip.service(card, {}, true);
                assert(!strcmp(drivePanel::result(trip.report({})).title, "FINISHING"));
                if (dataError) trip.writeFailed();
                if (rows) trip.row(Row::Node, true);
                card.fail = summaryError;
                trip.service(card, {}, false);
                const char *label = !dataError && !summaryError ? "SAVED" :
                                    rows ? "PARTIALLY SAVED" : "SAVE FAILED";
                assert(!strcmp(drivePanel::result(trip.report({})).title, label));
                trip.mount(card);
                const auto report = trip.report({});
                assert(!strcmp(drivePanel::result(report).title,
                               summaryError ? "INTERRUPTED" : label));
                assert(!trip.live());
                if (!summaryError) {
                    assert(report.values.writeError == dataError);
                    assert(line(report).find("state=COMPLETE") != std::string::npos);
                }
            }
        }
    }
}

void meshOnlySave() {
    Card card;
    Trips trip;
    trip.mount(card);
    trip.begin(card, {0, 12, 0, 0});
    trip.writeFailed();
    trip.stop({1000, 13, 0, 0});
    trip.service(card, {}, false);
    trip.mount(card);
    const auto result = trip.report({});
    assert(!result.values.rows && result.values.mesh == 1 && result.values.writeError);
    assert(!strcmp(drivePanel::result(result).title, "PARTIALLY SAVED"));
}

void reportBounds() {
    Report r;
    auto &s = r.values;
    s.seconds = s.meters = s.ap = s.bt = s.nodes = s.mesh = s.duplicates = UINT32_MAX;
    s.rows = s.gpsRows = s.files = UINT32_MAX;
    r.state = State::Interrupted;
    assert(gpsPercent(s) == 100 && line(r).find("4294967295") != std::string::npos);
    char out[16];
    assert(!formatReport(r, out, sizeof(out)) && !out[0]);
    assert(!formatReport(r, nullptr, 0));
}
} // namespace

int main() {
    checkpointAndStop();
    historyAndErrors();
    ejectAfterFailedSave();
    closedFiles();
    saveLabels();
    meshOnlySave();
    reportBounds();
    puts("Trip sessions PASS: rollover, late writes, recovery, navigation, storage faults, USB fields");
}
