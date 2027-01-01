// Run the USB import and comparison logic that ships in the offline handoff.
import assert from "node:assert/strict";
import {readFileSync} from "node:fs";
import vm from "node:vm";

const file = name => readFileSync(new URL("../" + name, import.meta.url), "utf8");
const html = file("tools/cluster-health.html");
const template = file("docs/hardware-report.txt").replaceAll("\r\n", "\n");
function script(id) {
    const tag = '<script id="' + id + '">';
    const start = html.indexOf(tag);
    const end = html.indexOf("</script>", start);
    assert(start >= 0 && end > start, "Missing inline " + id + " script");
    return html.slice(start + tag.length, end);
}
const {readPair, parseFile, buildComparison, serialize, restartCheck} = vm.runInNewContext(
    [script("reader"), script("comparison"),
     "({readPair, parseFile, buildComparison, serialize, restartCheck})"].join("\n"));

const trip = "ADV_TRIP v=1 state=COMPLETE slot=1 count=2 seconds=61 meters=15 ap=4 bt=1 nodes=2 " +
    "mesh=3 duplicates=7 rows=5 gps_rows=3 files=1 write_error=0 history_error=0";
const hw = "ADV_HW reset=1 battery_mv=3950 heap=87100 largest=32768 minimum=60416 canvas=1 " +
    "frames=100 skipped=14 rows=1856 present_max_us=21900 sd_hz=4000000 flushes=4 flush_max_us=3400 " +
    "keypad=1 polls=52 errors=0 overflows=0 recoveries=0 writer=1 inbox=1";
const later = hw.replace("frames=100", "frames=101");
const group = "ADV_NODES adv=0.54 link=0 active=0 inventory=1 paired=1 completed=1 failed=0 match=1 other=0 legacy=0";
const node = "ADV_NODE id=1 online=0 build=MATCH error=0 health=1 send_errors=0 drops=0 discarded=0 " +
    "retries=1 duplicates=0 batch_duplicates=0 version=0.4.2 age_s=6 uptime_s=2450 free=78124 minimum=66512 reset=1";

function block(seq, hardware = hw, boot = "1234abcd", summary = trip) {
    const stamp = "v=1 boot=" + boot + " seq=" + seq;
    return ["ADV_REPORT " + stamp, summary, hardware, group, node, "ADV_END " + stamp].join("\n");
}
const before = block(9);
const after = block(10, later);
const reboot = block(1, hw, "cafe5678");

// Fill only the hardware pair in the real handoff. The separate trip-only
// pair is blank because each USB block already contains a trip summary.
function handoff(a, b) {
    let headings = 0;
    const text = template.replace(/^Before\nAfter$/gm, original =>
        ++headings === 2 ? ["Before", a, "After", b].join("\n") : original);
    assert.equal(headings, 2);
    return "\uFEFF" + text.replaceAll("\n", "\r\n") + "\r\nPrivate note <img> token=PRIVATE";
}
const pair = parseFile(handoff(before, after));
const pasted = readPair(before, after);
for (const i of [0, 1]) {
    assert.deepEqual(pair[i].lines, pasted[i].lines);
    assert.equal(pair[i].trip.state, "COMPLETE");
    assert.equal(pair[i].rows[0].id, "1");
}
const single = parseFile("\uFEFF" + before.replaceAll("\n", "\r\n"));
assert.equal(single[1], null);
assert.deepEqual(single[0].lines, pair[0].lines);
assert.equal(parseFile(handoff("", after))[0], null);
assert.equal(restartCheck(...parseFile(handoff(before, reboot))).status, "match");

const lines = before.split("\n");
for (let n = 1; n < lines.length; ++n) {
    const incomplete = lines.slice(0, n).join("\n");
    assert.throws(() => parseFile(incomplete));
    assert.throws(() => parseFile(handoff(after, incomplete)));
}
assert.throws(() => parseFile(lines.slice(1).join("\n")));
assert.throws(() => parseFile(before + "\n" + after));
for (const cause of ["BUSY", "FINISHING", "RECORDING", "UNAVAILABLE"]) {
    const unavailable = "ADV_REPORT error=" + cause;
    assert.throws(() => readPair(unavailable, after), new RegExp(cause));
    assert.throws(() => parseFile(handoff(before, unavailable)), new RegExp(cause));
}

