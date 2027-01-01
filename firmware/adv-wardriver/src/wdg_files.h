#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace wdg {

// A receipt describes file processing only. WDG decides which observations score.
enum class Result { Pending, Sent, Duplicate, Skipped, Queued, Failed, CheckSD, Throttled, Legacy, Changed, Unchecked, Uncertain };

inline bool delivered(Result r) {
    return r == Result::Sent || r == Result::Duplicate;
}

inline const char *label(Result r) {
    switch (r) {
    case Result::Sent: return "SENT";
    case Result::Duplicate: return "DUP";
    case Result::Skipped: return "SKIP";
    case Result::Queued: return "QUEUED";
    case Result::Legacy: return "LEGACY";
    case Result::Changed: return "CHANGED";
    case Result::Uncertain: return "REVIEW";
    case Result::Unchecked: return "UNCHECKED";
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
    int64_t duplicates = -1;
    int64_t rejected = -1;

    void add(const Reported &other) {
        if (other.imported >= 0)
            imported = (imported < 0 ? 0 : imported) + other.imported;
        if (other.captured >= 0)
            captured = (captured < 0 ? 0 : captured) + other.captured;
        if (other.duplicates >= 0)
            duplicates = (duplicates < 0 ? 0 : duplicates) + other.duplicates;
        if (other.rejected >= 0)
            rejected = (rejected < 0 ? 0 : rejected) + other.rejected;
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

inline Result legacyReceipt(const char *text) {
    if (!strcmp(text, "skipped=no_eligible\n") || !strcmp(text, "uploaded_http=409\n"))
        return Result::Legacy;
    if (!strcmp(text, "uploaded_http=202\n")) return Result::Queued;
    constexpr char prefix[] = "uploaded_http=";
    if (strncmp(text, prefix, sizeof(prefix) - 1)) return Result::CheckSD;
    const char *code = text + sizeof(prefix) - 1;
    return strlen(code) == 4 && code[0] == '2' && strspn(code, "0123456789") == 3 &&
           code[3] == '\n' ? Result::Legacy : Result::CheckSD;
}

// Old markers carry no file identity. Only a verified file-bound receipt may authorize
// a delivery or a local skip. A historical 202 is still a pending server job.

struct Candidate {
    char path[48] = {};
    uint32_t bytes = 0;
};

struct QueueStats {
    uint32_t csvFiles = 0, meshFiles = 0, headerOnly = 0;
    uint32_t uploaded = 0, skipped = 0, check = 0, review = 0;
    uint32_t cleaned = 0, cleanupFailed = 0;
    uint32_t cleanupOverflow = 0, pending = 0, overflow = 0;

    // Only unmarked files consume a queue slot. Never truncate an SD path.
    template <size_t N>
    void consider(Candidate (&queue)[N], const char *path, uint32_t bytes, Result state) {
        if (delivered(state)) {
            ++uploaded;
        } else if (state == Result::Skipped) {
            ++skipped;
        } else if (state == Result::Legacy || state == Result::Changed ||
                   state == Result::Queued || state == Result::Uncertain || state == Result::Unchecked) {
            ++review;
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
