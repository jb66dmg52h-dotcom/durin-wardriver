#include "wdg_panel.h"

#include <cassert>
#include <initializer_list>
#include <string>

using namespace wdg;

static void fits(const Panel &p) {
    assert(*p.title && strlen(p.title) <= 19);
    assert(*p.help && *p.hint);
    for (const char *line : {p.files[0], p.files[1], p.rows[0], p.rows[1], p.help, p.hint}) {
        assert(strlen(line) <= 38);
        for (; *line; ++line) assert(*line >= ' ' && *line <= '~');
    }
}

static void totals() {
    Totals t;
    auto p = panel("IDLE", t, false, false, false);
    fits(p);
    assert(!*p.files[0] && !*p.rows[0]);
    assert(strstr(p.hint, "U / Enter"));

    t.sent = 11;
    t.duplicate = 22;
    t.skipped = 33;
    t.failed = 44;
    t.reported = {0, -1, 2, 0};
    p = panel("SOME FAILED", t, false, true, false);
    fits(p);
    assert(!strcmp(p.files[0], "Files sent 11  Duplicates 22"));
    assert(!strcmp(p.files[1], "Skipped 33  Failed 44"));
    assert(!strcmp(p.rows[0], "Rows imported 0  Captured ?"));
    assert(!strcmp(p.rows[1], "Duplicate rows 2  Rejected 0"));
    assert(p.tone == Tone::Error && strstr(p.hint, "H history"));

    t.sent = t.duplicate = 9999999;
    p = panel("SOME FAILED", t, false, true, false);
    fits(p);
    assert(!strcmp(p.files[0], "Files sent 9999999  Duplicates 9999999"));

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

static void outcomes() {
    // The same end-of-pass status can describe three different file outcomes.
    Totals t;
    auto done = [&]() { return panel("DONE", t, false, false, false); };
    assert(done().tone != Tone::Good);
    t.record(Result::Skipped);
    assert(!strcmp(done().title, "Skipped") && done().tone != Tone::Good);
    t.record(Result::Duplicate);
    assert(!strcmp(done().title, "Already on WDG") && done().tone == Tone::Good);
    t.record(Result::Sent);
    auto p = done();
    assert(p.tone == Tone::Good && strstr(p.title, "confirmed"));
    assert(!strcmp(p.files[0], "Files sent 1  Duplicates 1"));
    assert(strstr(p.rows[0], "No WDG row counts"));
    t.record(Result::Failed);
    assert(done().tone == Tone::Error);

    // A queued file or an uncertain response can follow confirmed batches.
    // Neither WDG row counts nor an earlier success confirm the held file.
    for (auto reason : {Result::Queued, Result::Uncertain, Result::CheckSD, Result::Throttled,
                        Result::Legacy, Result::Changed, Result::Unchecked}) {
        Totals held;
        held.record(reason);
        p = panel(label(reason), held, false, held.failed != 0, false);
        fits(p);
        assert(p.tone == Tone::Warning || p.tone == Tone::Error);
        assert(!strstr(p.files[1], "Failed 1") && !strstr(p.hint, "send"));
        if (reason == Result::Uncertain) assert(strstr(p.help, "unconfirmed"));
        if (reason == Result::Queued) assert(strstr(p.files[0], "Awaiting"));

        t = {};
        t.record(Result::Sent);
        t.record(Result::Failed);
        t.record(reason);
        t.reported = {10, 8, -1, -1};
        p = done();
        fits(p);
        assert(p.tone != Tone::Good);
        assert(!strcmp(p.title, panel(label(reason), t, false, true, false).title));
        assert(!strcmp(p.files[0], "Files sent 1  Duplicates 0"));
        assert(!strcmp(p.files[1], "Skipped 0  Failed 1"));
        assert(!strcmp(p.rows[0], "Rows imported 10  Captured 8"));
        assert(t.failed == (reason == Result::Queued ? 1u : 2u));
    }
}

static void states() {
    for (const char *code : {"IDLE", "DONE", "SENT", "DUP", "SKIP", "NOTHING NEW", "MORE",
                             "CANCEL", "QUEUED", "SERVER BUSY", "REVIEW", "REVIEW FILES", "LEGACY",
                             "CHANGED", "UNCHECKED", "CHECK SD", "SD WRITE RETRY", "NO SD",
                             "SET WIFI + WDG KEY", "SET WI-FI NAME", "WDG API KEY MISSING", "WIFI",
                             "TLS", "LINK OK", "FAILED", "SOME FAILED", "KEPT", "DELETE FAILED"})
        fits(panel(code, {}, false, false, false));

    Totals previous;
    previous.record(Result::Sent);
    previous.reported = {77, 22, 0, 0};
    for (auto code : {"IDLE", "NO SD", "SD WRITE RETRY", "SET WIFI + WDG KEY", "SET WI-FI NAME",
                      "WDG API KEY MISSING", "WIFI", "TLS", "LINK OK", "EMPTY", "ACTIVE",
                      "LINK CANCEL", "HISTORY UPDATED", "CLEAN", "KEPT", "DELETED", "ERROR"}) {
        auto view = panel(code, previous, false, false, false);
        fits(view);
        assert(!*view.files[0] && !*view.files[1] && !*view.rows[0] && !*view.rows[1]);
        assert(view.tone != Tone::Good);
    }
    // A cancelled connection test is separate from an interrupted upload.
    auto link = panel("LINK CANCEL", previous, false, false, false);
    assert(!strcmp(link.title, "Link test cancelled") && strstr(link.help, "No files sent"));
    auto stopped = panel("CANCEL", previous, false, false, false);
    assert(!strcmp(stopped.title, "Upload stopped") && strstr(stopped.files[0], "Files sent 1"));

    // Verifying one receipt says nothing about the rest of the previous pass.
    for (auto reason : {Result::Queued, Result::Uncertain}) {
        auto held = previous;
        held.record(Result::Failed);
        held.record(reason);
        auto verified = panel("HISTORY UPDATED", held, false, true, false);
        fits(verified);
        assert(verified.tone == Tone::Normal && !strcmp(verified.title, "Receipt updated"));
        assert(strstr(verified.help, "one held file") && strstr(verified.hint, "H history"));
        assert(!*verified.files[0] && !*verified.files[1] && !*verified.rows[0] && !*verified.rows[1]);
    }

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
    p = panel("DONE", previous, false, false, true);
    fits(p);
    assert(p.tone == Tone::Normal && !strstr(p.hint, "cancel"));
    assert(!*p.files[0] && !*p.rows[0]);

    for (const char *code : {"START", "CONNECT", "TLS", "WAIT", "MESH 8", "VERIFY", "1/96", "100%"}) {
        p = panel(code, {}, true, false, false);
        fits(p);
        assert(strstr(p.hint, "S cancel"));
    }
    assert(!strcmp(panel("1/96", {}, true, false, false).title, "File 1/96"));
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
    outcomes();
    states();
    puts("WDG panel passed confirmed and held outcomes, status hints and count bounds");
}
