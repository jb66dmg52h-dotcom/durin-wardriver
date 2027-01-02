#include "wdg_http.h"
#include "wdg_receipt.h"

#include <cassert>
#include <map>
#include <string>

using namespace wdg;

struct Card {
    std::map<std::string, std::string> data;
    bool openFail = false, shortWrite = false, shortRead = false;

    struct File {
        Card &card;
        std::string &text;
        bool present;
        size_t pos = 0;
        operator bool() const { return present && !card.openFail; }
        size_t size() const { return text.size(); }
        size_t write(const uint8_t *p, size_t n) {
            text.assign(reinterpret_cast<const char *>(p), n - card.shortWrite);
            return text.size();
        }
        size_t read(uint8_t *p, size_t n) {
            if (n > text.size() - pos) return 0;
            n -= card.shortRead && n;
            memcpy(p, text.data() + pos, n);
            pos += n;
            return n;
        }
        void close() {}
    };
    bool exists(const char *path) { return data.count(path); }
    File open(const char *path, const char *mode) {
        static std::string absent;
        if (!exists(path) && *mode == 'r') return {*this, absent, false};
        return {*this, data[path], true};
    }
};

static void queueTest() {
    Candidate queue[96];
    for (unsigned retained : {96, 257, 400}) {
        QueueStats stats;
        for (unsigned i = 0; i < retained; ++i)
            stats.consider(queue, "old.CSV", 420, Result::Sent);
        stats.consider(queue, "skip.MCL", 500, Result::Skipped);
        stats.consider(queue, "CL00000097.CSV", 500, Result::Pending);
        assert(stats.uploaded == retained && stats.skipped == 1);
        assert(stats.pending == 1 && stats.overflow == 0);
        assert(!strcmp(queue[0].path, "CL00000097.CSV") && queue[0].bytes == 500);
        for (int i = 0; i < 96; ++i)
            stats.consider(queue, "next.CSV", 600, Result::Pending);
        stats.consider(queue, "old.MCL", 600, Result::Duplicate);
        assert(stats.pending == 96 && stats.overflow == 1 && stats.uploaded == retained + 1);
        assert(!strcmp(queue[95].path, "next.CSV"));
    }
    QueueStats stats;
    stats.consider(queue, std::string(48, 'x').c_str(), 500, Result::Pending);
    stats.consider(queue, "torn.CSV", 500, Result::CheckSD);
    for (auto state : {Result::Legacy, Result::Changed, Result::Queued, Result::Unchecked}) {
        stats.consider(queue, "held.CSV", 501, state);
        assert(!delivered(state));
    }
    assert(!stats.uploaded && stats.review == 4);
    assert(stats.check == 2 && !stats.pending);
}

