#include "wdg_panel.h"

#include <cassert>
#include <initializer_list>
#include <string>

using namespace wdg;

static void fits(const Panel &p) {
    assert(*p.title && strlen(p.title) <= 19);
    for (const char *line : {p.files[0], p.files[1], p.rows[0], p.rows[1], p.help, p.hint}) {
        assert(*line && strlen(line) <= 38);
        for (; *line; ++line) assert(*line >= ' ' && *line <= '~');
    }
}

static void totals() {
    Totals t;
    auto p = panel("IDLE", t, false, false, false);
    fits(p);
    assert(strstr(p.rows[0], "No row counts") && strstr(p.rows[1], "points"));
    assert(strstr(p.hint, "U / Enter"));

    t.sent = 11;
    t.duplicate = 22;
    t.skipped = 33;
    t.failed = 44;
    t.reported = {0, -1, 2, 0};
    p = panel("SOME FAILED", t, false, true, false);
    fits(p);
    assert(!strcmp(p.files[0], "Files sent 11  Dup 22"));
    assert(!strcmp(p.files[1], "Skipped 33  Failed 44"));
    assert(!strcmp(p.rows[0], "Rows imported 0  Captured ?"));
    assert(!strcmp(p.rows[1], "Duplicate rows 2  Rejected 0"));
    assert(p.tone == Tone::Error && strstr(p.hint, "H history"));

    t.sent = t.duplicate = t.skipped = t.failed = UINT32_MAX;
    for (int64_t n : std::initializer_list<int64_t>{INT64_MIN, -1, 0, 999999, 1000000, UINT32_MAX,
                                                   9999999999LL, 10000000000LL, INT64_MAX}) {
        t.reported = {n, n, n, n};
        p = panel("DONE", t, false, false, false);
        fits(p);
        assert(!strcmp(p.files[0], "Files sent 4294967295  Dup 4294967295"));
        assert(!strcmp(p.files[1], "Skipped 4294967295  Failed 4294967295"));
        if (n < 0) continue;
        auto expected = n >= 10000000000LL ? "10B+" : std::to_string(n);
        for (const auto &line : p.rows) {
            const char *first = strstr(line, expected.c_str());
            assert(first && strstr(first + expected.size(), expected.c_str()));
        }
    }
}

static void states() {
    for (const char *code : {"IDLE", "DONE", "SENT", "DUP", "SKIP", "NOTHING NEW", "MORE",
                             "CANCEL", "QUEUED", "SERVER BUSY", "REVIEW", "REVIEW FILES", "LEGACY",
                             "CHANGED", "UNCHECKED", "CHECK SD", "SD WRITE RETRY", "NO SD",
                             "SET WIFI + WDG KEY", "SET WI-FI NAME", "WDG API KEY MISSING", "WIFI",
                             "TLS", "LINK OK", "FAILED", "SOME FAILED", "KEPT", "DELETE FAILED"})
        fits(panel(code, {}, false, false, false));

    Totals queued;
    queued.record(Result::Queued);
    auto p = panel(label(queued.stop), queued, false, false, false);
    assert(p.tone == Tone::Warning && strstr(p.title, "Queued"));
    assert(strstr(p.hint, "history") && !strstr(p.hint, "send"));
    p = panel("REVIEW FILES", {}, false, false, false);
    assert(p.tone == Tone::Warning && strstr(p.help, "history"));
    p = panel("WDG API KEY MISSING", {}, false, true, false);
    assert(strstr(p.help, "/wdg_api_key.txt"));
    p = panel("SET WI-FI NAME", {}, false, true, false);
    assert(strstr(p.hint, "6 Settings"));
    p = panel("DONE", {}, false, false, true);
    fits(p);
    assert(p.tone == Tone::Normal && !strstr(p.hint, "cancel"));

    for (const char *code : {"START", "CONNECT", "TLS", "WAIT", "MESH 8", "VERIFY", "1/96", "100%"}) {
        p = panel(code, {}, true, false, false);
        fits(p);
        assert(strstr(p.hint, "S cancel"));
    }
    assert(strstr(panel("82%", {}, true, false, false).title, "82%"));
    for (bool running : {false, true}) {
        std::string unknown = "PRIVATE" + std::string(500, 'x');
        p = panel(unknown.c_str(), {}, running, true, false);
        fits(p);
        assert(!strstr(p.title, "PRIVATE"));
        if (!running) assert(p.tone == Tone::Error);
        fits(panel(nullptr, {}, running, false, false));
    }
}

int main() {
    totals();
    states();
    puts("WDG panel passed state, key hints, count bounds and unavailable totals");
}
