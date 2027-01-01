#include "wdg_history.h"
#include <cassert>
#include <cstdio>
#include <string>

using namespace wdg;
using M = HistoryMatch;
using std::string;

static const char sha[] = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
static const HistoryQuery csv{"drive.csv", 321, sha, "abc.9_3-8", false};
static const string row = R"({"endpoint":"upload-csv","filename":"drive.csv","file_size":321,"created_at":"2026-07-14","result":)";
static const string done = R"({"job_id":"abc.9_3-8","ok":true,"status":"done","imported":7,"captured":8,"duplicates":1,"rejected":0})";
static const string one = row + done + "}";
static const string payload = R"({"ok":true,"uploads":[)" + one + "]}";

static void expect(const string &body, M::State wanted, const HistoryQuery &q = csv) {
    const auto got = matchHistory(body.c_str(), q);
    if (got.state != wanted)
        fprintf(stderr, "Expected %d, received %d for %.500s\n", int(wanted), int(got.state), body.c_str());
    assert(got.state == wanted);
    if (wanted != M::Confirmed)
        assert(got.reported.imported == -1 && got.reported.captured == -1 &&
               got.reported.duplicates == -1 && got.reported.rejected == -1);
}

static string replace(string body, const string &from, const string &to) {
    const auto at = body.find(from);
    assert(at != string::npos);
    return body.replace(at, from.size(), to);
}

static void identity() {
    expect(payload, M::Confirmed);
    const auto counts = matchHistory(payload.c_str(), csv).reported;
    assert(counts.imported == 7 && counts.captured == 8 && counts.duplicates == 1 && counts.rejected == 0);
    for (auto key : {"history", "results", "data"})
        expect(replace(payload, "uploads", key), M::Confirmed);
    expect("[" + one + "]", M::Confirmed);
    expect("[]", M::Missing);
    expect("[" + one + "," + one + "]", M::Ambiguous);
    expect("[" + one + "," + row + "{}}]", M::Ambiguous);
    expect(replace(payload, "abc.9_3-8", "ABC.9_3-8"), M::Ambiguous);
    expect(replace(payload, "drive.csv", "DRIVE.csv"), M::Invalid);
    expect(replace(payload, "321", "320"), M::Invalid);
    expect(replace(payload, "upload-csv", "upload"), M::Invalid);
    expect(replace(payload, "endpoint", "missing"), M::Invalid);
    const HistoryQuery noJob{"drive.csv", 321, sha, nullptr, false};
    expect(payload, M::Possible, noJob);
    auto byHash = replace(payload, R"("job_id":"abc.9_3-8")", string(R"("sha256":")") + sha + "\"");
    expect(byHash, M::Confirmed, noJob);
    expect(replace(byHash, "abcdef", "ABCDEF"), M::Confirmed);
    expect(replace(byHash, "abcdef", "0bcdef"), M::Ambiguous);
    expect(replace(byHash, "abcdef", ""), M::Invalid);
    expect(replace(byHash, "abcdef", "zbcdef"), M::Invalid);
    expect(replace(byHash, R"("sha256")", R"("job_id":"other","sha256")"), M::Ambiguous);
    expect(replace(payload, R"("result":)", R"("job_id":"other","result":)"), M::Invalid);
    const HistoryQuery number{"drive.csv", 321, sha, "123", false};
    expect(R"([{"endpoint":"upload-csv","filename":"drive.csv","size":321,"job_id":123,"status":"completed","response":{"success":true}}])",
           M::Confirmed, number);
    expect(R"([{"endpoint":"upload","filename":"other.mcl","size":1,"result":null}])", M::Missing);
    const HistoryQuery mesh{"drive.mcl", 321, sha, "abc.9_3-8", true};
    expect(replace(replace(payload, "drive.csv", "drive.mcl"), "upload-csv", "upload"), M::Possible, mesh);
}

