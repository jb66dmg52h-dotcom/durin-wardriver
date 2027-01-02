#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Local CSVs only. Never count a buffered write as a saved row. Commit to
// an exact offset, sync and close, then verify the tail through a fresh handle.
// No retry on ambiguous outcomes. A short file stays available for recovery.
namespace verifiedCsv {
constexpr size_t maxAppend = 1280; // header plus up to three maximum-size legacy rows
enum class Error : uint8_t { None, Invalid, Open, Offset, Write, Sync, Close, Readback, Size, Queue, Space };

inline const char *hint(Error e) {
    switch (e) {
    case Error::Queue: return "CSV writer unavailable";
    case Error::Space: return "CSV space check failed";
    case Error::Invalid: return "CSV row incomplete";
    case Error::Open: return "CSV open failed";
    case Error::Offset: return "CSV length changed";
    case Error::Write: return "CSV short write";
    case Error::Sync: return "CSV sync failed";
    case Error::Close: return "CSV close failed";
    case Error::Readback: return "CSV readback failed";
    case Error::Size: return "CSV size mismatch";
    default: return "";
    }
}

template <typename IO>
Error append(IO &io, const char *path, size_t &expected, const char *data, size_t length) {
    if (!path || !*path || !data || length < 2 || length > maxAppend ||
        expected > INT32_MAX - length || memchr(data, 0, length) ||
        data[length - 2] != '\r' || data[length - 1] != '\n') return Error::Invalid;
    // No file may be created by a later append or truncated by a new header.
    if (!io.openWrite(path, expected == 0)) return Error::Open;
    Error e = Error::None;
    if (!io.position(expected)) e = Error::Offset;
    else if (!io.write(data, length)) e = Error::Write;
    else if (!io.sync()) e = Error::Sync;
    if (!io.close() && e == Error::None) e = Error::Close;
    if (e != Error::None) return e;

    if (!io.openRead(path)) return Error::Readback;
    if (!io.tail(expected, expected + length)) e = Error::Size;
    uint8_t block[128];
    for (size_t done = 0; done < length && e == Error::None;) {
        size_t n = length - done;
        if (n > sizeof(block)) n = sizeof(block);
        if (!io.read(block, n) || memcmp(block, data + done, n)) e = Error::Readback;
        done += n;
    }
    if (!io.close() && e == Error::None) e = Error::Close;
    if (e == Error::None) expected += length;
    return e;
}
} // namespace verifiedCsv
