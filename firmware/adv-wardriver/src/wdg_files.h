#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace wdg {

// A receipt describes file processing only. WDG decides which observations score.
enum class Result { Pending, Sent, Duplicate, Skipped, Queued, Failed, CheckSD, Throttled };

inline bool delivered(Result r) {
    return r == Result::Sent || r == Result::Duplicate;
}

inline const char *label(Result r) {
    switch (r) {
    case Result::Sent: return "SENT";
    case Result::Duplicate: return "DUP";
    case Result::Skipped: return "SKIP";
    case Result::Queued: return "QUEUED";
    case Result::Failed: return "FAILED";
    case Result::CheckSD: return "CHECK SD";
    case Result::Throttled: return "SERVER BUSY";
    default: return "";
    }
}

// Count a file once. Any new batch makes it sent, even if the last batch
// was already known. An interrupted batch must never finalize the file.
struct MeshSummary {
    Result result = Result::Skipped;
    int status = 0;
    uint32_t batches = 0;

    void record(Result batch, int httpStatus) {
        ++batches;
        if (batch != Result::Duplicate || result != Result::Sent) {
            result = batch;
            status = httpStatus;
        }
    }
};

struct Reported {
    int64_t imported = -1;
    int64_t captured = -1;

    void add(const Reported &other) {
        if (other.imported >= 0)
            imported = (imported < 0 ? 0 : imported) + other.imported;
        if (other.captured >= 0)
            captured = (captured < 0 ? 0 : captured) + other.captured;
    }
};

struct Totals {
    Reported reported;
    uint32_t sent = 0, duplicate = 0, skipped = 0, failed = 0;
    Result stop = Result::Pending;

    void record(Result r) {
        switch (r) {
        case Result::Sent: ++sent; break;
        case Result::Duplicate: ++duplicate; break;
        case Result::Skipped: ++skipped; break;
        case Result::Failed: ++failed; break;
        default:
            stop = r;
            if (r != Result::Queued)
                ++failed;
        }
    }
};

inline Result parseReceipt(const char *text) {
    if (!strcmp(text, "skipped=no_eligible\n") || !strcmp(text, "uploaded_http=204\n"))
        return Result::Skipped; // 0.46 used a synthetic 204 when no MCL rows qualified.
    if (!strcmp(text, "uploaded_http=409\n"))
        return Result::Duplicate;
    if (!strcmp(text, "uploaded_http=202\n"))
        return Result::Queued;
    constexpr char prefix[] = "uploaded_http=";
    if (strncmp(text, prefix, sizeof(prefix) - 1))
        return Result::CheckSD;
    const char *code = text + sizeof(prefix) - 1;
    if (strlen(code) == 4 && code[0] == '2' &&
        strspn(code, "0123456789") == 3 && code[3] == '\n')
        return Result::Sent;
    return Result::CheckSD;
}

template <class Card>
Result readReceipt(Card &card, const char *marker) {
    if (!card.exists(marker))
        return Result::Pending;
    auto f = card.open(marker, "r");
    if (!f)
        return Result::CheckSD;
    char text[32] = {};
    const size_t size = f.size();
    bool complete = size > 0 && size < sizeof(text) &&
                    f.read(reinterpret_cast<uint8_t *>(text), size) == size;
    f.close();
    return complete && strlen(text) == size ? parseReceipt(text) : Result::CheckSD;
}

template <class Card>
Result saveReceipt(Card &card, const char *marker, Result result, int status) {
    if (!delivered(result) && result != Result::Skipped)
        return result;
    char text[32];
    if (result == Result::Skipped)
        strcpy(text, "skipped=no_eligible\n");
    else
        snprintf(text, sizeof(text), "uploaded_http=%d\n",
                 result == Result::Duplicate ? 409 : status);
    if (parseReceipt(text) != result)
        return Result::CheckSD;
    auto f = card.open(marker, "w");
    if (!f)
        return Result::CheckSD;
    const size_t n = strlen(text);
    bool complete = f.write(reinterpret_cast<const uint8_t *>(text), n) == n;
    f.close();
    if (!complete || readReceipt(card, marker) != result)
        return Result::CheckSD;
    return result;
}

struct Candidate {
    char path[48] = {};
    uint32_t bytes = 0;
};

struct QueueStats {
    uint32_t csvFiles = 0, meshFiles = 0, headerOnly = 0;
    uint32_t uploaded = 0, skipped = 0, check = 0;
    uint32_t cleaned = 0, cleanupFailed = 0, emptyCleaned = 0, emptyCleanupFailed = 0;
    uint32_t cleanupOverflow = 0, pending = 0, overflow = 0;

    // Only unmarked files consume a queue slot. Never truncate an SD path.
    template <size_t N>
    void consider(Candidate (&queue)[N], const char *path, uint32_t bytes, Result state) {
        if (delivered(state)) {
            ++uploaded;
        } else if (state == Result::Skipped) {
            ++skipped;
        } else if (state != Result::Pending || strlen(path) >= sizeof(queue[0].path)) {
            ++check;
        } else if (pending == N) {
            ++overflow;
        } else {
            Candidate &slot = queue[pending++];
            strcpy(slot.path, path);
            slot.bytes = bytes;
        }
    }
};
} // namespace wdg
