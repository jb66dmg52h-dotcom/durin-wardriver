#pragma once

#include "wdg_files.h"
#include "wdg_history.h"
#include <cJSON.h>
#include <limits.h>
#include <memory>
#include <new>
#include <stdlib.h>
#include <strings.h>
#include <utility>

namespace wdg {

struct Reply {
    int status = 0;
    uint32_t retryAfter = 0;
    Result result = Result::Failed;
    Reported reported;
    char job[65] = {};
    bool conflict = false;

    void parse(const char *body) {
        // Keep an accepted upload on hold even if the server omits its job ID.
        result = status == 202 ? Result::Queued : Result::Failed;
        reported = {};
        conflict = false;
        job[0] = 0;
        if (!history::bounded(body, true))
            return;
        std::unique_ptr<cJSON, decltype(&cJSON_Delete)> root(
            cJSON_ParseWithOpts(body, nullptr, true), cJSON_Delete);
        if (!cJSON_IsObject(root.get()) || !history::uniqueKeys(root.get()))
            return;
        auto field = [&](const char *key) {
            return cJSON_GetObjectItemCaseSensitive(root.get(), key);
        };
        const auto *retry = field("retry_after");
        if (!retryAfter && cJSON_IsNumber(retry) && retry->valueint > 0)
            retryAfter = retry->valueint;

        const bool duplicate = status == 409;
        if (!duplicate && status != 200 && status != 201 && status != 202)
            return;

        // Error and queue flags can only weaken an acknowledgement, even with
        // mixed casing. Require exact top-level keys for positive evidence.
        auto *id = history::get(root.get(), "job_id");
        const bool hasJob = id && !cJSON_IsNull(id);
        if (!duplicate && hasJob)
            result = Result::Queued;
        // Remember negative or contradictory evidence even on a 202. A
        // later history entry for the same bytes must not erase it.
        conflict = !duplicate;
        history::Outcome outcome;
        if (!outcome.read(root.get(), true, duplicate))
            return;
        // Some replies wrap the import outcome. Nested data may contradict an
        // acknowledgement but cannot establish success or supply a job ID.
        auto *nested = history::get(root.get(), "result");
        if (auto *response = history::get(root.get(), "response")) {
            if (nested)
                return;
            nested = response;
        }
        if (nested && !cJSON_IsNull(nested) &&
            (!cJSON_IsObject(nested) || history::get(nested, "job_id") ||
             history::get(nested, "result") || history::get(nested, "response") ||
             !outcome.read(nested)))
            return;
        reported.rejected = outcome.counts.rejected;
        if (outcome.rejected)
            return;
        // Store reported counts for local review, including queued jobs.
        // Only a confirmed Sent reply contributes to this pass's totals.
        reported = outcome.counts;
        if (duplicate) {
            const auto *error = history::get(root.get(), "error");
            const auto *code = history::get(root.get(), "code");
            const auto *dup = history::get(root.get(), "duplicate_upload");
            const auto *ok = history::get(root.get(), "ok");
            const auto *success = history::get(root.get(), "success");
            if (!hasJob && !outcome.waiting &&
                (!ok || !success || cJSON_IsTrue(ok) == cJSON_IsTrue(success)) &&
                (!error || history::is(field("error"), "duplicate_upload")) &&
                (!code || history::is(field("code"), "duplicate_upload")) &&
                (!dup || cJSON_IsTrue(field("duplicate_upload"))) && (error || code || dup))
                result = Result::Duplicate;
            return;
        }
        conflict = false;
        if (result == Result::Queued || outcome.waiting) {
            result = Result::Queued;
            history::jobId(field("job_id"), job);
            return;
        }
        if (!cJSON_IsTrue(field("ok")) && !cJSON_IsTrue(field("success")))
            return;
        result = Result::Sent;
    }

