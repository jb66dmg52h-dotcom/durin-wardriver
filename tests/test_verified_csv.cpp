#include "csv_file.h"
#include "verified_csv.h"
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
    nativeFile();
    puts("Local CSV sync, close, readback, exclusive create and changed length PASS");
}
