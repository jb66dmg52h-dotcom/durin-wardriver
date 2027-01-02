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

// A !REPORT envelope must account for every diagnostic on this side.
const start = "ADV_REPORT v=1 boot=1234abcd seq=1";
const end = "ADV_END v=1 boot=1234abcd seq=1";
const none = "ADV_NODES adv=0.54 link=0 active=0 inventory=0 paired=0 completed=0 failed=0 match=0 other=0 legacy=0";
const frame = [start, trip, hw, head.replace(/adv=\S+/, "adv=0.54"), first, second, legacy.split("\n")[5], end];
const block = frame.join("\n");
assert.equal(example.report, undefined);
const framed = readReport("notes PRIVATE\n" + frame.join("\r\n \t\r\n") + "\nPRIVATE");
assert.equal(framed.report.boot, "1234abcd");
assert.equal(framed.report.seq, 1);
assert.equal(framed.trip.state, "COMPLETE");
assert.equal(framed.group.count, 3);
assert.equal(framed.rows.length, 3);
assert.equal(framed.check, undefined);
assert.deepEqual(Array.from(framed.lines), frame);
assert.deepEqual(Array.from(readReport(framed.lines.join("\n")).lines), frame);
assert.doesNotMatch(JSON.stringify(framed), /PRIVATE/);

const emptyFrame = [start, empty, hw, none, end].join("\n");
for (const boot of ["00000000","ffffffff"]) {
    const max = readReport(emptyFrame.replaceAll("1234abcd",boot).replaceAll("seq=1","seq=4294967295"));
    assert.equal(max.report.boot, boot);
    assert.equal(max.report.seq, 4294967295);
    assert.equal(max.rows.length, 0);
    assert.deepEqual(Array.from(readReport(max.lines.join("\n")).lines), Array.from(max.lines));
}
const peers = [first, second, frame[6], frame[6].replace("id=3","id=4"),
               frame[6].replace("id=3","id=5").replace("LEGACY","AUX")];
for (let count = 1; count <= 5; ++count) {
    const header = none.replace("paired=0","paired=" + count);
    const selected = peers.slice(0,count);
    const report = readReport([start,trip,hw,header,...selected.slice().reverse(),end].join("\n"));
    assert.deepEqual(Array.from(report.lines), [start,trip,hw,header,...selected,end]);
}
for (const state of ["LIVE","FINISHING"]) reject(block.replace("COMPLETE",state));
reject(block.replace("active=0","active=1"));
reject(block.replace("paired=3","paired=2"));
reject(block.replace("paired=3","paired=4"));
reject(block.replace("id=2","id=1"));
reject(block.replace(" duplicates=0 batch_duplicates=0",""));
reject(block.replace(" batch_duplicates=0",""));
reject(block.replace(hw,hw + "\nPRIVATE"));
reject(block.replace(hw,hw + "\nADV_OTHER token=PRIVATE"));
reject(block.replace(hw,hw + "\n" + check));
reject(block.replace(trip + "\n" + hw,hw + "\n" + trip));
reject(block.replace(hw + "\n" + frame[3],frame[3] + "\n" + hw));
reject(block + "\n" + block);
for (const extra of [check, trip, hw, none, first, start, end]) {
    reject(extra + "\n" + block);
    reject(block + "\n" + extra);
}
for (let i = 0; i < frame.length; ++i) {
    const changed = frame.slice();
    changed.splice(i,1);
    reject(changed.join("\n"));
    reject(block.replace(frame[i],frame[i] + "\n" + frame[i]));
    reject(block.replace(frame[i],frame[i] + " token=PRIVATE"));
}
for (const bad of ["v=0 boot=1234abcd seq=1", "v=1 seq=1 boot=1234abcd", "v=1 boot=1234abcd",
                   "v=1 boot=1234abcd seq=1 seq=1", "error=PRIVATE"]) {
    reject(block.replace(start,"ADV_REPORT " + bad));
    reject(block.replace(end,"ADV_END " + bad));
}
for (const boot of ["1234ABCd","1234abc","1234abcde","1234abcg","<script>"])
    reject(block.replaceAll("1234abcd",boot));
for (const seq of ["0","01","+1","-1","1e0","4294967296","42949672960"])
    reject(block.replaceAll("seq=1","seq=" + seq));
reject(block.replace(end,end.replace("seq=1","seq=2")));
reject(block.replace(end,end.replace("1234abcd","1234abce")));
for (const code of ["RECORDING","FINISHING","BUSY","UNAVAILABLE"]) {
    reject("ADV_REPORT error=" + code, new RegExp(code + ".*!REPORT"));
    reject("ADV_REPORT error=" + code + " token=PRIVATE");
}
console.log("Viewer passed legacy snapshots, framed reports, canonical output, replacement and privacy checks");
