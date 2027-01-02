#pragma once
#include "wdg_files.h"
#include <esp_crc.h>
#ifdef WDG_HOST_TEST
#include <openssl/evp.h>
#else
#include <mbedtls/sha256.h>
#endif

namespace wdg {

// File identity is local evidence of unchanged bytes, never a server signature.
// Separate .CSV.WDG and .MCL.WDG receipts also avoid same-stem collisions.
struct ReceiptPaths {
    char current[52] = {}, legacy[52] = {};
    char kind = 0;
    explicit ReceiptPaths(const char *path) {
        const char *dot = strrchr(path, '.');
        if (!dot || strlen(path) >= sizeof(Candidate::path)) return;
        if (!strcmp(dot, ".CSV")) kind = 'C';
        else if (!strcmp(dot, ".MCL")) kind = 'M';
        else return;
        snprintf(current, sizeof(current), "%s.WDG", path);
        snprintf(legacy, sizeof(legacy), "%.*s.WDG", int(dot - path), path);
    }
};

struct FileId {
    uint32_t size = 0;
    uint8_t sha[32] = {};
};

// Check read lengths even when a driver reports a short read without EOF.
// Keep a single small scratch buffer on the ADV stack and service the UI.
template <typename Card, typename Yield>
bool identify(Card &card, const char *path, FileId &out, Yield service) {
    auto f = card.open(path, "r");
    if (!f) return false;
    uint32_t size = f.size();
    uint8_t bytes[512];
#ifdef WDG_HOST_TEST
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    bool ok = ctx && EVP_DigestInit_ex(ctx, EVP_sha256(), nullptr) == 1;
#else
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    bool ok = mbedtls_sha256_starts(&ctx, 0) == 0;
#endif
    for (uint32_t off = 0; ok && off < size;) {
        size_t n = size - off < sizeof(bytes) ? size - off : sizeof(bytes);
        if (f.read(bytes, n) != n) {
            ok = false;
            break;
        }
#ifdef WDG_HOST_TEST
        ok = EVP_DigestUpdate(ctx, bytes, n) == 1;
#else
        ok = mbedtls_sha256_update(&ctx, bytes, n) == 0;
#endif
        off += n;
        if (!(off % 8192)) ok = ok && service();
    }
    ok = ok && f.size() == size;
    f.close();
#ifdef WDG_HOST_TEST
    ok = ok && EVP_DigestFinal_ex(ctx, out.sha, nullptr) == 1;
    EVP_MD_CTX_free(ctx);
#else
    ok = ok && mbedtls_sha256_finish(&ctx, out.sha) == 0;
    mbedtls_sha256_free(&ctx);
#endif
    if (ok) out.size = size;
    return ok;
}

// Fixed-width ASCII. CRC protects the outcome, type and digest against torn
// writes. Only S and D authorize an optional cleanup. Q is a hold for review.
struct Receipt {
    char line[92] = {};
    static constexpr size_t prefix = 82;
    uint32_t crc() const {
        return esp_crc32_le(0, reinterpret_cast<const uint8_t *>(line), prefix);
    }
    void encode(char kind, char state, const FileId &id) {
        snprintf(line, sizeof(line), "WDG2 %c %c %08lx ", kind, state, (unsigned long)id.size);
        const char hex[] = "0123456789abcdef";
        for (size_t i = 0; i < sizeof(id.sha); ++i) {
            line[18 + 2 * i] = hex[id.sha[i] >> 4];
            line[19 + 2 * i] = hex[id.sha[i] & 15];
        }
        snprintf(line + prefix, sizeof(line) - prefix, "%08lx\n", (unsigned long)crc());
    }
    Result decode(char kind) const {
        char check[10];
        snprintf(check, sizeof(check), "%08lx\n", (unsigned long)crc());
        if (memcmp(line, "WDG2 ", 5) || line[5] != kind || line[6] != ' ' ||
            line[8] != ' ' || line[17] != ' ' || strcmp(line + prefix, check))
            return Result::CheckSD;
        switch (line[7]) {
        case 'S': return Result::Sent;
        case 'D': return Result::Duplicate;
        case 'K': return kind == 'M' ? Result::Skipped : Result::CheckSD;
        case 'Q': return Result::Queued;
        default: return Result::CheckSD;
        }
    }
};

// WDG3 appends an intent before the first POST, then an outcome and at most
// one verified history confirmation. Losing the reply leaves a durable hold.
// No in-place state flips, truncation or rename window on FAT.
struct UploadRecord {
    FileId file;
    Reported reported;
    char job[65] = {};
    uint32_t posts = 0;
    uint16_t status = 0;
    char phase = 0; // I = intent, O = original response, V = history confirmation
    Result result = Result::Uncertain;

    bool conflict = false;