static void receipts() {
    Card sd;
    const char *file = "same.CSV", *marker = "same.CSV.WDG", *mesh = "same.MCL";
    sd.data[file] = std::string(17007, 'a');
    sd.data[mesh] = sd.data[file];
    int yields = 0;
    auto service = [&]() { ++yields; return true; };
    auto read = [&]() { return readReceipt(sd, file, service); };
    assert(read() == Result::Pending);
    FileId before;
    assert(identify(sd, file, before, service) && yields == 2 && before.size == 17007);
    assert(!identify(sd, file, before, []() { return false; }));
    auto save = [&](Result r, int code) { return saveReceipt(sd, file, before, r, code, service); };
    for (auto r : {Result::Failed, Result::Throttled}) {
        assert(save(r, 200) == r && !sd.exists(marker));
    }
    assert(save(Result::Sent, 202) == Result::CheckSD);
    assert(save(Result::Sent, 204) == Result::CheckSD);
    assert(save(Result::Skipped, 0) == Result::CheckSD);
    assert(save(Result::Duplicate, 200) == Result::CheckSD);
    assert(!sd.exists(marker));

    assert(save(Result::Sent, 200) == Result::Sent && read() == Result::Sent);
    assert(readReceipt(sd, file, service, false) == Result::Unchecked);
    const std::string good = sd.data[marker];
    assert(save(Result::Duplicate, 409) == Result::CheckSD && sd.data[marker] == good);
    assert(readReceipt(sd, mesh, service) == Result::Pending);
    sd.data["same.MCL.WDG"] = good;
    assert(readReceipt(sd, mesh, service) == Result::CheckSD);
    sd.data.erase("same.MCL.WDG");
    MeshSummary m;
    assert(saveReceipt(sd, mesh, before, m.result, m.status, service) == Result::Skipped);
    assert(readReceipt(sd, mesh, service) == Result::Skipped && read() == Result::Sent);
    sd.data[mesh].push_back('b');
    assert(readReceipt(sd, mesh, service) == Result::Changed);
    m.record(Result::Duplicate, 409);
    m.record(Result::Sent, 200);
    m.record(Result::Duplicate, 409);
    assert(m.result == Result::Sent && m.status == 200 && m.batches == 3);
    m.record(Result::Failed, 500);
    assert(!delivered(m.result));

    sd.data[file][12345] = 'b'; // Same name, length and leading 8 KiB.
    assert(read() == Result::Changed);
    sd.data[file][12345] = 'a';
    sd.data[file].resize(500);
    assert(read() == Result::Changed);
    sd.data.erase(file);
    assert(read() == Result::CheckSD);
    sd.data[file] = std::string(17007, 'a');
    assert(read() == Result::Sent);
    for (size_t n = 0; n < good.size(); ++n) {
        sd.data[marker] = good.substr(0, n);
        assert(read() == Result::CheckSD);
        sd.data[marker] = good;
        sd.data[marker][n] ^= 1;
        assert(read() == Result::CheckSD);
    }
    sd.data[marker] = good + "extra";
    assert(read() == Result::CheckSD);
    sd.data.erase(marker);
    sd.data[file][12345] = 'b'; // Changed between opening and receipt write.
    assert(save(Result::Sent, 200) == Result::Changed && read() == Result::Changed);
    sd.data[file][12345] = 'a';
    sd.data.erase(marker);
    assert(save(Result::Queued, 202) == Result::Queued && read() == Result::Queued);
    sd.data.erase(marker);
    assert(save(Result::Duplicate, 409) == Result::Duplicate && read() == Result::Duplicate);
    sd.data.erase(marker);
    for (auto old : {"uploaded_http=200\n", "uploaded_http=409\n", "uploaded_http=204\n",
                     "skipped=no_eligible\n"}) {
        sd.data["same.WDG"] = old;
        assert(read() == Result::Legacy && !delivered(read()));
        assert(save(Result::Sent, 200) == Result::CheckSD);
    }
    sd.data["same.WDG"] = "uploaded_http=202\n";
    assert(read() == Result::Queued);
    for (auto bad : {"", "uploaded_http=20", "uploaded_http=200", "uploaded_http=500\n",
                     "uploaded_http=200\nextra", "not a receipt"}) {
        sd.data["same.WDG"] = bad;
        assert(read() == Result::CheckSD);
    }
    sd.data.erase("same.WDG");
    sd.shortWrite = true;
    assert(save(Result::Sent, 200) == Result::CheckSD && read() == Result::CheckSD);
    sd.data.erase(marker);
    sd.shortWrite = false;
    sd.shortRead = true;
    assert(save(Result::Sent, 200) == Result::CheckSD && read() == Result::CheckSD);
    assert(!identify(sd, file, before, service));
    sd.shortRead = false;
    sd.openFail = true;
    assert(read() == Result::CheckSD);
    sd.data.erase(marker);
    assert(save(Result::Sent, 200) == Result::CheckSD);
    assert(!ReceiptPaths(std::string(60, 'x').append(".CSV").c_str()).kind);
    puts("Receipts PASS: full file, changed bytes, names, every truncation, holds and I/O faults");

    Totals t;
    for (auto r : {Result::Sent, Result::Skipped, Result::Duplicate, Result::Failed, Result::Queued})
        t.record(r);
    assert(t.sent == 1 && t.duplicate == 1 && t.skipped == 1 && t.failed == 1);
    assert(t.stop == Result::Queued);
}

static Reply read(const std::string &wire, int eof = -1) {
    size_t i = 0;
    return readReply([&]() -> int {
        return i < wire.size() ? static_cast<unsigned char>(wire[i++]) : eof;
    });
}

