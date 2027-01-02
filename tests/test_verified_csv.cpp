#include "csv_file.h"
#include "csv_batch.h"
#include <cassert>
#include <cstdio>
#include <string>

namespace {
using namespace verifiedCsv;
constexpr char path[] = "test.csv";
constexpr char header[] = "test format\r\ncolumn,other\r\n";
constexpr char row[] = "a,b\r\n";

struct Memory {
    enum Fault { Good, NoOpen, WrongEnd, Short, Lost, Sync, Close, Unreadable,
                 WrongSize, Corrupt, ShortRead, ReadClose } fault = Good;
    std::string bytes;
    size_t position_ = 0;
    bool exists = false, opened = false, writing = false;
    unsigned writes = 0;
    bool openWrite(const char *, bool create) {
        assert(!opened);
        if (fault == NoOpen || create == exists) return false;
        exists = opened = writing = true;
        return true;
    }
    bool openRead(const char *) {
        assert(!opened);
        if (fault == Unreadable) return false;
        writing = false;
        return opened = true;
    }
    bool position(size_t n) { return fault != WrongEnd && n == bytes.size(); }
    bool tail(size_t n, size_t end) {
        position_ = n;
        return fault != WrongSize && end == bytes.size();
    }
    bool write(const char *src, size_t n) {
        assert(opened && writing);
        ++writes;
        if (fault != Lost) bytes.append(src, fault == Short ? n - 1 : n);
        return fault != Short;
    }
    bool sync() { return fault != Sync; }
    bool read(uint8_t *dst, size_t n) {
        assert(opened && !writing && position_ + n <= bytes.size());
        memcpy(dst, bytes.data() + position_, n);
        position_ += n;
        if (fault == Corrupt) dst[0] ^= 1;
        return fault != ShortRead;
    }
    bool close() {
        assert(opened);
        opened = false;
        return fault != (writing ? Close : ReadClose);
    }
};

void simulated() {
    Memory card;
    size_t offset = 0;
    assert(append(card, path, offset, "", 0) == Error::Invalid);
    assert(append(card, path, offset, "bad", 3) == Error::Invalid);
    assert(append(card, path, offset, "bad\0end\r\n", 9) == Error::Invalid);
    assert(!card.writes && !offset);
    assert(append(card, path, offset, header, sizeof(header) - 1) == Error::None);
    size_t zero = 0;
    assert(append(card, path, zero, header, sizeof(header) - 1) == Error::Open);
    assert(card.bytes == header);
    std::string large(450, 'A');
    large += "\r\n";
    assert(append(card, path, offset, large.data(), large.size()) == Error::None);
    for (int i = 0; i < 11; ++i)
        assert(append(card, path, offset, row, sizeof(row) - 1) == Error::None);
    for (const auto &f : {Memory::NoOpen, Memory::WrongEnd, Memory::Short, Memory::Lost,
                          Memory::Sync, Memory::Close, Memory::Unreadable, Memory::WrongSize,
                          Memory::Corrupt, Memory::ShortRead, Memory::ReadClose}) {
        auto copy = card;
        copy.fault = f;
        size_t original = offset;
        const auto error = append(copy, path, original, row, sizeof(row) - 1);
        assert(error != Error::None && *hint(error) && !copy.opened);
        assert(original == offset && copy.bytes.substr(0, offset) == card.bytes);
        if (f == Memory::Lost) assert(error == Error::Size && copy.bytes.size() == offset);
        if (f == Memory::Corrupt) assert(error == Error::Readback);
        if (f == Memory::Short || f == Memory::Sync || f == Memory::Close) {
            copy.fault = Memory::Good;
            const auto partial = copy.bytes;
            assert(append(copy, path, original, row, sizeof(row) - 1) == Error::Offset);
            assert(copy.bytes == partial); // never continue a torn or uncertain append
        }
    }
    card.bytes.resize(offset - 1);
    auto count = card.writes;
    assert(append(card, path, offset, row, sizeof(row) - 1) == Error::Offset);
    assert(card.writes == count);
}

void blocks() {
    Memory card;
    size_t end = 0;
    Batch b{};
    unsigned saved = 0, polls = 0;
    auto count = [&](Row r) {
        assert(r.signature == ++saved && r.peer == noPeer && !r.bluetooth && r.gps);
    };
    std::string expected(header);
    std::string payload(135, 'X');
    payload += "\r\n";
    for (unsigned i = 0; i < 200;) {
        assert(b.start(path, end, header, sizeof(header) - 1));
        assert(!b.push("bad", 3, {1, noPeer, false, true}));
        while (i < 200 && b.room()) {
            assert(!b.contains(i + 1));
            assert(b.push(payload.data(), payload.size(), {++i, noPeer, false, true}));
            expected += payload;
            assert(b.contains(i));
        }
        assert(b.pending() && !b.finish(Error::None, end, count));
        b.sealed = true;
        // Many loop polls while the worker is held. No new result may
        // overwrite the sealed block, advance the offset or inflate totals.
        const size_t before = end;
        for (unsigned wait = 0; wait < 100; ++wait) {
            assert(!b.room() && b.pending() && b.contains(i) && saved < i);
            assert(!b.start(path, end, header, sizeof(header) - 1));
            assert(!b.push(row, sizeof(row) - 1, {i, noPeer, false, true}));
            ++polls;
        }
        Error result = b.persist(card);
        assert(result == Error::None && end == before && saved < i);
        assert(b.finish(result, end, count) && end == expected.size() && saved == i);
        assert(!b.finish(result, end, count) && !b.pending() && b.room());
    }
    assert(card.bytes == expected && saved == 200 && card.writes < 40 && polls >= 2500);
    const size_t before = end;
    for (auto fault : {Memory::NoOpen, Memory::Short, Memory::Sync, Memory::ReadClose, Memory::Corrupt}) {
        Memory copy = card;
        copy.fault = fault;
        assert(b.start(path, end, header, sizeof(header) - 1));
        for (unsigned i = 0; i < 3; ++i)
            assert(b.push(row, sizeof(row) - 1, {201 + i, noPeer, true, true}));
        b.sealed = true;
        auto error = b.persist(copy);
        assert(error != Error::None && b.finish(error, end, count));
        assert(end == before && saved == 200 && !b.contains(201) && !b.pending());
    }
    std::string maximum(Batch::maxRow - 2, 'x');
    maximum += "\r\n";
    assert(b.start(path, 0, maximum.data(), maximum.size()) && b.room(3));
    for (uint8_t peer = 0; peer < 3; ++peer)
        assert(b.push(maximum.data(), maximum.size(), {1, peer, false, true}));
    assert(!b.room() && b.used == sizeof(b.bytes));
    printf("Local CSV blocks PASS: 200 rows, %u verified writes, %u pending polls\n", card.writes, polls);
}

void nativeFile() {
    char name[96];
    snprintf(name, sizeof(name), "tests/build/csv-%ld.tmp", static_cast<long>(getpid()));
    FileIO io;
    size_t offset = 0;
    assert(append(io, name, offset, header, sizeof(header) - 1) == Error::None);
    for (unsigned i = 0; i < 26; ++i)
        assert(append(io, name, offset, row, sizeof(row) - 1) == Error::None);
    assert(offset == sizeof(header) - 1 + 26 * (sizeof(row) - 1));
    size_t wrong = 0;
    assert(append(io, name, wrong, header, sizeof(header) - 1) == Error::Open);
    wrong = offset - 1;
    assert(append(io, name, wrong, row, sizeof(row) - 1) == Error::Offset);
    assert(io.openRead(name) && io.tail(0, offset) && io.close());
    assert(std::remove(name) == 0);
    assert(append(io, name, offset, row, sizeof(row) - 1) == Error::Open);
}
} // namespace

int main() {
    simulated();
    blocks();
    nativeFile();
    puts("Local CSV sync, close, readback, exclusive create and changed length PASS");
}
