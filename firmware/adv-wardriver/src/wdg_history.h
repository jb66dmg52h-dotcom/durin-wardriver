#pragma once

#include "wdg_files.h"
#include <cJSON.h>
#include <initializer_list>
#include <memory>
#include <strings.h>

namespace wdg {

struct HistoryQuery {
    const char *filename;
    uint32_t size;
    const char *sha256;
    const char *job;
    bool mesh;
};

struct HistoryMatch {
    enum State { Invalid, Missing, Possible, Ambiguous, Waiting, Rejected, Confirmed };
    State state = Invalid;
    Reported reported;
};

namespace history {

inline bool digit(char c) {
    return c >= '0' && c <= '9';
}

// Existing immediate replies ignore invalid optional counters individually.
// Allow non-integer JSON only for these counters, never for job IDs.
inline bool optionalCount(const char *body, const char *p) {
    while (p > body && strchr(" \n\r\t", p[-1]))
        --p;
    if (p == body || *--p != ':')
        return false;
    while (p > body && strchr(" \n\r\t", p[-1]))
        --p;
    for (const char *key : {"\"imported\"", "\"captured\"", "\"duplicates\""})
        if (size_t(p - body) >= strlen(key) && !memcmp(p - strlen(key), key, strlen(key)))
            return true;
    return false;
}

// Check before cJSON allocates or recurses on the ADV. Reject escaped NULs
// (C strings lose the suffix) and numeric forms that can round into valid IDs.
inline bool bounded(const char *body, bool upload = false) {
    if (!body || strnlen(body, 8193) > 8192)
        return false;
    unsigned depth = 0, nodes = 0;
    bool quoted = false;
    for (const char *p = body; *p; ++p) {
        if (*p == '"') {
            quoted = !quoted;
        } else if (quoted) {
            if ((unsigned char)*p < 32)
                return false;
            if (*p == '\\') {
                if (!*++p)
                    return false;
                if (*p == 'u' && (!strncmp(p, "u0000", 5) ||
                                  strspn(p + 1, "0123456789ABCDEFabcdef") < 4))
                    return false;
            }
        } else if (*p == '[' || *p == '{') {
            if (++depth > 8 || ++nodes > 512)
                return false;
        } else if (*p == ']' || *p == '}') {
            if (!depth)
                return false;
            --depth;
        } else if (*p == ',') {
            if (++nodes > 512)
                return false;
        } else if (*p == '-' || digit(*p)) {
            const bool count = upload && optionalCount(body, p);
            if (*p == '-' && (!count || !digit(*++p)))
                return false;
            if (*p == '0' && digit(p[1]))
                return false;
            while (digit(p[1]))
                ++p;
            if (p[1] == '.') {
                ++p;
                if (!count || !digit(p[1]))
                    return false;
                while (digit(p[1]))
                    ++p;
            }
            if (p[1] == 'e' || p[1] == 'E') {
                ++p;
                if (p[1] == '+' || p[1] == '-')
                    ++p;
                if (!count || !digit(p[1]))
                    return false;
                while (digit(p[1]))
                    ++p;
            }
        } else if ((unsigned char)*p < 32 && *p != '\t' && *p != '\n' && *p != '\r') {
            return false;
        }
    }
    return !depth && !quoted;
}

inline bool uniqueKeys(const cJSON *node) {
    if (!node)
        return false;
    for (auto *item = node->child; item; item = item->next) {
        if (item->string)
            for (auto *later = item->next; later; later = later->next)
                if (!strcasecmp(item->string, later->string))
                    return false;
        if (item->child && !uniqueKeys(item))
            return false;
    }
    return true;
}

inline bool validJob(const char *id) {
    if (!id || !*id || strnlen(id, 65) > 64)
        return false;
    for (; *id; ++id)
        if (!digit(*id) && !(*id >= 'a' && *id <= 'z') && !(*id >= 'A' && *id <= 'Z') &&
            *id != '-' && *id != '_' && *id != '.')
            return false;
    return true;
}

inline bool jobId(const cJSON *node, char (&out)[65]) {
    if (cJSON_IsNumber(node) && node->valuedouble >= 1 &&
        node->valuedouble <= 9007199254740991.0 &&
        node->valuedouble == uint64_t(node->valuedouble)) {
        snprintf(out, sizeof(out), "%llu", (unsigned long long)node->valuedouble);
        return true;
    }
    if (!cJSON_IsString(node) || !validJob(node->valuestring))
        return false;
    strcpy(out, node->valuestring);
    return true;
}

inline const cJSON *get(const cJSON *obj, const char *name) {
    return cJSON_GetObjectItem(obj, name);
}

inline bool is(const cJSON *item, const char *value) {
    return cJSON_IsString(item) && !strcmp(item->valuestring, value);
}

inline bool sha(const char *s) {
    return s && strnlen(s, 65) == 64 && strspn(s, "0123456789abcdefABCDEF") == 64;
}

inline bool counter(const cJSON *obj, const char *name, int64_t &value) {
    const auto *n = get(obj, name);
    if (!n)
        return true;
    if (!cJSON_IsNumber(n) || n->valueint < 0 || n->valuedouble != n->valueint ||
        (value >= 0 && value != n->valueint))
        return false;
    value = n->valueint;
    return true;
}

struct Outcome {
    Reported counts;
    bool rejected = false;
    bool waiting = false;
    bool terminal = false;

