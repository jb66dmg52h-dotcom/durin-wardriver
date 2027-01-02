#pragma once
#include "verified_csv.h"

// One fixed block shared by the loop and the existing SD worker. The loop
// owns all metadata. The worker only reads a sealed block and returns a
// result through the queue. No String, File or scan-result pointer escapes.
namespace verifiedCsv {
constexpr uint8_t noPeer = 255;
struct Row {
    uint32_t signature;
    uint8_t peer;
    bool bluetooth, gps;
};

struct Batch {
    static constexpr size_t maxRows = 8, maxRow = 320;
    char path[48]{};
    char bytes[maxAppend];
    Row rows[maxRows];
    size_t offset = 0, used = 0;
    uint8_t count = 0;
    bool sealed = false;

    bool pending() const { return count != 0; }
    bool room(size_t n = 1) const {
        return !sealed && n <= maxRows - count && n <= (sizeof(bytes) - used) / maxRow;
    }
    bool contains(uint32_t signature) const {
        for (uint8_t i = 0; i < count; ++i)
            if (rows[i].signature == signature) return true;
        return false;
    }
    bool start(const char *file, size_t end, const char *header, size_t length) {
        if (pending() || sealed || !file || !*file || strlen(file) >= sizeof(path) ||
            (!end && (!header || length < 2 || length > maxRow))) return false;
        strcpy(path, file);
        offset = end;
        used = end ? 0 : length;
        if (used) memcpy(bytes, header, used);
        return true;
    }
    bool push(const char *data, size_t length, Row row) {
        if (!*path || !room() || !data || length < 2 || length > maxRow ||
            memchr(data, 0, length) || data[length-2] != '\r' || data[length-1] != '\n') return false;
        memcpy(bytes + used, data, length);
        used += length;
        rows[count++] = row;
        return true;
    }
    template<class IO>
    Error persist(IO &io) const {
        if (!sealed || !pending()) return Error::Invalid;
        size_t end = offset;
        return append(io, path, end, bytes, used);
    }
    // Invoke the accounting callback only once, after the entire block
    // has been synced, closed, reopened and compared with the card.
    template<class Confirm>
    bool finish(Error result, size_t &end, Confirm confirm) {
        if (!sealed || !pending() || end != offset) return false;
        if (result == Error::None) {
            end += used;
            for (uint8_t i = 0; i < count; ++i) confirm(rows[i]);
        }
        clear();
        return true;
    }
    void clear() {
        sealed = false;
        used = count = 0;
        path[0] = 0;
    }
};
} // namespace verifiedCsv