    bool retryable() const {
        return status == 0 || status == 408 || status == 425 || status == 429 || status >= 500;
    }
};

// The client requests Connection: close. Also handle length and chunk framing,
// so a partial preview or a chunk boundary inside a JSON token cannot decide success.
// next() returns an unsigned byte, -1 on EOF and -2 on timeout/cancel.
template <class Next>
Reply readReply(Next next, std::unique_ptr<char[]> *historyBody = nullptr) {
    if (historyBody)
        historyBody->reset();
    Reply reply;
    char line[512];
    auto readLine = [&]() {
        size_t n = 0;
        for (;;) {
            int c = next();
            if (c == '\r') {
                line[n] = 0;
                return next() == '\n';
            }
            if ((c < 32 && c != '\t') || c == 127 || n == sizeof(line) - 1)
                return false;
            line[n++] = static_cast<char>(c);
        }
    };
    if (!readLine() || (strncmp(line, "HTTP/1.1 ", 9) && strncmp(line, "HTTP/1.0 ", 9)) ||
        strspn(line + 9, "0123456789") != 3 || (line[12] && line[12] != ' '))
        return reply;
    reply.status = atoi(line + 9);
    if (!historyBody && reply.status == 202)
        reply.result = Result::Queued;
    const bool http11 = line[7] == '1';
    auto validField = [&]() {
        const size_t n = strspn(line, "!#$%&'*+-.^_`|~0123456789"
                                     "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ");
        return n && line[n] == ':';
    };

    constexpr size_t limit = 8192;
    bool chunked = false;
    bool hasLength = false;
    size_t length = 0;
    for (;;) {
        if (!readLine())
            return reply;
        if (!line[0])
            break;
        // HTTP field values exclude trailing optional space and tab (RFC 9112 §5).
        // Trim only after testing for an empty header terminator.
        size_t endOfValue = strlen(line);
        while (endOfValue && (line[endOfValue - 1] == ' ' || line[endOfValue - 1] == '\t'))
            line[--endOfValue] = 0;
        if (!validField()) return reply;
        if (!strncasecmp(line, "Transfer-Encoding:", 18)) {
            const char *value = line + 18;
            if (!http11 || chunked || strcasecmp(value + strspn(value, " \t"), "chunked"))
                return reply;
            chunked = true;
        } else if (!strncasecmp(line, "Content-Length:", 15)) {
            char *end = nullptr;
            const char *digits = line + 15 + strspn(line + 15, " \t");
            if (!*digits || digits[strspn(digits, "0123456789")]) return reply;
            unsigned long n = strtoul(digits, &end, 10);
            if (hasLength || *end || n > limit)
                return reply;
            hasLength = true;
            length = n;
        } else if (!strncasecmp(line, "Retry-After:", 12)) {
            char *end = nullptr;
            unsigned long n = strtoul(line + 12, &end, 10);
            // Defer to the operator if the server supplies a date or a long delay.
            reply.retryAfter = *end || n >= UINT32_MAX ? UINT32_MAX : uint32_t(n);
        }
    }
    if ((chunked && hasLength) || (historyBody && reply.status != 200))
        return reply;
    const size_t capacity = hasLength ? length : limit;
    std::unique_ptr<char[]> body(new (std::nothrow) char[capacity + 1]);
    if (!body)
        return reply;
    size_t used = 0;
    if (!chunked && !hasLength) {
        for (;;) {
            int c = next();
            if (c == -1)
                break;
            if (c <= 0 || used == capacity)
                return reply;
            body[used++] = static_cast<char>(c);
        }
    } else {
        do {
            if (chunked) {
                if (!readLine())
                    return reply;
                const size_t digits = strspn(line, "0123456789abcdefABCDEF");
                if (!digits || (line[digits] && line[digits] != ';'))
                    return reply;
                unsigned long n = strtoul(line, nullptr, 16);
                if (n > capacity - used)
                    return reply;
                length = n;
                if (!length) {
                    do {
                        if (!readLine() || (line[0] && (!validField() ||
                            !strncasecmp(line, "Transfer-Encoding:", 18) ||
                            !strncasecmp(line, "Content-Length:", 15))))
                            return reply;
                    } while (line[0]);
                    break;
                }
            }
            for (size_t i = 0; i < length; ++i) {
                int c = next();
                if (c <= 0)
                    return reply;
                body[used++] = static_cast<char>(c);
            }
            if (chunked && (next() != '\r' || next() != '\n'))
                return reply;
        } while (chunked);
    }
    body[used] = 0;
    // History is decoded separately. Never treat its payload as an upload receipt.
    if (historyBody)
        *historyBody = std::move(body);
    else
        reply.parse(body.get());
    return reply;
}
} // namespace wdg