static void responses() {
    const std::string ok = "HTTP/1.1 200 OK\r\n";
    const std::string json = "{\"ok\":true}";
    const std::string chunked = ok + "Transfer-Encoding: chunked\r\n\r\n";
    for (const char *bad : {"", "{}", "<html>error</html>", "{\"ok\":false}", "{\"ok\": false}",
                            "{\"ok\":\r\nfalse}", "{\"ok\":\"true\"}", "{\"nested\":{\"ok\":true}}",
                            "{\"ok\":true,\"error\":\"rejected\"}", "{\"ok\":true}garbage",
                            "{\"ok\":true,\"success\":false}", "{\"ok\":true"}) {
        assert(read(ok + "\r\n" + bad).result == Result::Failed);
    }
    assert(read(ok + "\r\n" + json).result == Result::Sent);
    assert(read(ok + "Content-Length: 11\r\n\r\n" + json).result == Result::Sent);
    assert(read(ok + "Content-Length: 11 \t\r\n\r\n" + json).result == Result::Sent);
    assert(read(ok + "Transfer-Encoding: chunked \t\r\n\r\nb\r\n" + json +
                "\r\n0\r\n\r\n").result == Result::Sent);
    assert(read(ok + "Retry-After: 12 \t\r\n\r\n" + json).retryAfter == 12);
    for (auto len : {"+11", "11xyz", "", "   ", "11 1"})
        assert(read(ok + "Content-Length: " + len + "\r\n\r\n" + json).result == Result::Failed);
    assert(read(ok + "Content-Length: 11 \r\nTransfer-Encoding: chunked\r\n\r\n" +
                json).result == Result::Failed);
    assert(read(ok + "Content-Length: 12\r\n\r\n" + json).result == Result::Failed);
    assert(read(ok + "Content-Length: 9000\r\n\r\n" + json).result == Result::Failed);
    assert(read(ok + "\r\n" + json, -2).result == Result::Failed);
    assert(read(ok + "\r\n{\"pad\":\"" + std::string(600, 'x') +
                "\",\"ok\":false}").result == Result::Failed);
    assert(read(chunked + "4\r\n{\"ok\r\n7\r\n\":true}\r\n0\r\n\r\n").result == Result::Sent);
    assert(read(chunked + "b\r\n" + json + "\r\n").result == Result::Failed);
    assert(read("HTTP/1.1 202 Accepted\r\n\r\n{\"job_id\":\"example\"}").result == Result::Queued);
    assert(read("HTTP/1.1 409 Conflict\r\n\r\n{\"error\":\"duplicate_upload\"}").result ==
           Result::Duplicate);
    assert(read("HTTP/1.1 409 Conflict\r\n\r\n{\"note\":\"duplicate_upload\"}").result ==
           Result::Failed);
    assert(read("HTTP/1.1 500 Error\r\n\r\n" + json).result == Result::Failed);
    Totals totals;
    auto response = read(ok + "\r\n{\"ok\":true,\"imported\":12,\"captured\":0}");
    totals.reported.add(response.reported);
    assert(totals.reported.imported == 12 && totals.reported.captured == 0);
    response = read(ok + "\r\n{\"success\":true,\"imported\":3,\"captured\":0.1}");
    totals.reported.add(response.reported);
    assert(totals.reported.imported == 15 && totals.reported.captured == 0);
    response = read(ok + "\r\n{\"ok\":false,\"imported\":99}");
    assert(response.reported.imported == -1 && response.result == Result::Failed);
    assert(read(ok + "\r\n{\"ok\":true,\"imported\":-4}").reported.imported == -1);
    assert(read(ok + "\r\n{\"ok\":true,\"job_id\":null}").result == Result::Sent);
    auto limited = read("HTTP/1.1 429 Slow down\r\nRetry-After: 300\r\n\r\n{}");
    assert(limited.retryAfter == 300 && !delivered(limited.result));
}