    bool canVerify() const {
        return phase && !conflict && reported.rejected <= 0 && (status < 400 || status >= 500) &&
               (result == Result::Queued || result == Result::Uncertain);
    }
};

inline bool sameFile(const FileId &a, const FileId &b) {
    return a.size == b.size && !memcmp(a.sha, b.sha, sizeof(a.sha));
}

// Explicit little-endian layout, independent of compiler padding and enum values.
// 0 magic, 4 kind/phase/result, 7 status, 9 POST count, 13 size, 17 SHA,
// 49 job (65), 114 imported/captured/duplicates/rejected, 146 CRC32.
struct JournalFrame {
    uint8_t bytes[150] = {};
    void put(size_t pos, uint64_t value, size_t n) {
        for (size_t i = 0; i < n; ++i, value >>= 8) bytes[pos + i] = uint8_t(value);
    }
    uint64_t get(size_t pos, size_t n) const {
        uint64_t value = 0;
        while (n) value = (value << 8) | bytes[pos + --n];
        return value;
    }
    void encode(char kind, const UploadRecord &r) {
        memcpy(bytes, "WDG3", 4);
        bytes[4] = kind;
        bytes[5] = r.phase;
        bytes[6] = r.result == Result::Sent ? 'S' : r.result == Result::Duplicate ? 'D' :
                   r.result == Result::Queued ? 'Q' : r.conflict ? 'R' : 'U';
        put(7, r.status, 2);
        put(9, r.posts, 4);
        put(13, r.file.size, 4);
        memcpy(bytes + 17, r.file.sha, 32);
        memcpy(bytes + 49, r.job, sizeof(r.job));
        put(114, r.reported.imported, 8);
        put(122, r.reported.captured, 8);
        put(130, r.reported.duplicates, 8);
        put(138, r.reported.rejected, 8);
        put(146, esp_crc32_le(0, bytes, 146), 4);
    }
    bool decode(char kind, UploadRecord &r) const {
        if (memcmp(bytes, "WDG3", 4) || bytes[4] != kind || bytes[113] ||
            get(146, 4) != esp_crc32_le(0, bytes, 146)) return false;
        r.phase = bytes[5];
        switch (bytes[6]) {
        case 'S': r.result = Result::Sent; break;
        case 'D': r.result = Result::Duplicate; break;
        case 'Q': r.result = Result::Queued; break;
        case 'U': r.result = Result::Uncertain; break;
        case 'R': r.result = Result::Uncertain; r.conflict = true; break;
        default: return false;
        }
        r.status = get(7, 2);
        r.posts = get(9, 4);
        r.file.size = get(13, 4);
        memcpy(r.file.sha, bytes + 17, 32);
        memcpy(r.job, bytes + 49, sizeof(r.job));
        r.reported.imported = int64_t(get(114, 8));
        r.reported.captured = int64_t(get(122, 8));
        r.reported.duplicates = int64_t(get(130, 8));
        r.reported.rejected = int64_t(get(138, 8));
        return r.status <= 599 && r.reported.imported >= -1 && r.reported.captured >= -1 &&
               r.reported.duplicates >= -1 && r.reported.rejected >= -1;
    }
};

inline bool validNext(char kind, const UploadRecord &prior, const UploadRecord &next) {
    if (next.conflict && (next.phase != 'O' || next.result != Result::Uncertain)) return false;
    if (!prior.phase)
        return next.phase == 'I' && next.result == Result::Uncertain &&
               !next.posts && !next.status && !next.job[0];
    if (!sameFile(prior.file, next.file)) return false;
    if (next.phase == 'V')
        return kind == 'C' && prior.canVerify() && next.result == Result::Sent &&
               next.status == prior.status && next.posts == prior.posts &&
               !strcmp(prior.job, next.job) && next.reported.rejected <= 0;
    if (prior.phase != 'I' || next.phase != 'O' || !next.posts ||
        (kind == 'C' && next.posts != 1)) return false;
    if (next.result == Result::Sent)
        return next.status >= 200 && next.status < 300 && next.status != 202 &&
               next.status != 204 && next.reported.rejected <= 0;
    if (next.result == Result::Duplicate) return next.status == 409;
    return next.result == Result::Queued || next.result == Result::Uncertain;
}

template <typename File>
bool loadJournal(File &f, char kind, UploadRecord &latest) {
    JournalFrame frame;
    const auto size = f.size();
    if (!size || size % sizeof(frame.bytes) || size > 3 * sizeof(frame.bytes)) return false;
    for (size_t pos = 0; pos < size; pos += sizeof(frame.bytes)) {
        UploadRecord next;
        if (f.read(frame.bytes, sizeof(frame.bytes)) != sizeof(frame.bytes) ||
            !frame.decode(kind, next) || !validNext(kind, latest, next)) return false;
        latest = next;
    }
    return true;
}

template <typename Card, typename Yield>
Result readReceipt(Card &card, const char *source, Yield service, bool verify = true,
                   UploadRecord *details = nullptr) {
    if (details) *details = UploadRecord{};
    ReceiptPaths paths(source);
    if (!paths.kind) return Result::CheckSD;
    bool legacy = !card.exists(paths.current);
    if (legacy && !card.exists(paths.legacy)) return Result::Pending;
    auto f = card.open(legacy ? paths.legacy : paths.current, "r");
    if (!f) return Result::CheckSD;
    Receipt saved;
    size_t size = f.size();
    if (!legacy && size >= sizeof(saved.line)) {
        UploadRecord latest;
        bool valid = loadJournal(f, paths.kind, latest);
        f.close();
        if (!valid) return Result::CheckSD;
        if (!verify) return Result::Unchecked;
        FileId current;
        if (!identify(card, source, current, service)) return Result::CheckSD;
        if (!sameFile(current, latest.file)) return Result::Changed;
        if (details) *details = latest;
        return latest.result;
    }
    bool complete = size && size < sizeof(saved.line) &&
        f.read(reinterpret_cast<uint8_t *>(saved.line), size) == size;
    f.close();
    if (!complete || strlen(saved.line) != size) return Result::CheckSD;
    if (legacy) return legacyReceipt(saved.line);
    if (size != sizeof(saved.line) - 1) return Result::CheckSD;
    Result result = saved.decode(paths.kind);
    if (result == Result::CheckSD) return result;
    if (!verify) return Result::Unchecked;
    FileId current;
    if (!identify(card, source, current, service)) return Result::CheckSD;
    Receipt expected;
    expected.encode(paths.kind, saved.line[7], current);
    return !memcmp(expected.line, saved.line, size) ? result : Result::Changed;
}

// Verify the existing chain before appending. A short write, dropped write,
// unexpected replacement or a changed source must never authorize cleanup.
template <typename Card, typename Yield>
Result appendRecord(Card &card, const char *source, const UploadRecord &next, Yield service) {
    ReceiptPaths paths(source);
    if (!paths.kind || card.exists(paths.legacy)) return Result::CheckSD;
    UploadRecord prior;
    if (next.phase == 'I') {
        if (card.exists(paths.current)) return Result::CheckSD;
    } else {
        auto f = card.open(paths.current, "r");
        if (!f) return Result::CheckSD;
        bool valid = loadJournal(f, paths.kind, prior);
        f.close();
        if (!valid) return Result::CheckSD;
    }
    if (!validNext(paths.kind, prior, next) || !service()) return Result::CheckSD;
    // A history request can take a minute. Don't even append a confirmation
    // if the card or source changed while waiting for the response.
    if (next.phase == 'V') {
        FileId current;
        if (!identify(card, source, current, service) || !service()) return Result::CheckSD;
        if (!sameFile(current, next.file)) return Result::Changed;
    }
    JournalFrame frame;
    frame.encode(paths.kind, next);
    auto f = card.open(paths.current, "a");
    if (!f) return Result::CheckSD;
    bool complete = f.write(frame.bytes, sizeof(frame.bytes)) == sizeof(frame.bytes);
    f.close();
    if (!complete) return Result::CheckSD;
    UploadRecord saved;
    Result state;
    if (next.phase == 'I') {
        // The source was just hashed before TLS. Reread the intent itself
        // here so a large file doesn't leave an idle connection waiting on
        // a second full SD scan. Every outcome still verifies the source.
        auto check = card.open(paths.current, "r");
        if (!check) return Result::CheckSD;
        bool valid = loadJournal(check, paths.kind, saved);
        check.close();
        if (!valid) return Result::CheckSD;
        state = saved.result;
    } else {
        state = readReceipt(card, source, service, true, &saved);
        if (state == Result::Changed) return state;
    }
    JournalFrame check;
    check.encode(paths.kind, saved);
    return state == next.result && !memcmp(frame.bytes, check.bytes, sizeof(frame.bytes))
           ? state : Result::CheckSD;
}

template <typename Card, typename Yield>
Result saveReceipt(Card &card, const char *source, const FileId &before,
                   Result result, int status, Yield service) {
    char state = result == Result::Sent ? 'S' : result == Result::Duplicate ? 'D' :
                 result == Result::Skipped ? 'K' : result == Result::Queued ? 'Q' : 0;
    if (!state) return result;
    ReceiptPaths paths(source);
    if (!paths.kind || (state == 'K' && paths.kind != 'M') ||
        (state == 'S' && (status < 200 || status >= 300 || status == 202 || status == 204)) ||
        (state == 'D' && status != 409) ||
        card.exists(paths.current) || card.exists(paths.legacy))
        return Result::CheckSD;
    Receipt record;
    record.encode(paths.kind, state, before);
    auto f = card.open(paths.current, "w");
    if (!f) return Result::CheckSD;
    const size_t n = sizeof(record.line) - 1;
    bool complete = f.write(reinterpret_cast<const uint8_t *>(record.line), n) == n;
    f.close();
    if (!complete) return Result::CheckSD;
    // A changed source stays held, even if it changed during the transfer.
    Result checked = readReceipt(card, source, service);
    if (checked == Result::Changed) return checked;
    return checked == result ? result : Result::CheckSD;
}
} // namespace wdg
