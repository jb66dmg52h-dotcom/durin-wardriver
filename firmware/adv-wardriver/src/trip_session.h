#pragma once
#include "trip_summary.h"

namespace triplog {

enum class Row { Wifi, Bluetooth, Node };

// The clock is monotonic milliseconds from the ESP timer, not wall time.
// Mesh and duplicate counters belong to the existing firmware and may wrap.
struct Sample {
    uint64_t now;
    uint32_t mesh, duplicates, meters;
};

constexpr uint64_t checkpointMs = 30000;

// Reopen only after close so the stored size is independent of the write buffer.
// Do not change, rename or delete a file if its final size cannot be confirmed.
template <class Card>
bool closedLogMatches(Card &card, const char *path, size_t expected) {
    if (!path || !*path || !expected) return false;
    auto file = card.open(path, "r");
    if (!file) return false;
    const bool ok = file.size() == expected;
    file.close();
    return ok;
}

// Store owns the last verified records. Keep the live trip separate: the
// volatile tail must not change a prior summary or become a completed trip
// when the next boot loads an interrupted checkpoint.
template <class Store>
class Session {
    Store archive;
    State mode = State::Empty;
    Summary current;
    Sample start{};
    uint64_t lastWrite = 0;
    bool hasSlot = false;
    bool writable = false;
    bool clusterFileCounted = false;
    uint8_t selected = 0;

    bool overlay() const { return mode != State::Empty; }

    Summary snapshot(Sample sample) const {
        Summary value = current;
        if (live()) {
            value.seconds = uint32_t((sample.now - start.now) / 1000);
            value.meters = sample.meters;
            value.mesh = sample.mesh - start.mesh;
            value.duplicates = sample.duplicates - start.duplicates;
        }
        return value;
    }

public:
    template <class Card>
    void mount(Card &card) {
        clear();
        archive.load(card);
    }
    void clear() { *this = Session{}; }
    // Called after all writes settle and SD.end(). Keep the one summary
    // that has no verified copy on disk until the next mount or reboot.
    void ejected() {
        if (mode != State::Unsaved) {
            clear();
            return;
        }
        archive = Store{};
        hasSlot = false;
        selected = 0;
    }
    bool live() const { return mode == State::Live; }
    bool finishing() const { return mode == State::Finishing; }
    bool summaryWriteFailed() const { return overlay() && !writable; }
    bool historyError() const { return archive.damaged() || summaryWriteFailed(); }
    bool interrupted() const {
        return !overlay() && archive.count() && !archive.at(0).complete;
    }
    bool due(uint64_t now) const {
        return live() && writable && now - lastWrite >= checkpointMs;
    }

    template <class Card>
    void begin(Card &card, Sample sample) {
        if (live() || finishing()) return;
        current = Summary{};
        clusterFileCounted = false;
        selected = 0;
        start = sample;
        lastWrite = sample.now;
        mode = State::Live;
        hasSlot = writable = archive.begin(card, current);
    }

    // Count successful writes only. A node row is also one AP row.
    void row(Row kind, bool hasGps) {
        if (live() || (finishing() && kind == Row::Node)) confirmedLocal(kind, hasGps, false);
    }
    // Only a previously admitted, verified local block may arrive after Stop.
    void confirmedLocal(Row kind, bool hasGps, bool first) {
        if (!live() && !finishing()) return;
        if (first) ++current.files;
        ++current.rows;
        if (hasGps) ++current.gpsRows;
        if (kind == Row::Bluetooth) ++current.bt;
        else ++current.ap;
        if (kind == Row::Node) ++current.nodes;
    }
    // One journal-backed CL CSV belongs to each trip. A first successful
    // node completion can arrive after Stop, while the summary is draining.
    void clusterRow() {
        if (!live() && !finishing()) return;
        if (!clusterFileCounted) {
            ++current.files;
            clusterFileCounted = true;
        }
        row(Row::Node, true);
    }
    void file() { if (live()) ++current.files; }
    void writeFailed() { if (live() || finishing()) current.writeError = true; }

    void stop(Sample sample) {
        if (!live()) return;
        current = snapshot(sample);
        mode = State::Finishing;
    }

    // Only the main loop touches the archive. Freeze elapsed time at Stop,
    // then drain local and node writes before the final save.
    template <class Card>
    void service(Card &card, Sample sample, bool busy) {
        if (busy) return;
        if (finishing()) {
            Summary done = current;
            done.complete = true;
            if (writable && archive.save(card, done)) {
                mode = State::Empty;
            } else {
                writable = false;
                mode = State::Unsaved;
            }
        } else if (due(sample.now)) {
            lastWrite = sample.now;
            writable = archive.save(card, snapshot(sample));
        }
    }

    uint8_t count() const {
        return uint8_t(archive.count() + (overlay() && !hasSlot ? 1 : 0));
    }
    void newest() { selected = 0; }
    void browse(bool older) {
        if (live() || finishing()) return;
        if (older && selected + 1 < count()) ++selected;
        if (!older && selected) --selected;
    }

    Report report(Sample sample, bool latest = false) const {
        Report r;
        r.historyError = historyError();
        r.count = count();
        if (!r.count) return r;
        uint8_t index = latest ? 0 : selected;
        r.slot = index + 1;
        if (overlay() && !index) {
            r.state = mode;
            r.values = snapshot(sample);
        } else {
            if (overlay() && !hasSlot) --index;
            r.values = archive.at(index);
            r.state = r.values.complete ? State::Complete : State::Interrupted;
        }
        return r;
    }
};
} // namespace triplog
