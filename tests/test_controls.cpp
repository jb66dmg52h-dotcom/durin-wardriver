#include "controls.h"
#include <cassert>
#include <cstring>
#include <cstdio>

using namespace controls;
int main() {
    KeyLock lock;
    assert(!lock.consume('l', false, true));
    assert(!lock.consume('l', true, false)); // text entry is unaffected
    assert(lock.consume('l', true, true) && lock.locked);
    assert(lock.consume('l', true, true) && lock.locked);
    lock.releaseShift();
    for (int c = 1; c < 127; ++c)
        assert(lock.consume(char(c), false, false) && lock.locked);
    lock.releaseShift(); // missed key or keyboard recovery
    assert(lock.locked);
    assert(lock.consume('l', true, false) && !lock.locked);
    assert(lock.consume('l', true, false) && !lock.locked);
    assert(lock.consume('s', true, true));
    lock.releaseShift();
    assert(!lock.consume('s', false, true));

    Prompt p;
    uint32_t t = UINT32_MAX - 50;
    assert(p.input(t, '\r', true, true) == Choice::Cancel);
    p.arm(t);
    assert(p.input(t + 5, 0, false, false) == Choice::Wait && p.open);
    assert(p.input(t + confirmMs, '\r', true, false) == Choice::Expired && !p.open);
    p.arm(t);
    assert(p.input(t + 80, '\r', false, true) == Choice::Cancel);
    assert(p.input(t + 82, '\r', true, true) == Choice::Cancel);
    p.arm(t);
    assert(p.input(t + confirmMs - 1, '\r', true, true) == Choice::Accept && !p.open);
    p.arm(t);
    assert(p.input(t + 20, '\t', false, false) == Choice::Cancel);
    p.arm(t);
    p.cancel();
    assert(p.input(t + 1, '\r', true, true) == Choice::Cancel);
    p.arm(t);
    assert(p.input(t + 1, '\r', false, false) == Choice::Accept);

    for (int i = 0; i < 12; ++i)
        assert(firstRow(i) <= i && i < firstRow(i) + visibleRows);
    assert(brightness(0) == 255 && brightness(0) > brightness(1));
    assert(brightness(1) > brightness(2) && brightness(2) > 0);
    assert(brightness(255) == 255 && !strcmp(displayName(255), "DAY"));
    for (int r = 0; r < 4; ++r) {
        auto reset = static_cast<Reset>(r);
        assert(strlen(resetHint(reset)) <= 38);
        for (int i = 0; i < 8; ++i)
            assert(review(reset, i & 1, i & 2, i & 4) == bool(i || r));
    }
    puts("ADV key lock, confirmation, brightness and restart review PASS");
}