function frames(model) {
    const hits = model.sections.flatMap(s => s.rows.filter(r => r[0] === "Frames"));
    assert.equal(hits.length, 1);
    return hits[0][3];
}
const model = buildComparison(...pair);
// The viewer release labels the export. The captured ADV version stays on
// each input and still controls whether hardware counters are comparable.
const config = file("firmware/adv-wardriver/src/config.h");
const currentVersion = config.match(/^#define DURIN_ADV_VERSION "([^"]+)"/m)[1];
const current = after.replace("adv=0.54", "adv=" + currentVersion);
const previous = before.replace("adv=0.54", "adv=1.0");
const mixed = readPair(previous, current);
assert(mixed[0].lines.some(line => line.includes("adv=1.0 ")));
assert(mixed[1].lines.some(line => line.includes("adv=" + currentVersion + " ")));
assert.equal(frames(buildComparison(...mixed, true)), "—");
assert(serialize(buildComparison(...mixed)).startsWith("Durin " + currentVersion + " · "));
assert.equal(frames(buildComparison(...readPair(
    before.replace("adv=0.54", "adv=" + currentVersion), current))), "+1");
assert.equal(model.canConfirm, false);
assert.equal(frames(model), "+1"); // Sequence 9 to 10 requires numeric ordering.
const canonical = pair.map(r => r.lines.join("\n"));
const reread = readPair(...canonical);
assert.equal(frames(buildComparison(...reread)), "+1");
assert.equal(serialize(buildComparison(...reread)), serialize(model));

// A manual checkbox must never override conflicting or one-sided boot data.
// In every case except the explicit counter drop the frame count rises.
for (const [a, b] of [
    [hw, after], [before, later],
    [before, block(8, later)], [before, block(9, later)],
    [before, block(10, later, "cafe5678")],
    [before, after.replace("reset=1", "reset=3")],
    [before, after.replace("adv=0.54", "adv=0.55")],
    [before, after.replace("polls=52", "polls=2")],
    [before, after.replace("frames=101", "frames=99")]
]) {
    const reports = readPair(a, b);
    for (const confirmed of [false, true]) {
        const result = buildComparison(...reports, confirmed);
        assert.equal(frames(result), "—");
        assert.equal(result.canConfirm, false);
    }
}
const legacy = readPair(hw, later);
assert.equal(buildComparison(...legacy).canConfirm, true);
assert.equal(frames(buildComparison(...legacy)), "—");
assert.equal(frames(buildComparison(...legacy, true)), "+1");

function check(a, b, expected) {
    const result = restartCheck(...readPair(a, b));
    assert.equal(result.status, expected);
    assert.equal(typeof result.message, "string");
    assert(result.message.trim());
}
check(before, after, "inconclusive");
check(before, after.replace("seconds=61", "seconds=62"), "inconclusive");
check(before, reboot, "match");
check(trip, trip.replace("slot=1 count=2", "slot=2 count=3"), "match");
check(trip, trip.replace("meters=15", "meters=16"), "different");
for (const changed of [
    trip.replace("seconds=61", "seconds=62"), trip.replace("meters=15", "meters=16"),
    trip.replace("ap=4 bt=1", "ap=3 bt=2"), trip.replace("nodes=2", "nodes=1"),
    trip.replace("mesh=3", "mesh=4"), trip.replace("duplicates=7", "duplicates=8"),
    trip.replace("ap=4", "ap=5").replace("rows=5", "rows=6"),
    trip.replace("gps_rows=3", "gps_rows=2"), trip.replace("files=1", "files=2")
]) check(before, block(1, hw, "cafe5678", changed), "different");

const empty = "ADV_TRIP v=1 state=EMPTY slot=0 count=0 seconds=0 meters=0 ap=0 bt=0 nodes=0 " +
    "mesh=0 duplicates=0 rows=0 gps_rows=0 files=0 write_error=0 history_error=0";
for (const uncertain of [
    "", hw, empty, trip.replace("COMPLETE", "LIVE"), trip.replace("COMPLETE", "FINISHING"),
    trip.replace("COMPLETE", "INTERRUPTED"),
    trip.replace("COMPLETE", "UNSAVED").replace("history_error=0", "history_error=1"),
    trip.replace("write_error=0", "write_error=1"), trip.replace("history_error=0", "history_error=1")
]) {
    check(uncertain, trip, "inconclusive");
    check(trip, uncertain, "inconclusive");
}

// Keep the marker in the editable input for repeat comparisons only.
for (const end of [after, reboot]) {
    const exported = serialize(buildComparison(...parseFile(handoff(before, end))));
    assert.match(exported, /Frames/);
    assert.doesNotMatch(exported, /1234abcd|cafe5678|boot=|seq=|ADV_(?:REPORT|END|TRIP|HW|NODES?)\b|<img>|PRIVATE|Private note/i);
}
// The CI fixture comes directly from the same formatter compiled into the ADV.
if (process.argv[2]) {
    const [a, b] = parseFile(readFileSync(process.argv[2], "utf8"));
    assert.equal(a.rows.length, 5);
    assert.equal(b.rows[4].build, "AUX");
    assert.equal(a.rows[0].batch_duplicates, "4294967295");
    assert.equal(a.rows[1].info.label, null);
    assert.equal(a.rows[1].info.free, "4294967295");
    assert.equal(a.trip.seconds, 42);
    assert.equal(frames(buildComparison(a, b)), "+1");
    assert.equal(restartCheck(a, b).status, "inconclusive");
    assert.doesNotMatch(serialize(buildComparison(a, b)), /0123abcd/);
    console.log("USB firmware output imported directly into the viewer");
}
console.log("USB reports passed import, ordering, reboot comparisons, legacy controls and export privacy");
