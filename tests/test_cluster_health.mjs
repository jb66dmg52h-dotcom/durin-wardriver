// Run the exact offline parser shipped in the handoff with built-in Node APIs.
import assert from "node:assert/strict";
import {readFileSync} from "node:fs";
import vm from "node:vm";

const html = readFileSync(new URL("../tools/cluster-health.html", import.meta.url), "utf8");
const reader = html.match(/<script id="reader">([\s\S]*?)<\/script>/)[1];
const {readReport, sample} = vm.runInNewContext(reader + "\n({readReport, sample})");
assert.match(html, /default-src 'none'/);
assert.doesNotMatch(html, /\b(fetch|XMLHttpRequest|WebSocket|localStorage|sessionStorage|innerHTML|document\.write)\b/);

function reject(input, expected = /Incomplete/) {
    assert.throws(() => readReport(input), error => {
        assert.match(error.message, expected);
        assert.doesNotMatch(error.message, /PRIVATE|<img>|<script>|token=|version=/);
        return true;
    });
}

// The viewer still accepts a pre-trip handoff with only the original four line types.
const legacy = sample.split("\n").filter(line => !line.startsWith("ADV_TRIP ")).join("\n");
const example = readReport(legacy.replaceAll("\n", "\r\n"));
assert.equal(example.rows.length, 3);
assert.equal(example.rows[0].info.label, "0.4.2");
assert.equal(example.rows[1].build, "OTHER");
assert.equal(example.rows[2].info, undefined);
assert.equal(example.hw.ready, true);
assert.equal(example.check.result, "READY");
assert.equal(example.trip, undefined);
assert.equal(readReport(legacy.replace("READY","NO SD CARD")).check.result, "NO SD CARD");
assert.equal(readReport(legacy.replace("READY","FINISHING WRITES")).check.result, "FINISHING WRITES");

const [check, hw, head, first, second] = legacy.split("\n");
const one = head.replace("paired=3", "paired=1").replace("completed=3", "completed=1") + "\n" + second;
const latest = readReport(legacy + "\n" + one);
assert.equal(latest.rows.length, 1);
assert.equal(latest.rows[0].id, "2");
assert.deepEqual(Array.from(latest.lines), [check, hw, ...one.split("\n")]);
reject(legacy + "\n" + head, /Missing/);
reject(first);
reject(legacy + "\n" + first);
reject("x".repeat(65537), /single snapshot/);
reject("unrelated text", /Paste/);
reject("ADV_NODE " + "x".repeat(1024));
for (const [from, to] of [
    ["id=1","id=6"], ["id=1","id=1 id=2"], ["MATCH","constructor"],
    ["MATCH","<script>"], ["minimum=66512","minimum=90000"], ["version=0.4.2","version=<img>"],
    ["uptime_s=2450","uptime_s=-1"], ["drops=0","drops=4294967296"], ["active=0","active=8"],
    ["duplicates=0","duplicates=-1"], ["batch_duplicates=0","batch_duplicates=PRIVATE"],
    ["version=0.4.2","version=PRIVATE"], ["version=0.4.2","version=1.2.3.4"],
    ["version=0.4.2 ",""], ["inventory=1","inventory=2"]
]) reject(legacy.replace(from,to));
reject(legacy.replace(/adv=\S+/, "adv=0.53-PRIVATE"));
const previous = readReport(legacy.replaceAll(" duplicates=0 batch_duplicates=0",""));
assert.equal(previous.rows[0].duplicates, undefined);
assert.equal(previous.rows[0].batch_duplicates, undefined);
const counters = readReport(legacy.replace("duplicates=0 batch_duplicates=0","duplicates=6 batch_duplicates=2"));
assert.equal(counters.rows[0].duplicates, "6");
assert.equal(counters.rows[0].batch_duplicates, "2");

