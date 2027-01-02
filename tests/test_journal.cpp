#include "wdg_receipt.h"
#include <algorithm>
#include <cassert>
#include <map>
#include <string>

using namespace wdg;

namespace {
struct Card {
    std::map<std::string, std::string> files;
    bool denyWrite = false, drop = false;
    size_t writeLimit = SIZE_MAX;

    struct File {
        Card &card;
        std::string *data;
        size_t pos = 0;
        operator bool() const { return data; }
        size_t size() const { return data->size(); }
        size_t read(uint8_t *p, size_t n) {
            n = std::min(n, size() - pos);
            memcpy(p, data->data() + pos, n);
            pos += n;
            return n;
        }
        size_t write(const uint8_t *p, size_t n) {
            n = std::min(n, card.writeLimit);
            if (!card.drop) data->append(reinterpret_cast<const char *>(p), n);
            return n;
        }
        void close() {}
    };
    bool exists(const char *path) { return files.count(path); }
    File open(const char *path, const char *mode) {
        if (*mode == 'r' ? !exists(path) : denyWrite) return {*this, nullptr};
        if (*mode == 'w') files[path].clear();
        return {*this, &files[path]};
    }
};

constexpr const char *csv = "sample.CSV", *mesh = "sample.MCL", *marker = "sample.CSV.WDG";
bool tick() { return true; }

UploadRecord begin(Card &card, const char *path = csv) {
    UploadRecord r;
    r.phase = 'I';
    card.files[path] = std::string(9000, 'A');
    assert(identify(card, path, r.file, tick));
    return r;
}

void expectHeld(Card &card, Result state) {
    assert(readReceipt(card, csv, tick) == state);
    Candidate queue[1];
    QueueStats stats;
    stats.consider(queue, csv, 9000, state);
    assert(!stats.pending && !stats.uploaded && stats.check + stats.review == 1);
}

void interruption() {
    Card card;
    auto r = begin(card);
    card.denyWrite = true;
    assert(appendRecord(card, csv, r, tick) == Result::CheckSD);
    assert(!card.exists(marker));
    card.denyWrite = false;
    assert(appendRecord(card, csv, r, [] { return false; }) == Result::CheckSD);
    assert(!card.exists(marker));
    assert(appendRecord(card, csv, r, tick) == Result::Uncertain);
    expectHeld(card, Result::Uncertain);
    assert(readReceipt(card, csv, tick, false) == Result::Unchecked);
    assert(appendRecord(card, csv, r, tick) == Result::CheckSD);
    r.phase = 'O';
    r.posts = 1;
    r.status = 202;
    r.result = Result::Queued;
    strcpy(r.job, "opaque-id_42");
    assert(appendRecord(card, csv, r, tick) == Result::Queued);
    expectHeld(card, Result::Queued);
    UploadRecord loaded;
    assert(readReceipt(card, csv, tick, true, &loaded) == Result::Queued);
    assert(!strcmp(r.job, loaded.job) && loaded.canVerify());
    r.phase = 'V';
    r.result = Result::Sent;
    r.reported.imported = INT64_C(4294967298);
    r.reported.captured = 27;
    r.reported.duplicates = 2;
    r.reported.rejected = 0;
    auto bad = r;
    bad.job[1] = 'z';
    assert(appendRecord(card, csv, bad, tick) == Result::CheckSD);
    bad = r;
    ++bad.file.sha[0];
    assert(appendRecord(card, csv, bad, tick) == Result::CheckSD);
    bad = r;
    bad.reported.rejected = 1;
    assert(appendRecord(card, csv, bad, tick) == Result::CheckSD);
    expectHeld(card, Result::Queued);
    auto before = card.files[marker];
    card.files[csv][8451] ^= 1;
    assert(appendRecord(card, csv, r, tick) == Result::Changed);
    assert(card.files[marker] == before);
    card.files[csv][8451] ^= 1;
    card.drop = true;
    assert(appendRecord(card, csv, r, tick) == Result::CheckSD);
    card.drop = false;
    expectHeld(card, Result::Queued);
    assert(appendRecord(card, csv, r, tick) == Result::Sent);
    assert(readReceipt(card, csv, tick, true, &loaded) == Result::Sent);
    assert(loaded.status == 202 && loaded.phase == 'V' && !loaded.canVerify() &&
           loaded.reported.imported == r.reported.imported && loaded.reported.captured == 27 &&
           loaded.reported.duplicates == 2 && loaded.reported.rejected == 0);
    assert(appendRecord(card, csv, r, tick) == Result::CheckSD);
    card.files[csv][8193] ^= 1;
    expectHeld(card, Result::Changed);
    card.files[csv][8193] ^= 1;

    std::string good = card.files[marker];
    constexpr auto frame = sizeof(JournalFrame::bytes);
    assert(good.size() == 3 * frame);
    // Simulate a reboot after every byte, including before SD flush.
    for (size_t n = 0; n < good.size(); ++n) {
        card.files[marker] = good.substr(0, n);
        expectHeld(card, n == frame ? Result::Uncertain :
                         n == 2 * frame ? Result::Queued : Result::CheckSD);
        card.files[marker] = good;
        card.files[marker][n] ^= 1;
        expectHeld(card, Result::CheckSD);
    }
    card.files[marker] = good + good.substr(0, frame);
    expectHeld(card, Result::CheckSD);
    card.files[marker] = good.substr(frame);
    expectHeld(card, Result::CheckSD);
}

void outcomes() {
    for (auto result : {Result::Sent, Result::Duplicate, Result::Uncertain, Result::Queued}) {
        Card card;
        auto r = begin(card, mesh);
        assert(appendRecord(card, mesh, r, tick) == Result::Uncertain);
        r.phase = 'O';
        r.posts = 4;
        r.status = result == Result::Duplicate ? 409 : result == Result::Sent ? 200 :
                   result == Result::Queued ? 202 : 0;
        r.result = result;
        r.reported.imported = 36;
        assert(appendRecord(card, mesh, r, tick) == result);
        r.phase = 'V';
        r.result = Result::Sent;
        assert(appendRecord(card, mesh, r, tick) == Result::CheckSD);
        assert(readReceipt(card, mesh, tick) == result);
        assert(readReceipt(card, csv, tick) == Result::Pending);
    }
    Card card;
    auto r = begin(card);
    card.writeLimit = 38;
    assert(appendRecord(card, csv, r, tick) == Result::CheckSD);
    expectHeld(card, Result::CheckSD);
    card.files.erase(marker);
    card.writeLimit = SIZE_MAX;
    assert(appendRecord(card, csv, r, tick) == Result::Uncertain);
    r.phase = 'V'; // a later exact digest match can confirm a lost response
    r.result = Result::Sent;
    assert(appendRecord(card, csv, r, tick) == Result::Sent);
    assert(readReceipt(card, csv, tick) == Result::Sent);

    // Later evidence for the same bytes cannot clear an explicit refusal.
    for (int mode : {0, 1, 2}) {
        Card negative;
        auto held = begin(negative);
        assert(appendRecord(negative, csv, held, tick) == Result::Uncertain);
        held.phase = 'O';
        held.posts = 1;
        held.status = mode == 0 ? 429 : 200;
        if (mode == 1) held.reported.rejected = 1;
        if (mode == 2) held.conflict = true;
        assert(appendRecord(negative, csv, held, tick) == Result::Uncertain);
        UploadRecord restored;
        assert(readReceipt(negative, csv, tick, true, &restored) == Result::Uncertain);
        assert(!restored.canVerify());
        held.phase = 'V';
        held.conflict = false;
        held.reported.rejected = 0;
        held.result = Result::Sent;
        assert(appendRecord(negative, csv, held, tick) == Result::CheckSD);
        expectHeld(negative, Result::Uncertain);
    }

    Card old;
    r = begin(old);
    assert(saveReceipt(old, csv, r.file, Result::Queued, 202, tick) == Result::Queued);
    assert(appendRecord(old, csv, r, tick) == Result::CheckSD);
    assert(readReceipt(old, csv, tick, true, &r) == Result::Queued && !r.canVerify());
    old.files.erase(marker);
    old.files["sample.WDG"] = "uploaded_http=200\n";
    assert(appendRecord(old, csv, begin(old), tick) == Result::CheckSD);
    expectHeld(old, Result::Legacy);
}
} // namespace

int main() {
    interruption();
    outcomes();
    puts("WDG journal passed: all 450 truncations and byte corruptions, holds and legacy files");
}