static void uploadJobs() {
    const std::string ok = "HTTP/1.1 200 OK\r\n\r\n";
    const std::string accepted = "HTTP/1.1 202 Accepted\r\n\r\n";
    const std::string conflict = "HTTP/1.1 409 Conflict\r\n\r\n";
    for (const auto &prefix : {ok, accepted}) {
        auto r = read(prefix + R"({"ok":true,"job_id":"AbC-123_a.1","imported":7})");
        assert(r.result == Result::Queued && !strcmp(r.job, "AbC-123_a.1"));
        assert(r.reported.imported == 7 && !r.conflict);
        r = read(prefix + R"({"job_id":9007199254740991})");
        assert(r.result == Result::Queued && !strcmp(r.job, "9007199254740991"));
        for (const char *id : {"0", "-1", "1.0", "1e2", "01", "9007199254740992",
                               "true", "{}", "[]", R"("")", R"("a/b")", R"("a b")",
                               R"("a\u0000b")", R"("a\uZZZZb")"}) {
            r = read(prefix + R"({"ok":true,"job_id":)" + id + "}");
            assert(!r.job[0] && !delivered(r.result));
        }
    }
    const std::string token(64, 'z');
    auto r = read(ok + R"({"job_id":")" + token + "\"}");
    assert(r.result == Result::Queued && r.job == token);
    r = read(ok + R"({"ok":true,"job_id":")" + token + "z\"}");
    assert(!delivered(r.result) && !r.job[0]);

    for (const char *bad : {"", "{", R"({"ok":true})", R"({"job_id":1,"job_id":2})",
                            R"({"nested":{"job_id":"other"}})", R"({"job_id":3}extra)"}) {
        r = read(accepted + bad);
        assert(r.result == Result::Queued && !r.job[0]);
    }
    r = read(accepted + R"({"job_id":3})", -2);
    assert(r.result == Result::Queued && !r.job[0]);
    for (const char *bad : {R"({"ok":true,"ok":false})", R"({"ok":true,"OK":true})",
                            R"({"ok":true,"o\u006b":false})", R"({"ok\u0000bad":true})",
                            R"({"ok":true,"job_id":null,"job_id":1})",
                            R"({"ok":true,"error":false,"error":"failed"})",
                            R"({"ok":true,"status":"processing"})"}) {
        r = read(ok + bad);
        assert(!delivered(r.result) && !r.job[0]);
    }
    for (const char *flag : {R"("partial":true)", R"("status":"partial")", R"("rejected":1)",
                             R"("rejected":1e-900)", R"("rejected":"5")", R"("failed":true)",
                             R"("errorS":["failed"])", R"("queued":true)", R"("Pending":true)",
                             R"("ReJected":1)", R"("COMPLETE":false)", R"("status":"pending")",
                             R"("result":{"partial":true})", R"("response":{"rejected":5})"}) {
        assert(!delivered(read(ok + R"({"ok":true,)" + flag + "}").result));
        assert(!delivered(read(conflict + R"({"code":"duplicate_upload",)" + flag + "}").result));
    }
    assert(!delivered(read(conflict + R"({"code":"duplicate_upload","error":"invalid"})").result));
    assert(!delivered(read(conflict + R"({"duplicate_upload":true,"job_id":"later"})").result));
    assert(!delivered(read(conflict + R"({"duplicate_upload":true,"ok":true,"success":false})").result));
    assert(read(conflict + R"({"ok":false,"code":"duplicate_upload"})").result == Result::Duplicate);
    assert(read(conflict + R"({"code":"duplicate_upload","duplicates":3})").reported.duplicates == 3);
    r = read(ok + R"({"ok":true,"rejected":4})");
    assert(!delivered(r.result) && r.reported.rejected == 4 && r.conflict);
    assert(read(ok + R"({"ok":true,"partial":true})").conflict);
    assert(read(ok + R"({"ok":false})").conflict);
    assert(!read(ok + R"({"ok":true,"job_id":42})").conflict);
    r = read(ok + R"({"ok":true,"JOB_ID":"other"})");
    assert(!delivered(r.result) && !r.job[0]);
    r = read(ok + R"({"ok":true,"duplicates":17,"rejected":0})");
    assert(r.result == Result::Sent && r.reported.duplicates == 17 && r.reported.rejected == 0);
}

static void historyResponses() {
    const std::string ok = "HTTP/1.1 200 OK\r\n";
    const std::string chunks = ok + "Transfer-Encoding: chunked\r\n\r\n";
    const std::string json = R"({"ok":true})";
    std::unique_ptr<char[]> body;
    auto fetch = [&](const std::string &wire, int eof = -1) {
        body.reset(new char[1]); // No earlier result can survive an error.
        size_t i = 0;
        auto r = readReply([&]() -> int {
            return i < wire.size() ? static_cast<unsigned char>(wire[i++]) : eof;
        }, &body);
        assert(!delivered(r.result) && !r.job[0]);
        return r;
    };
    for (const auto &wire : {ok + "\r\n" + json, ok + "Content-Length: 11\r\n\r\n" + json,
                             chunks + "4\r\n{\"ok\r\n7\r\n\":true}\r\n0\r\nX-Test: yes\r\n\r\n"}) {
        auto r = fetch(wire);
        assert(r.status == 200 && body && body.get() == json);
    }
    const std::string full(8192, 'x');
    fetch(ok + "\r\n" + full);
    assert(body && body.get() == full);
    fetch(ok + "\r\n" + json, -2);
    assert(!body);
    for (const auto &bad : {ok + "\r\n" + full + 'x', ok + "\r\n" + json + '\0',
                            ok + "Content-Length: 12\r\n\r\n" + json,
                            ok + "Content-Length : 11\r\n\r\n" + json,
                            ok + "Content-Length: 11\r\nContent-Length: 11\r\n\r\n" + json,
                            chunks + "b\r\n" + json + "\r\n0\r\n",
                            chunks + "+b\r\n" + json + "\r\n0\r\n\r\n",
                            chunks + "0\r\nContent-Length: 0\r\n\r\n",
                            chunks + "2000\r\n" + full + "\r\n1\r\nx\r\n0\r\n\r\n",
                            "HTTP/1.1 202 Accepted\r\n\r\n" + json}) {
        fetch(bad);
        assert(!body);
    }
    auto r = fetch("HTTP/1.1 429 Busy\r\nRetry-After: 123\r\n\r\n{}");
    assert(!body && r.status == 429 && r.retryAfter == 123);
}

int main() {
    queueTest();
    receipts();
    responses();
    uploadJobs();
    historyResponses();
    puts("WDG queue, local receipts, batch outcomes and HTTP responses: PASS");
}