const hardware = readReport(hw);
assert.equal(hardware.rows.length, 0);
assert.equal(hardware.hw.mv, hardware.hw.battery_mv);
assert.equal(hardware.hw.flush, hardware.hw.flush_max_us);
for (const pair of hw.split(" ").slice(1)) {
    const [name,value] = pair.split("=");
    assert.equal(hardware.hw[name], value);
    reject(hw.replace(" " + pair,""));
}
assert.equal(readReport(check).check.space, example.check.free_mib);
for (const line of [check, hw]) {
    reject(line + "\n" + line, /Repeated/);
    reject(line + " token=PRIVATE");
    reject(line + " writer=1");
    reject(line.replace("writer=1", "writer=5"));
}
reject(hw.replace(/largest=\d+/, "largest=4294967295"));
reject(hw.replace(/flushes=\d+/, "flushes=23.4"));
reject(check.replace(/online=\S+/, "online=5/1"));
reject(check.replace("READY", "PRIVATE"));
reject(check.replace(/ free_mib=\d+/, ""));

const trip = "ADV_TRIP v=1 state=COMPLETE slot=1 count=2 seconds=61 meters=0 ap=4 bt=1 nodes=2 mesh=0 " +
             "duplicates=0 rows=5 gps_rows=3 files=1 write_error=0 history_error=0";
const empty = "ADV_TRIP v=1 state=EMPTY slot=0 count=0 seconds=0 meters=0 ap=0 bt=0 nodes=0 mesh=0 " +
              "duplicates=0 rows=0 gps_rows=0 files=0 write_error=0 history_error=1";
const standalone = readReport(trip);
assert.equal(standalone.rows.length, 0);
assert.equal(standalone.hw, undefined);
assert.equal(standalone.trip.state, "COMPLETE");
for (const pair of trip.split(" ").slice(1)) {
    const [name,value] = pair.split("=");
    if (name !== "state") assert.equal(standalone.trip[name], Number(value));
    reject(trip.replace(" " + pair,""));
}
assert.equal(readReport(empty).trip.history_error, 1);
assert.equal(readReport(empty.replace("history_error=1","history_error=0")).trip.count, 0);
for (const item of ["slot","count","seconds","files","write_error"])
    reject(empty.replace(item + "=0",item + "=1"));
for (const state of ["LIVE","FINISHING","INTERRUPTED","UNSAVED"]) {
    const data = trip.replace("COMPLETE",state).replace("history_error=0","history_error=1");
    assert.equal(readReport(data).trip.state, state);
    if (state !== "INTERRUPTED") reject(data.replace("slot=1","slot=2"));
}
const full = trip.replace("count=2","count=5").replace("history_error=0","history_error=1");
assert.equal(readReport(full.replace("slot=1","slot=5")).trip.slot, 5);
assert.equal(readReport(trip.replace("seconds=61","seconds=4294967295")).trip.seconds, 4294967295);
for (const [from,to] of [
    ["v=1","v=2"], ["COMPLETE","PRIVATE"], ["slot=1","slot=0"], ["slot=1","slot=3"],
    ["count=2","count=0"], ["count=2","count=6"], ["seconds=61","seconds=4294967296"],
    ["nodes=2","nodes=5"], ["gps_rows=3","gps_rows=6"], ["rows=5","rows=7"],
    ["bt=1","bt=-1"], ["meters=0","meters=00"], ["mesh=0","mesh=1e9"],
    ["write_error=0","write_error=2"], ["history_error=0","history_error=true"]
]) reject(trip.replace(from,to));
for (const extra of [" token=PRIVATE"," __proto__=1"," v=1"," state=LIVE"," <img>","\0PRIVATE"])
    reject(trip + extra);
for (let end = "ADV_TRIP".length; end < trip.length; ++end) reject(trip.slice(0,end));
reject(trip + "\n" + trip, /Repeated/);

// No raw serial output, opaque values or unrecognized keys in the shareable lines.
const filtered = readReport("other PRIVATE\n" + trip + "\n" +
    legacy.replace("online=0 build", "unrelated=PRIVATE online=0 build"));
assert.doesNotMatch(JSON.stringify(filtered), /PRIVATE|unrelated/);
assert.equal(filtered.lines.length, 7);
assert.equal(filtered.lines[2], trip);
assert.deepEqual(Array.from(readReport(filtered.lines.join("\n")).lines), Array.from(filtered.lines));
assert.deepEqual(Array.from(readReport(trip.replaceAll(" ","\t")).lines), [trip]);
console.log("Viewer passed legacy, trip, hardware, canonical output, replacement and privacy checks");
