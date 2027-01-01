#include "settings_store.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <map>
#include <set>
#include <string>

namespace {
using namespace settingsStore;
using std::string;
const string base = "/setting.txt";
const string tmp = base + ".tmp", oldTmp = base + ".TMP", bak = base + ".bak";
const string spare = base + ".new", upperBak = base + ".BAK";
const string before = "previous", after = "replacement";
struct Cut {};

// Synthetic files only. The fake rename even permits replacing its destination,
// so the store must not depend on FAT's refusal to overwrite an existing file.
struct Card {
    std::map<string, string> files;
    std::set<string> directories{"/"};
    string denyRead, shortRead, denyWrite, denyRemove, denyRenameTo, hidden;
    bool mounted = true, fat = false, damageClose = false, damageRename = false;
    size_t limit = SIZE_MAX, mutations = 0, cut = SIZE_MAX;
    unsigned renames = 0, rejectRename = 0;

    string key(string name) const {
        if (fat)
            for (char &c : name)
                if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        return name;
    }
    void checkpoint() {
        if (++mutations == cut) throw Cut{};
    }
    bool exists(const char *name) const {
        auto path = key(name);
        return mounted && path != hidden && (files.count(path) || directories.count(path));
    }
    struct File {
        Card &sd;
        string name;
        bool valid, writing;
        size_t pos = 0;
        operator bool() const { return valid; }
        bool isDirectory() const { return sd.directories.count(name); }
        size_t size() const { return isDirectory() ? 0 : sd.files.at(name).size(); }
        size_t read(uint8_t *dst, size_t n) {
            assert(valid && !isDirectory() && !writing);
            n = std::min(n, size() - pos);
            if (n && sd.shortRead == name) --n;
            memcpy(dst, sd.files.at(name).data() + pos, n);
            pos += n;
            return n;
        }
        size_t write(const uint8_t *src, size_t n) {
            assert(valid && writing);
            auto count = std::min(sd.limit, n);
            sd.files.at(name).assign(reinterpret_cast<const char *>(src), count);
            sd.checkpoint();
            return count;
        }
        void flush() { assert(valid && writing); }
        void close() {
            assert(valid);
            valid = false;
            if (writing) {
                if (sd.damageClose && size()) sd.files.at(name).front() ^= 1;
                sd.checkpoint();
            }
        }
    };
    File open(const char *name, const char *mode) {
        string path = key(name);
        if (!strcmp(mode,"r"))
            return {*this, path, mounted && path != denyRead &&
                     (files.count(path) || directories.count(path)), false};
        assert(!strcmp(mode,"w"));
        if (!mounted || denyWrite == path || directories.count(path))
            return {*this, path, false, false};
        files[path].clear();
        checkpoint();
        return {*this, path, true, true};
    }
    bool rename(const char *from, const char *to) {
        auto src = key(from), dst = key(to);
        if (++renames == rejectRename || !mounted || denyRenameTo == dst || !files.count(src))
            return false;
        files[dst] = files.at(src);
        files.erase(src);
        if (damageRename && src == tmp && dst == base) files[dst] = "wrong";
        checkpoint();
        return true;
    }
    bool remove(const char *name) {
        auto path = key(name);
        if (!mounted || denyRemove == path || !files.erase(path)) return false;
        checkpoint();
        return true;
    }
};

bool save(Card &card, const string &value = after) {
    return replace(card, base.c_str(), value.c_str(), value.size());
}
void verify(Card &card, const string &expected) {
    assert(recover(card, base.c_str()));
    assert(card.files.size() == 1 && card.files.at(base) == expected);
}

void interruptedReplace() {
    Card good;
    good.files[base] = before;
    assert(save(good));
    verify(good, after);
    for (size_t i = 1; i <= good.mutations; ++i) {
        Card card;
        card.files[base] = before;
        card.cut = i;
        try { save(card); assert(false); } catch (Cut &) {}
        verify(card, i == good.mutations ? after : before);
        assert(save(card));
        verify(card, after);
    }

    // Another interruption can occur while undoing the first one.
    Card both;
    both.files = {{base,after},{bak,before}};
    Card restored = both;
    verify(restored, before);
    for (size_t i = 1; i <= restored.mutations; ++i) {
        Card card = both;
        card.cut = i;
        try { recover(card, base.c_str()); assert(false); } catch (Cut &) {}
        verify(card, before);
    }
}

void ioErrors() {
    for (unsigned fault = 0; fault < 10; ++fault) {
        Card card;
        card.files[base] = before;
        if (fault == 0) card.denyRead = base;
        if (fault == 1) card.shortRead = base;
        if (fault == 2) card.denyWrite = tmp;
        if (fault == 3) card.damageClose = true;
        if (fault == 4) card.rejectRename = 1;
        if (fault == 5) card.rejectRename = 2;
        if (fault == 6) card.denyRemove = bak;
        if (fault == 7) card.damageRename = true;
        if (fault == 8) card.shortRead = tmp;
        if (fault == 9) card.denyRenameTo = base; // Installation and rollback both fail.
        assert(!save(card));
        Card reboot;
        reboot.files = card.files;
        verify(reboot, before);
        assert(save(reboot));
        verify(reboot, after);
    }
    for (size_t n = 0; n < after.size(); ++n) {
        Card card;
        card.files[base] = before;
        card.limit = n;
        assert(!save(card));
        verify(card, before);
    }
    Card card;
    card.files[base] = before;
    card.hidden = base;
    card.rejectRename = 2;
    assert(!save(card));
    verify(card, before);
    card.files[bak] = before;
    card.files[base] = after;
    card.denyRead = bak;
    const auto originals = card.files;
    assert(!recover(card, base.c_str()) && card.files == originals);
}

void firstUseAndLegacy() {
    for (auto side : {tmp, oldTmp}) {
        Card card;
        card.files[side] = "unverified";
        assert(!recover(card, base.c_str()) && card.files.at(side) == "unverified");
        card.limit = 2;
        assert(!save(card));
        assert(!recover(card, base.c_str()) && card.files.at(side) == "unverified");
        card.limit = SIZE_MAX;
        assert(save(card));
        verify(card, after);
        card.files = {{side,"partial"},{bak,before}};
        verify(card, before);
    }
    // Reset during first provision or an explicit rewrite of a lone temp.
    for (bool legacy : {false, true}) {
        Card complete;
        if (legacy) complete.files[tmp] = "unverified";
        assert(save(complete));
        for (size_t i = 1; i <= complete.mutations; ++i) {
            Card partial;
            if (legacy) partial.files[tmp] = "unverified";
            partial.cut = i;
            try { save(partial); assert(false); } catch (Cut &) {}
            if (partial.files.count(base)) {
                verify(partial, after);
            } else {
                assert(!recover(partial, base.c_str()));
                if (legacy) assert(partial.files.at(tmp) == "unverified");
                assert(save(partial));
                verify(partial, after);
            }
        }
    }
    Card card;
    card.files[tmp] = "only";
    card.hidden = tmp;
    card.limit = 1;
    assert(!save(card) && card.files.at(tmp) == "only");
    card = Card{};
    card.fat = true;
    card.files[tmp] = "first";
    assert(save(card, ""));
    verify(card, "");
    assert(save(card, "x\n y \n"));
    verify(card, "x\n y \n");
    card.files.clear();
    card.damageRename = true;
    assert(!save(card) && !card.files.count(base));
    card.damageRename = false;
    assert(save(card, string(1024,'b')));
    verify(card, string(1024,'b'));
    assert(!save(card, string(1025,'b')) && !save(card, string("a\0b",3)));
    verify(card, string(1024,'b'));
}

void deletion() {
    Card initial;
    for (const auto &name : {base,tmp,oldTmp,spare,bak,upperBak})
        initial.files[name] = "sample";
    initial.files["/other.txt"] = "keep";
    for (const auto &entry : initial.files) {
        if (entry.first == "/other.txt") continue;
        Card card = initial;
        card.denyRemove = entry.first;
        assert(!forget(card, base.c_str()) && card.files.count(base));
        card.denyRemove.clear();
        card.hidden = entry.first;
        assert(forget(card, base.c_str()) && forget(card, base.c_str()));
        assert(recover(card, base.c_str()));
        assert(card.files.size() == 1 && card.files.at("/other.txt") == "keep");
    }
    for (size_t i = 1; i <= 6; ++i) {
        Card card = initial;
        card.cut = i;
        try { forget(card, base.c_str()); assert(false); } catch (Cut &) {}
        assert(card.files.count(base) || card.files.size() == 1);
        assert(forget(card, base.c_str()) && card.files.size() == 1);
    }
    Card card;
    card.mounted = false;
    assert(!forget(card, base.c_str()) && !save(card));
    card.mounted = true;
    card.directories.insert(base);
    assert(!forget(card, base.c_str()) && !save(card));
    for (auto name : {"", "/", "../else", "/sub/file", "/..", "/bad\\name",
                      "/abcdefghijklmnopqrstuvwxyz0123456789"}) {
        assert(!recover(card, name) && !replace(card, name, "", 0) && !forget(card, name));
    }
    assert(!card.mutations);
}
} // namespace

int main() {
    interruptedReplace();
    ioErrors();
    firstUseAndLegacy();
    deletion();
    puts("Settings replacement, interrupted recovery, retries and explicit deletion: PASS");
}
