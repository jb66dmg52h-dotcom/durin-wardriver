#include "solo_scan.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
    solo_sweep s = {0};
    int64_t now = 2134567;
    for (unsigned i = 0; i < 33; i++) {
        assert(solo_advance(&s, now));
        assert(s.channel == i % 11 + 1);
        assert(!solo_advance(&s, now + SOLO_DWELL_US - 1));
        now += SOLO_DWELL_US + (i == 5 ? 3000000 : 0);
    }
    s = (solo_sweep){0}; /* Resume / return from cluster starts a complete sweep. */
    assert(solo_advance(&s, now) && s.channel == 1);
    ap_table t = {0};
    uint8_t b[6] = {0};
    solo_observe(&t, b);
    b[0] = 1;
    solo_observe(&t, b);
    assert(t.count == 0);
    b[0] = 2;
    for (unsigned i = 0; i < AP_CAP; i++) {
        b[5] = i;
        solo_observe(&t, b);
        solo_observe(&t, b);
        assert(t.count == i + 1 && !t.overflow);
    }
    solo_observe(&t, b);
    assert(!t.overflow);
    b[4] = 1;
    solo_observe(&t, b);
    assert(t.count == AP_CAP && t.overflow);
    puts("Solo dwell, complete sweeps, restart, deduplication and capacity: PASS");
}
