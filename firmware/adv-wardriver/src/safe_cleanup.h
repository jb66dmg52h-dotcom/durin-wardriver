#pragma once
#include "wdg_receipt.h"
#include "../../common/mesh_upload.h"

namespace safeCleanup {

// Keep the preview bound to both exact byte streams. A replacement upload
// under the same name must wait for another preview and confirmation.
struct Candidate {
    char path[sizeof(wdg::Candidate::path)] = {};
    wdg::FileId file, receipt;
};

enum class Removal { Kept, Removed, ReceiptLeft, Failed };

inline bool logPath(const char *path) {
    constexpr char root[] = "/wardrive/";
    if (!path || strncmp(path, root, sizeof(root) - 1)) return false;
    const size_t length = strnlen(path, sizeof(Candidate::path));
    if (length >= sizeof(Candidate::path) || length < sizeof(root) + 4) return false;
    for (size_t i = sizeof(root) - 1; i < length - 4; ++i) {
        const char c = path[i];
        if (!(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z') &&
            !(c >= '0' && c <= '9') && c != '-' && c != '_') return false;
    }
    return !strcmp(path + length - 4, ".CSV") || !strcmp(path + length - 4, ".MCL");
}

inline bool terminal(char kind, const wdg::UploadRecord &r) {
    if (r.conflict || r.reported.rejected > 0) return false;
    // A verified history result can cover a CSV, never an individual MCL batch.
    if (r.phase == 'V') return kind == 'C' && r.result == wdg::Result::Sent;
    if (r.phase != 'O' || !r.posts || r.job[0]) return false;
    if (r.result == wdg::Result::Duplicate)
        return r.status == 409 && r.reported.imported <= 0 && r.reported.captured <= 0;
    return r.result == wdg::Result::Sent && (r.status == 200 || r.status == 201);
}

template <typename Card>
bool sameReceipt(Card &card, const wdg::ReceiptPaths &paths, const wdg::FileId &expected) {
    wdg::FileId current;
    return !card.exists(paths.legacy) &&
           wdg::identify(card, paths.current, current, [] { return true; }) &&
           wdg::sameFile(current, expected);
}

// An MCL upload can skip unparseable rows or finish after several batches.
// Require every row to be eligible and the receipt to account for every row.
// Do not assume that a reported capture is an import or add overlapping totals.
template <typename Card, typename Yield>
bool allMeshRows(Card &card, const char *path, const wdg::UploadRecord &record,
                 Yield service, uint32_t batchRows) {
    const bool sent = record.result == wdg::Result::Sent;
    const int64_t accounted = sent ? record.reported.imported : record.reported.duplicates;
    if (!batchRows || accounted <= 0 || accounted > record.file.size ||
        (sent && record.reported.duplicates > 0) ||
        record.posts != 1 + (accounted - 1) / batchRows) return false;
    auto f = card.open(path, "r");
    if (!f) return false;
    uint8_t bytes[256];
    char line[512];
    uint32_t rows = 0;
    size_t length = 0;
    bool ok = f.size() == record.file.size;
    for (uint32_t pos = 0; ok && pos < record.file.size;) {
        const size_t left = record.file.size - pos;
        const size_t n = left < sizeof(bytes) ? left : sizeof(bytes);
        if (f.read(bytes, n) != n) {
            ok = false;
            break;
        }
        for (size_t i = 0; ok && i < n; ++i) {
            const char c = bytes[i];
            if (c == '\n') {
                if (length && line[length - 1] == '\r') --length;
                line[length] = 0;
                if (!length) ok = false;
                else if (!rows) {
                    ok = !strcmp(line, "CardputerADV-MeshCore-1") ||
                         !strcmp(line, "CardputerADV-MeshCore-2");
                } else if (rows == 1) {
                    constexpr char prefix[] = "FirstSeen,RSSI,";
                    ok = !strncmp(line, prefix, sizeof(prefix) - 1);
                } else {
                    mesh_wdg_record row;
                    ok = mesh_parse_mcl_row(line, &row);
                }
                ++rows;
                length = 0;
            } else if (!c || length == sizeof(line) - 1) {
                ok = false;
            } else {
                line[length++] = c;
            }
        }
        pos += n;
        if (ok && !(pos % 8192)) ok = service();
    }
    f.close();
    return ok && !length && rows == accounted + 2;
}

// The caller keeps all writers stopped throughout inspection and removal.
// Do not fall back to the old shared, unbound <stem>.WDG marker.
template <typename Card, typename Yield>
bool inspect(Card &card, const char *path, Candidate &out, Yield service, uint32_t batchRows) {
    if (!logPath(path) || !service()) return false;
    wdg::ReceiptPaths paths(path);
    if (!paths.kind || card.exists(paths.legacy)) return false;
    Candidate next;
    auto marker = card.open(paths.current, "r");
    if (!marker) return false;
    const size_t length = marker.size();
    marker.close();
    const bool boundText = length == sizeof(wdg::Receipt::line) - 1;
    if (!boundText && length != 2 * sizeof(wdg::JournalFrame::bytes) &&
        length != 3 * sizeof(wdg::JournalFrame::bytes)) return false;
    if (!wdg::identify(card, paths.current, next.receipt, service) ||
        next.receipt.size != length) return false;
    auto f = card.open(paths.current, "r");
    if (!f) return false;
    wdg::Receipt text;
    wdg::UploadRecord record;
    const bool valid = boundText
        ? f.read(reinterpret_cast<uint8_t *>(text.line), length) == length &&
          wdg::delivered(text.decode(paths.kind))
        : wdg::loadJournal(f, paths.kind, record) && terminal(paths.kind, record);
    f.close();
    if (!valid) return false;
    if (paths.kind == 'M' &&
        (boundText || !allMeshRows(card, path, record, service, batchRows))) return false;
    if (!wdg::identify(card, path, next.file, service) || !next.file.size) return false;
    if (boundText) {
        wdg::Receipt expected;
        expected.encode(paths.kind, text.line[7], next.file);
        if (memcmp(text.line, expected.line, length)) return false;
    } else if (!wdg::sameFile(record.file, next.file)) return false;
    if (!sameReceipt(card, paths, next.receipt)) return false;
    strcpy(next.path, path);
    out = next;
    return true;
}

template <typename Card, typename Yield>
Removal removeVerified(Card &card, const Candidate &preview, Yield service, uint32_t batchRows) {
    Candidate now;
    if (!inspect(card, preview.path, now, service, batchRows) ||
        !wdg::sameFile(now.file, preview.file) ||
        !wdg::sameFile(now.receipt, preview.receipt)) return Removal::Kept;
    // Remove the source first. On any failure preserve the receipt, so a
    // surviving source can never look like it is waiting for submission.
    if (!card.remove(now.path) || card.exists(now.path)) return Removal::Failed;
    wdg::ReceiptPaths paths(now.path);
    if (!sameReceipt(card, paths, now.receipt) ||
        !card.remove(paths.current) || card.exists(paths.current)) return Removal::ReceiptLeft;
    return Removal::Removed;
}
} // namespace safeCleanup
