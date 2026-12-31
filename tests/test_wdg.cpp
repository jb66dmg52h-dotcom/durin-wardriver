#include "wdg_http.h"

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
        operator bool() const { return !card.openFail; }
        size_t size() const { return text.size(); }
        size_t write(const uint8_t *p, size_t n) {
            text.assign(reinterpret_cast<const char *>(p), n - card.shortWrite);
            return text.size();
        }
        size_t read(uint8_t *p, size_t n) {
            memcpy(p, text.data(), n - card.shortRead);
            return n - card.shortRead;
        }
        void close() {}
    };
    bool exists(const char *path) { return data.count(path); }
    File open(const char *path, const char *) { return {*this, data[path]}; }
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
    assert(stats.check == 2 && !stats.pending);
}

static void receipts() {
    Card sd;
    const char *file = "synthetic.WDG";
    assert(readReceipt(sd, file) == Result::Pending);
    for (auto r : {Result::Failed, Result::Queued, Result::Throttled}) {
        assert(saveReceipt(sd, file, r, 200) == r);
        assert(!sd.exists(file));
    }
    MeshSummary m;
    assert(saveReceipt(sd, file, m.result, m.status) == Result::Skipped);
    assert(sd.data[file] == "skipped=no_eligible\n");
    sd.data[file] = "uploaded_http=204\n";
    assert(readReceipt(sd, file) == Result::Skipped);
    m.record(Result::Duplicate, 409);
    assert(saveReceipt(sd, file, m.result, m.status) == Result::Duplicate);
    m.record(Result::Sent, 200);
    m.record(Result::Duplicate, 409);
    assert(m.result == Result::Sent && m.status == 200 && m.batches == 3);
    assert(saveReceipt(sd, file, m.result, m.status) == Result::Sent);
    assert(sd.data[file] == "uploaded_http=200\n");
    m.record(Result::Failed, 500);
    assert(!delivered(m.result));

    for (const char *bad : {"", "uploaded_http=20", "uploaded_http=200", "uploaded_http=500\n",
                            "uploaded_http=200\nextra", "not a receipt"}) {
        sd.data[file] = bad;
        assert(readReceipt(sd, file) == Result::CheckSD);
    }
    sd.shortWrite = true;
    assert(saveReceipt(sd, file, Result::Sent, 200) == Result::CheckSD);
    assert(readReceipt(sd, file) == Result::CheckSD);
    sd.shortWrite = false;
    sd.shortRead = true;
    assert(saveReceipt(sd, file, Result::Sent, 200) == Result::CheckSD);
    sd.shortRead = false;
    sd.openFail = true;
    assert(saveReceipt(sd, file, Result::Sent, 200) == Result::CheckSD);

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

int main() {
    queueTest();
    receipts();
    responses();
    puts("WDG queue, local receipts, batch outcomes and HTTP responses: PASS");
}