static void outcomes() {
    for (auto state : {"completed", "succeeded", "success"})
        expect(replace(payload, "done", state), M::Confirmed);
    for (auto state : {"queued", "pending", "processing", "running", "in_progress"})
        expect(replace(payload, "done", state), M::Waiting);
    for (auto state : {"failed", "partial", "error", "ok", "unknown", "rejected"})
        expect(replace(payload, "done", state), M::Rejected);
    for (auto flag : {R"("pending":true)", R"("http_status":202)", R"("state":"queued")"})
        expect(replace(payload, R"("result")", string(flag) + R"(,"result")"), M::Waiting);
    for (auto flag : {R"("partial":true)", R"("error":"conflict")", R"("failed":1)", R"("http_code":409)",
                      R"("errors":["invalid"])", R"("success":false)", R"("rejected":1)", R"("truncated":true)"})
        expect(replace(payload, R"("rejected":0)", flag), M::Rejected);
    expect(replace(payload, R"("ok":true,"status")", R"("ok":false,"status")"), M::Rejected);
    expect(replace(payload, R"("status":"done",)", ""), M::Possible);
    expect(replace(payload, R"("ok":true,"status")", R"("status")"), M::Possible);
    expect(replace(payload, done, R"({"ok":true})"), M::Possible);
    expect(replace(payload, "true", "false"), M::Invalid);
    expect(replace(payload, R"("result")", R"("response":{},"result")"), M::Invalid);
    expect(replace(payload, R"("result")", R"("size":321,"result")"), M::Invalid);
    expect(replace(payload, R"("captured":8)", R"("filename":"wrong.csv")"), M::Invalid);
    expect(replace(payload, R"("captured":8)", R"("size":22)"), M::Invalid);
    expect(replace(payload, R"("captured":8)", R"("size":321,"file_size":321)"), M::Invalid);
    expect(replace(payload, R"("captured":8)", R"("job":{"status":"pending"})"), M::Invalid);
    expect(replace(payload, R"("created_at")", R"("extra":{"ok":false},"created_at")"), M::Invalid);
    expect(replace(payload, R"("uploads")", R"("unexpected":[],"uploads")"), M::Invalid);
    expect(replace(payload, R"("result")", R"("captured":44,"result")"), M::Invalid);
}

static void malformed() {
    assert(matchHistory(nullptr, csv).state == M::Invalid);
    expect(payload, M::Invalid, {"drive.csv", 321, "bad", "abc.9_3-8", false});
    expect(payload, M::Invalid, {"drive.csv", 321, sha, "bad id", false});
    for (auto bad : {"", "null", "[null]", "{}", R"({"uploads":[],"history":[]})",
                     R"({"uploads":null})", R"({"ok":true})", R"({"unknown":[]})"})
        expect(bad, M::Invalid);
    for (size_t i = 0; i < payload.size(); ++i)
        expect(payload.substr(0, i), M::Invalid);
    expect(payload + "[]", M::Invalid);
    expect(payload + string(8192 - payload.size(), ' '), M::Confirmed);
    expect(payload + string(8193 - payload.size(), ' '), M::Invalid);
    expect(string(9, '[') + one + string(9, ']'), M::Invalid);
    for (auto bad : {"-1", "01", "1.", "1.0", "1e0", "0", "9007199254740992", "false", "{}",
                     R"("abc.9_3-8\u0000other")", R"("abc.9_3-8\uZZZZother")", R"("bad id")"})
        expect(replace(payload, R"("abc.9_3-8")", bad), M::Invalid);
    expect(replace(payload, "abc.9_3-8", string(65, 'x')), M::Invalid);
    expect(replace(payload, R"("captured":8)", R"("ok":true)"), M::Invalid);
    expect(replace(payload, "job_id", "JOB_ID"), M::Invalid);
    expect(replace(payload, "status", "STATUS"), M::Invalid);
    expect(replace(payload, R"("ok":true,"status")", R"("OK":true,"status")"), M::Invalid);
    expect(replace(payload, R"("rejected":0)", R"("ReJeCtEd":2)"), M::Rejected);
    expect(replace(payload, R"("captured":8)", R"("O\u004b":false)"), M::Invalid);
    for (auto bad : {"-1", "01", "0.1", "1e-900", "2147483648", "null", "false"})
        expect(replace(payload, R"("captured":8)", string(R"("captured":)") + bad), M::Invalid);
    for (auto bad : {R"({"job_id":1e0})", R"({"rejected":1e-900})", R"({"job_id":"x\uZZZZy"})"})
        assert(!history::bounded(bad, true));
    assert(history::bounded(R"({"imported":-1,"captured":0.3,"duplicates":1e-2})", true));
}

int main() {
    identity();
    outcomes();
    malformed();
    puts("WDG history identities, terminal results and malformed replies: PASS");
}
