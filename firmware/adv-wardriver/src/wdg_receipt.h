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

template <typename Card, typename Yield>
Result readReceipt(Card &card, const char *source, Yield service, bool verify = true) {
    ReceiptPaths paths(source);
    if (!paths.kind) return Result::CheckSD;
    bool legacy = !card.exists(paths.current);
    if (legacy && !card.exists(paths.legacy)) return Result::Pending;
    auto f = card.open(legacy ? paths.legacy : paths.current, "r");
    if (!f) return Result::CheckSD;
    Receipt saved;
    size_t size = f.size();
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
