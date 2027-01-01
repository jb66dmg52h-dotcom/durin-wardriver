#include "safe_cleanup.h"
#include <algorithm>
#include <cassert>
#include <map>
#include <string>
#include <vector>

namespace {
using safeCleanup::Candidate;
using safeCleanup::Removal;
using wdg::Result;
constexpr uint32_t batch = 12;
constexpr char csv[] = "/wardrive/WD_001.CSV";
constexpr char mcl[] = "/wardrive/WD_001.MCL";
constexpr char receipt[] = "/wardrive/WD_001.CSV.WDG";
constexpr char legacy[] = "/wardrive/WD_001.WDG";
constexpr char meshReceipt[] = "/wardrive/WD_001.MCL.WDG";
constexpr char row[] =
    "\"2026-11-11 18:30:00\",-70,1,910.525,0,0,"
    "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef,"
    "CHAT,\"Synthetic\",1,-1,1,1,-1,abcd\r\n";

bool tick() { return true; }

// In-memory only. The helper has no file creation, append or write interface.
struct Card {
    std::map<std::string, std::string> files;
    std::vector<std::string> removals;
    std::string fail, pretend, shortRead;
    bool replaceReceipt = false;

    struct File {
        const std::string *bytes;
        bool truncated;
        size_t offset = 0;
        operator bool() const { return bytes; }
        size_t size() const { return bytes->size(); }
        size_t read(uint8_t *p, size_t n) {
            n = std::min(n, size() - offset);
            if (truncated && n) --n;
            memcpy(p, bytes->data() + offset, n);
            offset += n;
            return n;
        }
        void close() {}
    };
    bool exists(const char *path) const { return files.count(path); }
    File open(const char *path, const char *mode) const {
        assert(!strcmp(mode, "r"));
        return {exists(path) ? &files.at(path) : nullptr, shortRead == path};
    }
    bool remove(const char *path) {
        removals.emplace_back(path);
        if (fail == path) return false;
        if (pretend == path) return true;
        if (!files.erase(path)) return false;
        if (replaceReceipt && !strcmp(path, csv)) files[receipt] = "replacement";
        return true;
    }
};

void frame(Card &card, const char *path, const wdg::UploadRecord &r) {
    wdg::ReceiptPaths names(path);
    wdg::JournalFrame f;
    f.encode(names.kind, r);
    card.files[names.current].append(reinterpret_cast<const char *>(f.bytes), sizeof(f.bytes));
}

wdg::UploadRecord intent(Card &card, const char *path) {
    wdg::UploadRecord r;
    assert(wdg::identify(card, path, r.file, tick));
    r.phase = 'I';
    frame(card, path, r);
    r.phase = 'O';
    r.posts = 1;
    r.status = 200;
    r.result = Result::Sent;
    return r;
}

void textReceipt(Card &card, const char *path, char state) {
    wdg::FileId id;
    assert(wdg::identify(card, path, id, tick));
    wdg::ReceiptPaths names(path);
    wdg::Receipt saved;
    saved.encode(names.kind, state, id);
    card.files[names.current] = saved.line;
}

Card sent(const std::string &content = "example\n") {
    Card card;
    card.files[csv] = content;
    frame(card, csv, intent(card, csv));
    return card;
}

Card mesh(unsigned rows) {
    Card card;
    card.files[mcl] = "CardputerADV-MeshCore-2\r\nFirstSeen,RSSI,SNR,FrequencyMHz\r\n";
    for (unsigned i = 0; i < rows; ++i) card.files[mcl] += row;
    return card;
}

Candidate preview(Card &card, const char *path = csv) {
    Candidate c;
    assert(safeCleanup::inspect(card, path, c, tick, batch));
    assert(!strcmp(c.path, path) && c.file.size == card.files.at(path).size());
    assert(c.receipt.size == card.files.at(std::string(path) + ".WDG").size());
    return c;
}

void keep(Card &card, const char *path = csv) {
    const auto before = card.files;
    Candidate c;
    assert(!safeCleanup::inspect(card, path, c, tick, batch));
    if (path && strlen(path) < sizeof(c.path)) strcpy(c.path, path);
    assert(safeCleanup::removeVerified(card, c, tick, batch) == Removal::Kept);
    assert(card.files == before && card.removals.empty());
}

void csvReceipts() {
    for (char state : {'S', 'D', 'Q'}) {
        Card card;
        card.files[csv] = "synthetic";
        textReceipt(card, csv, state);
        if (state == 'Q') keep(card);
        else {
            auto c = preview(card);
            assert(safeCleanup::removeVerified(card, c, tick, batch) == Removal::Removed);
            assert(card.files.empty());
        }
    }
    Card card;
    card.files[csv] = "content";
    keep(card);
    card.files[legacy] = "200\n";
    keep(card);
    textReceipt(card, csv, 'S');
    keep(card);
    card.files.erase(legacy);
    card.files[csv][0] = 'X';
    keep(card);

    for (int code : {200, 201, 206, 207, 409}) {
        Card c;
        c.files[csv] = "data";
        auto r = intent(c, csv);
        keep(c); // durable intent only
        r.status = code;
        if (code == 409) r.result = Result::Duplicate;
        frame(c, csv, r);
        if (code == 206 || code == 207) keep(c);
        else preview(c);
        frame(c, csv, r); // even another valid terminal frame is ambiguous
        keep(c);
    }
    for (Result result : {Result::Queued, Result::Uncertain, Result::Sent, Result::Duplicate}) {
        Card c;
        c.files[csv] = "data";
        auto r = intent(c, csv);
        r.result = result;
        r.status = result == Result::Duplicate ? 409 : result == Result::Queued ? 202 : 200;
        if (wdg::delivered(result)) r.reported.rejected = 1;
        frame(c, csv, r);
        keep(c);
        if (result == Result::Queued) {
            r.phase = 'V';
            r.result = Result::Sent;
            frame(c, csv, r);
            preview(c);
        }
    }
    auto bad = sent();
    bad.files[receipt][13] ^= 1;
    keep(bad);
    bad = sent();
    bad.files[receipt].pop_back();
    keep(bad);
    bad = sent("");
    keep(bad);
    for (const char *path : {"/other/WD_001.CSV", "/wardrive/../a.CSV", "/wardrive/.CSV",
                             "/wardrive/WD~1.CSV", "/wardrive/x.csv", "/wardrive/x.TMP",
                             "/wardrive/a/b.CSV", "/wardrive/WD_001.CSV.WDG"}) {
        Card c;
        c.files[path] = "log";
        if (wdg::ReceiptPaths(path).kind) textReceipt(c, path, 'S');
        keep(c, path);
    }
}

void meshReceipts() {
    for (char state : {'S', 'D', 'K', 'Q'}) {
        auto c = mesh(1);
        textReceipt(c, mcl, state);
        keep(c, mcl); // no proof of the number of rows
    }
    for (bool duplicate : {false, true}) {
        for (int64_t count : {-1, 0, 12, 13, 14}) {
            auto c = mesh(13);
            auto r = intent(c, mcl);
            r.posts = 2;
            if (duplicate) {
                r.result = Result::Duplicate;
                r.status = 409;
                r.reported.duplicates = count;
            } else r.reported.imported = count;
            frame(c, mcl, r);
            if (count != 13) keep(c, mcl);
            else {
                auto p = preview(c, mcl);
                assert(safeCleanup::removeVerified(c, p, tick, batch) == Removal::Removed);
                assert(c.files.empty());
            }
        }
    }
    for (int i = 0; i < 8; ++i) {
        auto c = mesh(13);
        if (i == 0) c.files[mcl].pop_back();
        if (i == 1) c.files[mcl][c.files[mcl].find("2026")] = 'x';
        if (i == 2) c.files[mcl] += "unsubmitted\r\n";
        auto r = intent(c, mcl);
        r.posts = i == 3 ? 1 : 2;
        r.reported.imported = 13;
        if (i == 4) r.reported.rejected = 1;
        if (i == 5) r.reported.duplicates = 1;
        if (i == 6) r.result = Result::Uncertain;
        if (i == 7) r.result = Result::Queued;
        frame(c, mcl, r);
        keep(c, mcl);
    }
}

void confirmation() {
    auto c = sent();
    const auto p = preview(c);
    c.files[csv][0] = 'X'; // same size
    assert(safeCleanup::removeVerified(c, p, tick, batch) == Removal::Kept);
    c.files.erase(receipt);
    frame(c, csv, intent(c, csv)); // valid new pair, wrong preview
    preview(c);
    assert(safeCleanup::removeVerified(c, p, tick, batch) == Removal::Kept);
    c = sent();
    textReceipt(c, csv, 'S'); // same source, different valid receipt
    assert(safeCleanup::removeVerified(c, p, tick, batch) == Removal::Kept);
    assert(c.removals.empty());

    for (const char *path : {csv, receipt}) {
        c = sent();
        c.shortRead = path;
        assert(safeCleanup::removeVerified(c, p, tick, batch) == Removal::Kept);
        assert(c.removals.empty());
        for (bool pretend : {false, true}) {
            c = sent();
            (pretend ? c.pretend : c.fail) = path;
            const auto expected = !strcmp(csv, path) ? Removal::Failed : Removal::ReceiptLeft;
            assert(safeCleanup::removeVerified(c, p, tick, batch) == expected);
            assert(c.exists(receipt) && c.exists(csv) == (expected == Removal::Failed));
        }
    }
    c = sent();
    c.replaceReceipt = true;
    assert(safeCleanup::removeVerified(c, p, tick, batch) == Removal::ReceiptLeft);
    assert(c.files.at(receipt) == "replacement" && c.removals.size() == 1);

    c = sent(std::string(9000, 'x'));
    auto large = preview(c);
    unsigned calls = 0;
    auto cancel = [&] { return ++calls < 2; };
    assert(safeCleanup::removeVerified(c, large, cancel, batch) == Removal::Kept);
    assert(c.removals.empty() && calls == 2);
    calls = 0;
    auto newMarker = [&] {
        if (++calls == 2) c.files[receipt] = "changed";
        return true;
    };
    assert(safeCleanup::removeVerified(c, large, newMarker, batch) == Removal::Kept);
    assert(c.removals.empty());

    c = sent();
    c.files[mcl] = "sibling";
    c.files[meshReceipt] = "hold";
    c.files[legacy] = "legacy";
    assert(safeCleanup::removeVerified(c, p, tick, batch) == Removal::Kept);
    c.files.erase(legacy);
    assert(safeCleanup::removeVerified(c, p, tick, batch) == Removal::Removed);
    assert(c.removals == std::vector<std::string>({csv, receipt}));
    assert(c.files.size() == 2 && c.exists(mcl) && c.exists(meshReceipt));
}
} // namespace

int main() {
    csvReceipts();
    meshReceipts();
    confirmation();
}
