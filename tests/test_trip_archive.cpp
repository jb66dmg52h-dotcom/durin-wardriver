#include "trip_archive.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

using triplog::Archive;
using triplog::Summary;

namespace {
using Bytes = std::vector<uint8_t>;
constexpr const char *a = "/DURIN0A.TRP";
constexpr const char *b = "/DURIN0B.TRP";

uint64_t number(const Bytes &bytes, size_t pos, size_t n = 4) {
    uint64_t value = 0;
    while (n) value = value * 256 + bytes.at(pos + --n);
    return value;
}

void put(Bytes &bytes, size_t pos, uint64_t value, size_t n = 4) {
    for (size_t i = 0; i < n; ++i, value >>= 8)
        bytes.at(pos + i) = uint8_t(value);
}

void seal(Bytes &bytes) {
    put(bytes, 60, esp_crc32_le(0, bytes.data(), 60));
}

struct Card {
    std::map<std::string, Bytes> files;
    size_t limit = SIZE_MAX, writes = 0;
    bool mounted = true, readOnly = false, lie = false, corrupt = false, denyVerify = false;
    std::string unreadable, shortRead, hidden;

    struct File {
        Card &card;
        Bytes *data;
        std::string path;
        bool writing;

        operator bool() const { return data; }
        size_t size() const { return data->size(); }
        size_t read(uint8_t *out, size_t n) {
            assert(data && !writing && n <= size());
            if (n && card.shortRead == path) --n;
            std::copy_n(data->data(), n, out);
            return n;
        }
        size_t write(const uint8_t *in, size_t n) {
            assert(data && writing);
            size_t accepted = std::min(card.limit, n);
            data->assign(in, in + accepted);
            return card.lie ? n : accepted;
        }
        void close() {
            assert(data);
            if (writing && card.corrupt && size() == 64) {
                // Simulate wrong but well-formed bytes after close. CRC alone
                // is insufficient for verifying the requested checkpoint.
                data->at(20) ^= 1;
                seal(*data);
            }
            if (writing && card.denyVerify) card.unreadable = path;
            data = nullptr;
        }
    };

