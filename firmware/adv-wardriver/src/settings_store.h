#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Small SD root text files. The caller owns the mount, serializes operations,
// and checks the setting's meaning. This is a single-file transaction only.
namespace settingsStore {
namespace detail {

constexpr size_t maxBytes = 1024;
constexpr size_t maxPath = 32;

struct Paths {
    const char *target;
    char tmp[maxPath + 5], legacy[maxPath + 5], spare[maxPath + 5];
    char backup[maxPath + 5], upperBackup[maxPath + 5];

    bool init(const char *name) {
        if (!name || name[0] != '/' || !name[1] || name[1] == '.') return false;
        size_t n = 1;
        for (; name[n]; ++n) {
            char c = name[n];
            if (n >= maxPath || !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                                 (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.'))
                return false;
        }
        if (name[n - 1] == '.') return false;
        target = name;
        auto add = [=](char *out, const char *suffix) {
            memcpy(out, name, n);
            memcpy(out + n, suffix, 5);
        };
        add(tmp, ".tmp");
        add(legacy, ".TMP");
        add(spare, ".new");
        add(backup, ".bak");
        add(upperBackup, ".BAK");
        return true;
    }
};

enum class State { Missing, Ready, Error };

// An open failure on a known file is not absence. On destructive paths also
// try opening names reported absent, since exists() can fail under SD stress.
template <class Card>
State inspect(Card &sd, const char *path, const char *expected = nullptr, size_t length = 0) {
    const bool present = sd.exists(path);
    auto file = sd.open(path, "r");
    if (!file) return present || sd.exists(path) ? State::Error : State::Missing;
    const size_t size = file.size();
    bool ok = !file.isDirectory() && size <= maxBytes && (!expected || size == length);
    uint8_t block[32];
    for (size_t offset = 0; ok && offset < size;) {
        size_t n = size - offset;
        if (n > sizeof(block)) n = sizeof(block);
        ok = file.read(block, n) == n && (!expected || !memcmp(block, expected + offset, n));
        offset += n;
    }
    file.close();
    return ok ? State::Ready : State::Error;
}

template <class Card>
bool removeCopy(Card &sd, const char *path, bool strict = false) {
    const bool present = sd.exists(path);
    if (!strict && !present && !sd.exists(path)) return true;
    auto file = sd.open(path, "r");
    if (!file) return !present && !sd.exists(path);
    const bool dir = file.isDirectory();
    file.close();
    if (dir || !sd.remove(path) || sd.exists(path)) return false;
    return !strict || inspect(sd, path) == State::Missing;
}

template <class Card>
bool cleanTemps(Card &sd, const Paths &p, bool strict = false) {
    return removeCopy(sd, p.tmp, strict) && removeCopy(sd, p.legacy, strict) &&
           removeCopy(sd, p.spare, strict);
}

template <class Card>
bool hasTemp(Card &sd, const Paths &p) {
    return sd.exists(p.tmp) || sd.exists(p.legacy) || sd.exists(p.spare);
}

// Removing the backup is the commit point. If both names survive a reset,
// the backup still owns the last committed bytes. Move the unconfirmed
// replacement aside before restoring it, so a failed rename is retryable.
template <class Card>
bool rollback(Card &sd, const Paths &p, const char *backup, State target) {
    if (target == State::Error || inspect(sd, backup) != State::Ready) return false;
    if (target == State::Ready) {
        if (!cleanTemps(sd, p) || !sd.rename(p.target, p.tmp)) return false;
    }
    if (inspect(sd, p.target) != State::Missing || !sd.rename(backup, p.target) ||
        inspect(sd, p.target) != State::Ready) return false;
    return cleanTemps(sd, p);
}

template <class Card>
bool settle(Card &sd, const Paths &p, bool rewrite) {
    const char *bak = sd.exists(p.backup) ? p.backup :
                      sd.exists(p.upperBackup) ? p.upperBackup : nullptr;
    // No boot work (and no noisy opens of missing files) on a clean card.
    if (!rewrite && !bak && !hasTemp(sd, p)) return true;
    const State target = inspect(sd, p.target);
    if (target == State::Error) return false;
    if (bak) return rollback(sd, p, bak, target);
    if (target == State::Ready) return cleanTemps(sd, p);
    // A legacy .tmp/.TMP may be a partial first save or the only remaining
    // copy. Never boot from it. An explicit rewrite uses a separate .new
    // until the replacement is verified, preserving that lone temporary.
    return rewrite || !hasTemp(sd, p);
}

} // namespace detail

template <class Card>
bool recover(Card &sd, const char *path) {
    detail::Paths p;
    return p.init(path) && detail::settle(sd, p, false);
}

template <class Card>
bool replace(Card &sd, const char *path, const char *bytes, size_t length) {
    using namespace detail;
    Paths p;
    if (!bytes || length > maxBytes || memchr(bytes, 0, length) || !p.init(path) ||
        !settle(sd, p, true)) return false;
    const State original = inspect(sd, path);
    if (original == State::Error || inspect(sd, p.backup) != State::Missing ||
        sd.exists(p.upperBackup)) return false;

    const State temp = inspect(sd, p.tmp);
    if (temp == State::Error) return false;
    const char *stage = temp == State::Ready || sd.exists(p.legacy) ? p.spare : p.tmp;
    if (stage == p.spare && inspect(sd, stage) == State::Error) return false;
    auto file = sd.open(stage, "w");
    if (!file) return false;
    size_t n = length ? file.write(reinterpret_cast<const uint8_t *>(bytes), length) : 0;
    file.flush();
    file.close();
    if (n != length || inspect(sd, stage, bytes, length) != State::Ready) return false;

    if (original == State::Ready &&
        (!sd.rename(path, p.backup) || inspect(sd, p.backup) != State::Ready)) return false;
    const bool moved = inspect(sd, path) == State::Missing && sd.rename(stage, path);
    if (!moved || inspect(sd, path, bytes, length) != State::Ready ||
        (original == State::Ready && (!sd.remove(p.backup) || sd.exists(p.backup)))) {
        if (original == State::Ready) rollback(sd, p, p.backup, inspect(sd, path));
        else if (moved && inspect(sd, stage) == State::Missing) sd.rename(path, stage);
        return false;
    }
    return cleanTemps(sd, p);
}

// Explicit forget never runs recovery. Remove every recovery source before
// the live value, and never claim success if an earlier deletion failed.
template <class Card>
bool forget(Card &sd, const char *path) {
    using namespace detail;
    Paths p;
    if (!p.init(path) || !cleanTemps(sd, p, true) || !removeCopy(sd, p.backup, true) ||
        !removeCopy(sd, p.upperBackup, true) || !removeCopy(sd, path, true)) return false;
    auto root = sd.open("/", "r");
    if (!root) return false;
    const bool mounted = root.isDirectory();
    root.close();
    return mounted && !hasTemp(sd, p) && !sd.exists(p.backup) &&
           !sd.exists(p.upperBackup) && !sd.exists(path);
}

} // namespace settingsStore