    // For immediate uploads, invalid optional counts are ignored individually.
    // A 409 has a separate, strict duplicate marker check in Reply::parse.
    bool read(const cJSON *obj, bool upload = false, bool duplicate = false) {
        if ((!counter(obj, "imported", counts.imported) && !upload) ||
            (!counter(obj, "captured", counts.captured) && !upload) ||
            (!counter(obj, "duplicates", counts.duplicates) && !upload) ||
            !counter(obj, "rejected", counts.rejected))
            return false;
        rejected |= counts.rejected > 0;
        for (auto name : {"ok", "success", "complete", "completed"}) {
            if (auto *flag = get(obj, name)) {
                bool negative = duplicate && (!strcmp(name, "ok") || !strcmp(name, "success"));
                rejected |= !(cJSON_IsTrue(flag) || (negative && cJSON_IsFalse(flag)));
            }
        }
        for (auto name : {"error", "errors", "failed", "conflict", "partial", "truncated", "incomplete",
                          "duplicate_upload", "cancelled", "canceled"}) {
            if (duplicate && (!strcmp(name, "error") || !strcmp(name, "duplicate_upload")))
                continue;
            auto *flag = get(obj, name);
            if (flag && !cJSON_IsNull(flag) && !cJSON_IsFalse(flag) &&
                !(cJSON_IsNumber(flag) && flag->valuedouble == 0) &&
                !(cJSON_IsArray(flag) && !flag->child))
                rejected = true;
        }
        for (auto name : {"queued", "pending", "processing", "in_progress", "running"})
            if (auto *flag = get(obj, name))
                waiting |= !cJSON_IsFalse(flag);
        for (auto name : {"status", "state", "code", "status_code", "http_code", "http_status"}) {
            auto *s = get(obj, name);
            if (!s || (duplicate && !strcmp(name, "code")) ||
                (upload && is(s, "ok") && (!strcmp(name, "status") || !strcmp(name, "state"))))
                continue;
            if (cJSON_IsNumber(s)) {
                waiting |= s->valuedouble == 202;
                rejected |= s->valuedouble != 200 && s->valuedouble != 201 && s->valuedouble != 202;
            } else if (is(s, "queued") || is(s, "pending") || is(s, "processing") || is(s, "running") ||
                       is(s, "in_progress")) {
                waiting = true;
            } else if ((!strcmp(name, "status") || !strcmp(name, "state")) &&
                       (is(s, "done") || is(s, "completed") || is(s, "success") || is(s, "succeeded"))) {
                terminal = true;
            } else {
                rejected = true;
            }
        }
        return true;
    }
};

// A second nested result could carry a different outcome. Only follow the
// documented list and result levels. The error list is checked by Outcome.
inline bool flatExcept(const cJSON *obj, const cJSON *allowed = nullptr) {
    // Require exact keys for affirmative evidence. Negative flags are
    // checked case-insensitively so an unfamiliar spelling cannot clear a hold.
    for (auto key : {"filename", "endpoint", "size", "file_size", "job_id", "sha256",
                     "ok", "success", "status", "state", "result", "response"})
        if (auto *item = get(obj, key))
            if (strcmp(item->string, key))
                return false;
    for (auto *item = obj->child; item; item = item->next)
        if (item != allowed && (cJSON_IsObject(item) || cJSON_IsArray(item)) &&
            strcasecmp(item->string, "errors"))
            return false;
    return true;
}

inline const cJSON *records(const cJSON *root) {
    if (cJSON_IsArray(root))
        return root;
    Outcome envelope;
    if (!cJSON_IsObject(root) || !envelope.read(root) || envelope.waiting || envelope.rejected)
        return nullptr;
    const cJSON *rows = nullptr;
    for (auto name : {"uploads", "history", "data", "results"}) {
        if (auto *field = get(root, name)) {
            if (rows || strcmp(field->string, name) || !cJSON_IsArray(field))
                return nullptr;
            rows = field;
        }
    }
    return flatExcept(root, rows) ? rows : nullptr;
}

// A row and its original result may both name the job or content. Neither
// source may contradict the other, or a saved ID for this local file.
inline HistoryMatch examine(const cJSON *row, const HistoryQuery &q) {
    using M = HistoryMatch;
    const auto *name = get(row, "filename");
    const auto *size = get(row, "size");
    const auto *endpoint = get(row, "endpoint");
    const auto *result = get(row, "result");
    if (auto *bytes = get(row, "file_size")) {
        if (size)
            return {};
        size = bytes;
    }
    if (auto *response = get(row, "response")) {
        if (result)
            return {};
        result = response;
    }
    if (!cJSON_IsString(name) || !cJSON_IsNumber(size) ||
        (!is(endpoint, "upload") && !is(endpoint, "upload-csv")) ||
        (result && !cJSON_IsObject(result) && !cJSON_IsNull(result)))
        return {};

    char job[65] = {};
    const char *hash = nullptr;
    for (const auto *obj : {row, result}) {
        if (!obj)
            continue;
        const auto *id = get(obj, "job_id");
        if (id && !cJSON_IsNull(id)) {
            char value[65] = {};
            if (!jobId(id, value) || (*job && strcmp(job, value)))
                return {};
            strcpy(job, value);
        }
        if (auto *field = get(obj, "sha256")) {
            if (!cJSON_IsString(field) || !sha(field->valuestring) ||
                (hash && strcasecmp(hash, field->valuestring)))
                return {};
            hash = field->valuestring;
        }
    }
    const bool hasJob = q.job && *q.job && *job;
    const bool sameJob = hasJob && !strcmp(job, q.job);
    const bool sameHash = hash && q.sha256 && !strcasecmp(hash, q.sha256);
    if (!is(name, q.filename) || size->valuedouble != q.size ||
        !is(endpoint, q.mesh ? "upload" : "upload-csv"))
        return {(sameJob || sameHash) ? M::Invalid : M::Missing, {}};

    if ((hasJob && !sameJob) || (hash && q.sha256 && *q.sha256 && !sameHash))
        return {M::Ambiguous, {}};
    if (cJSON_IsObject(result)) {
        if (!flatExcept(result) || (get(result, "size") && get(result, "file_size")) ||
            (get(result, "filename") && !is(get(result, "filename"), q.filename)) ||
            (get(result, "endpoint") && !is(get(result, "endpoint"), endpoint->valuestring)) ||
            get(result, "response") || get(result, "result"))
            return {};
        for (auto key : {"size", "file_size"})
            if (auto *bytes = get(result, key))
                if (!cJSON_IsNumber(bytes) || bytes->valuedouble != q.size)
                    return {};
    }
    Outcome state;
    if (!flatExcept(row, result) || !state.read(row) || (result && !state.read(result)))
        return {};
    if (state.rejected)
        return {M::Rejected, {}};
    if (state.waiting)
        return {M::Waiting, {}};
    // WDG uploads MCL in batches. A receipt for one cannot close the file.
    if (q.mesh || (!sameJob && !sameHash) || !state.terminal ||
        !(cJSON_IsTrue(get(result, "ok")) || cJSON_IsTrue(get(result, "success"))))
        return {M::Possible, {}};
    return {M::Confirmed, state.counts};
}

} // namespace history

inline HistoryMatch matchHistory(const char *body, const HistoryQuery &query) {
    using M = HistoryMatch;
    if (!query.filename || !*query.filename || !query.size ||
        (query.sha256 && *query.sha256 && !history::sha(query.sha256)) ||
        (query.job && *query.job && !history::validJob(query.job)) || !history::bounded(body))
        return {};
    std::unique_ptr<cJSON, decltype(&cJSON_Delete)> root(
        cJSON_ParseWithOpts(body, nullptr, true), cJSON_Delete);
    if (!history::uniqueKeys(root.get()))
        return {};
    const auto *rows = history::records(root.get());
    if (!rows)
        return {};
    HistoryMatch match{M::Missing, {}};
    for (auto *row = rows->child; row; row = row->next) {
        const auto next = history::examine(row, query);
        if (next.state == M::Invalid)
            return {};
        if (next.state == M::Missing)
            continue;
        if (match.state != M::Missing)
            return {M::Ambiguous, {}};
        match = next;
    }
    return match;
}

} // namespace wdg