    bool exists(const char *path) const { return mounted && hidden != path && files.count(path); }
    File open(const char *path, const char *mode) {
        if (!strcmp(mode, "r"))
            return {*this, exists(path) && unreadable != path ? &files.at(path) : nullptr, path, false};
        assert(!strcmp(mode, "w"));
        if (!mounted || readOnly) return {*this, nullptr, path, false};
        ++writes;
        files[path].clear();
        return {*this, &files[path], path, true};
    }
};

Summary sample(uint32_t seconds, bool complete = false) {
    return {seconds, 2, 3, 4, 5, 6, 7, 8, 1, 10, true, complete};
}

void lifecycle() {
    Card card;
    Archive log;
    log.load(card);
    assert(!log.count() && !log.damaged() && !log.save(card, sample(1)));
    assert(log.begin(card, sample(99, true)));
    assert(log.count() == 1 && !log.at(0).complete && !log.at(1).seconds);
    const auto first = card.files.at(a);
    assert(first.size() == 64 && !memcmp(first.data(), "DTRP\x01\x40\x01\x00", 8));
    assert(number(first, 8, 8) == 1 && number(first, 16) == 1);
    const unsigned fields[] = {99, 2, 3, 4, 5, 6, 7, 8, 1, 10};
    for (size_t i = 0; i < 10; ++i) assert(number(first, 20 + i * 4) == fields[i]);
    assert(number(first, 60) == esp_crc32_le(0, first.data(), 60));

    assert(log.save(card, sample(100)));
    assert(card.files.at(a) == first && number(card.files.at(b), 16) == 2);
    const auto second = card.files.at(b);
    assert(log.save(card, sample(101, true)));
    assert(card.files.at(b) == second && number(card.files.at(a), 16) == 3);
    assert(!log.save(card, sample(102)));
    log.load(card);
    const auto &s = log.at(0);
    assert(s.seconds == 101 && s.meters == 2 && s.ap == 3 && s.bt == 4 && s.nodes == 5 &&
           s.mesh == 6 && s.duplicates == 7 && s.rows == 8 && s.gpsRows == 1 && s.files == 10 &&
           s.complete && s.writeError && !log.damaged());

    assert(log.begin(card, sample(UINT32_MAX)));
    log.load(card);
    assert(!log.save(card, sample(2)) && !log.at(0).complete);
    assert(log.at(0).seconds == UINT32_MAX && log.at(1).seconds == 101);
}

void rotation() {
    Card card;
    Archive log;
    for (uint32_t id = 1; id <= 19; ++id) {
        assert(log.begin(card, sample(id)));
        Archive reboot;
        reboot.load(card);
        assert(!reboot.damaged() && !reboot.at(0).complete && reboot.at(0).seconds == id);
        if (id % 2) assert(log.save(card, sample(id)));
        if (id % 3) assert(log.save(card, sample(id, true)));
        log.load(card);
        assert(!log.damaged() && log.count() == std::min(4u, id));
        for (size_t i = 0; i < log.count(); ++i) {
            assert(log.at(i).seconds == id - i);
            assert(log.at(i).complete == ((id - i) % 3 != 0));
        }
        assert(card.files.size() <= 8);
    }
    assert(card.files.size() == 8);
}

void interrupted() {
    Card healthy;
    Archive current;
    assert(current.begin(healthy, sample(1)));
    assert(current.save(healthy, sample(2)));
    Card full = healthy;
    Archive ring;
    for (unsigned i = 3; i <= 5; ++i) {
        assert(ring.begin(full, sample(i)));
        assert(ring.save(full, sample(i, true)));
    }
    for (size_t cut = 0; cut < 64; ++cut) {
        Card blank;
        Archive log;
        blank.limit = cut;
        assert(!log.begin(blank, sample(1)));
        log.load(blank);
        assert(!log.count() && log.damaged());
        blank.limit = SIZE_MAX;
        assert(log.begin(blank, sample(2)));
        log.load(blank);
        assert(!log.damaged() && log.count() == 1);

        Card card = healthy;
        card.limit = cut;
        card.lie = true; // write() claims success despite the cut.
        log = current;
        assert(!log.save(card, sample(3, true)));
        assert(log.damaged() && log.count() == 1 && log.at(0).seconds == 2);
        assert(card.files.at(b) == healthy.files.at(b));
        assert(!log.save(card, sample(4)));
        log.load(card);
        assert(log.damaged() && log.count() == 1 && log.at(0).seconds == 2 && !log.at(0).complete);

        card = full;
        card.limit = cut;
        log = ring;
        assert(!log.begin(card, sample(6)));
        assert(log.count() == 4 && log.at(0).seconds == 5 && log.at(3).seconds == 2);
        log.load(card);
        assert(log.damaged() && log.count() == 4 && log.at(3).seconds == 2);
        card.limit = SIZE_MAX;
        assert(log.begin(card, sample(6)));
        log.load(card);
        assert(!log.damaged() && log.count() == 4 && log.at(3).seconds == 3);
    }
}

void refuses(Card card) {
    const auto files = card.files;
    Archive log;
    log.load(card);
    assert(log.damaged() && !log.begin(card, sample(2)));
    assert(card.files == files);
}

void integrity() {
    Card healthy;
    Archive log;
    assert(log.begin(healthy, sample(1)));
    assert(log.save(healthy, sample(2, true)));
    for (size_t pos = 0; pos < 64; ++pos) {
        Card card = healthy;
        card.files.at(b)[pos] ^= 1;
        log.load(card);
        assert(log.count() == 1 && log.damaged() && !log.at(0).complete && log.at(0).seconds == 1);
        if (pos < 6) refuses(card);
    }
    Card card = healthy;
    card.files.at(b).push_back(1);
    refuses(card);
    card.files.at(b) = {'N', 'O'};
    refuses(card);
    card.files.at(b) = healthy.files.at(a);
    card.files.at(b)[20] = 8;
    seal(card.files.at(b));
    refuses(card); // Same sequence, conflicting payloads.
    for (auto pos : {4u, 5u, 6u, 7u, 8u, 16u, 52u}) {
        card = healthy;
        auto &bytes = card.files.at(b);
        bytes[pos] = 99;
        seal(bytes);
        refuses(card);
    }
    card = healthy;
    card.files["/DURIN1A.TRP"] = card.files.at(a); // Wrong slot.
    refuses(card);
    card = healthy;
    auto &bytes = card.files.at(a);
    put(bytes, 16, 3); // Cannot continue a completed trip.
    seal(bytes);
    refuses(card);

    Card exhausted;
    auto &last = exhausted.files["/DURIN2A.TRP"] = healthy.files.at(a);
    put(last, 8, UINT64_MAX, 8);
    seal(last);
    assert(!log.begin(exhausted, sample(2)) && !exhausted.writes);
}

void failures() {
    Card healthy;
    Archive active;
    assert(active.begin(healthy, sample(1)));
    assert(active.save(healthy, sample(2)));
    Card card = healthy;
    card.unreadable = a;
    refuses(card);
    card = healthy;
    card.shortRead = b;
    refuses(card);
    for (unsigned fault = 0; fault < 7; ++fault) {
        card = healthy;
        if (fault == 0) card.mounted = false;
        if (fault == 1) card.readOnly = true;
        if (fault == 2) card.corrupt = true;
        if (fault == 3) card.denyVerify = true;
        if (fault == 4) card.shortRead = a;
        if (fault == 5) card.unreadable = b;
        if (fault == 6) card.files[a] = {'F'};
        Archive log = active;
        Card fresh = card;
        assert(!log.begin(fresh, sample(3)));
        assert(log.damaged() && log.count() == 1 && log.at(0).seconds == 2);
        log = active;
        assert(!log.save(card, sample(3)));
        assert(log.damaged() && log.count() == 1 && log.at(0).seconds == 2);
        assert(!log.save(card, sample(4)));
        assert(card.files.at(b) == healthy.files.at(b));
    }
    // Simulate exists() losing sight of the only verified checkpoint.
    Card missing;
    Archive cached;
    assert(cached.begin(missing, sample(9)));
    const auto original = missing.files;
    missing.hidden = a;
    assert(!cached.begin(missing, sample(10)));
    assert(cached.damaged() && cached.at(0).seconds == 9);
    assert(missing.files == original && missing.writes == 1);

    Archive stale = active;
    assert(active.save(healthy, sample(4)));
    const auto files = healthy.files;
    assert(!stale.save(healthy, sample(5)) && healthy.files == files);
    assert(stale.damaged() && stale.at(0).seconds == 2);
}
} // namespace

int main() {
    lifecycle();
    rotation();
    interrupted();
    integrity();
    failures();
    puts("Trip archive rotation, interrupted writes, recovery and storage failures: PASS");
}
