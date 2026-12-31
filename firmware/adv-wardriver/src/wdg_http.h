#pragma once

#include "wdg_files.h"
#include <cJSON.h>
#include <limits.h>
#include <memory>
#include <new>
#include <stdlib.h>
#include <strings.h>

namespace wdg {

struct Reply {
    int status = 0;
    uint32_t retryAfter = 0;
    Result result = Result::Failed;
    Reported reported;

    void parse(const char *body) {
        std::unique_ptr<cJSON, decltype(&cJSON_Delete)> root(
            cJSON_ParseWithOpts(body, nullptr, true), cJSON_Delete);
        if (!cJSON_IsObject(root.get()))
            return;
        auto field = [&](const char *key) {
            return cJSON_GetObjectItemCaseSensitive(root.get(), key);
        };
        const auto *retry = field("retry_after");
        if (!retryAfter && cJSON_IsNumber(retry) && retry->valueint > 0)
            retryAfter = retry->valueint;

        auto duplicate = [](const cJSON *v) {
            return cJSON_IsString(v) && !strcmp(v->valuestring, "duplicate_upload");
        };
        if (status == 409 && (duplicate(field("error")) || duplicate(field("code")) ||
                              cJSON_IsTrue(field("duplicate_upload")))) {
            result = Result::Duplicate;
            return;
        }
        // A pending job, a proxy page and an unrecognized reply are not receipts.
        if (status < 200 || status >= 300 || status == 204)
            return;
        const auto *ok = field("ok");
        const auto *success = field("success");
        const auto *error = field("error");
        if ((ok && !cJSON_IsTrue(ok)) || (success && !cJSON_IsTrue(success)) ||
            (error && !cJSON_IsNull(error) && !cJSON_IsFalse(error)))
            return;
        auto *job = field("job_id");
        if (status == 202 || (job && !cJSON_IsNull(job))) {
            result = Result::Queued;
            return;
        }
        if (!ok && !success)
            return;
        result = Result::Sent;
        auto count = [](const cJSON *item) {
            return cJSON_IsNumber(item) && item->valueint >= 0 &&
                           item->valuedouble == item->valueint
                       ? item->valueint : -1;
        };
        reported.imported = count(field("imported"));
        reported.captured = count(field("captured"));
    }

    bool retryable() const {
        return status == 0 || status == 408 || status == 425 || status == 429 || status >= 500;
    }
};

// The client requests Connection: close. Also handle length and chunk framing,
// so a partial preview or a chunk boundary inside a JSON token cannot decide success.
// next() returns an unsigned byte, -1 on EOF and -2 on timeout/cancel.
template <class Next>
Reply readReply(Next next) {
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
            if (c <= 0 || c == '\n' || n == sizeof(line) - 1)
                return false;
            line[n++] = static_cast<char>(c);
        }
    };
    if (!readLine() || (strncmp(line, "HTTP/1.1 ", 9) && strncmp(line, "HTTP/1.0 ", 9)) ||
        strspn(line + 9, "0123456789") != 3 || (line[12] && line[12] != ' '))
        return reply;
    reply.status = atoi(line + 9);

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
        if (!endOfValue || line[0] == ' ' || line[0] == '\t') return reply;
        if (!strncasecmp(line, "Transfer-Encoding:", 18)) {
            const char *value = line + 18;
            if (chunked || strcasecmp(value + strspn(value, " \t"), "chunked"))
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
    if (chunked && hasLength)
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
                char *end = nullptr;
                unsigned long n = strtoul(line, &end, 16);
                if (end == line || (*end && *end != ';') || n > capacity - used)
                    return reply;
                length = n;
                if (!length) {
                    do {
                        if (!readLine())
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
    reply.parse(body.get());
    return reply;
}
} // namespace wdg
