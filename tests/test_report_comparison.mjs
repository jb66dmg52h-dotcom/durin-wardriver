// Exercise the actual offline viewer without a browser or any dependencies.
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
const {readPair, parseFile, buildComparison, serialize} = vm.runInNewContext(
    [script("reader"), script("comparison"), "({readPair, parseFile, buildComparison, serialize})"].join("\n"));

const trip = "ADV_TRIP v=1 state=COMPLETE slot=1 count=2 seconds=61 meters=15 ap=4 bt=1 nodes=2 " +
    "mesh=3 duplicates=0 rows=5 gps_rows=3 files=1 write_error=0 history_error=0";
const other = trip.replace("ap=4", "ap=3").replace("rows=5", "rows=4");
const zero = "ADV_TRIP v=1 state=COMPLETE slot=1 count=1 seconds=5 meters=0 ap=0 bt=0 nodes=0 " +
    "mesh=0 duplicates=0 rows=0 gps_rows=0 files=0 write_error=0 history_error=0";
const check = "ADV_CHECK result=READY free_mib=12668 writer=1 inbox=1 cluster=1 gps=0 battery_mv=3950 online=0/3";
const hw = "ADV_HW reset=1 battery_mv=3950 heap=87100 largest=32768 minimum=60416 canvas=1 " +
    "frames=100 skipped=14 rows=1856 present_max_us=21900 sd_hz=4000000 flushes=4 flush_max_us=3400 " +
    "keypad=1 polls=52 errors=0 overflows=0 recoveries=0 writer=1 inbox=1";
const next = hw.replace("frames=100", "frames=101");
const group = "ADV_NODES adv=0.52 link=1 active=0 inventory=1 paired=3 completed=3 failed=0 match=1 other=1 legacy=1";
const first = "ADV_NODE id=1 online=1 build=MATCH error=0 health=1 send_errors=0 drops=0 discarded=0 " +
    "retries=1 duplicates=0 batch_duplicates=0 version=0.4.2 age_s=6 uptime_s=2450 free=78124 minimum=66512 reset=1";
const second = first.replace("id=1", "id=2").replace("MATCH", "OTHER").replace("retries=1", "retries=9");
const third = "ADV_NODE id=3 online=0 build=LEGACY error=0 health=0 send_errors=0 drops=0 discarded=0 " +
    "retries=0 duplicates=0 batch_duplicates=0";
const nodes = [group, first, second, third].join("\n");
const reordered = [group, third, second.replace("id=2", "id=4"), first.replace("retries=1", "retries=4")].join("\n");
const before = [check, hw, nodes].join("\n");
const after = [check, next, reordered].join("\n");

function reject(run, pattern = /./) {
    assert.throws(run, error => {
        assert.match(error.message, pattern);
        assert.doesNotMatch(error.message, /PRIVATE|<img>|token=/);
        return true;
    });
}

function compare(a, b, sameBoot = false) {
    return buildComparison(...readPair(a, b), sameBoot);
}

function row(model, name, section = "") {
    const hits = model.sections.filter(s => s.title.startsWith(section))
        .flatMap(s => s.rows.filter(r => r[0] === name));
    assert.equal(hits.length, 1, "Expected one " + section + " " + name + " row");
    return Array.from(hits[0]).slice(1);
}

// REPORT.txt has one Before/After pair for the trip and another for diagnostics.
function filledReport(firstPair, secondPair) {
    let i = 0;
    const filled = template.replace(/^Before\nAfter$/gm, () => {
        const [a, b] = [firstPair, secondPair][i++];
        return ["Before", a, "After", b].join("\n");
    });
    assert.equal(i, 2, "Expected both handoff sections");
    return filled.replaceAll("\n", "\r\n");
}
const report = filledReport([trip, other], [before, after]);
const pair = parseFile(report);
assert.equal(pair[0].trip.rows, 5);
assert.equal(pair[1].trip.rows, 4);
assert.equal(pair[0].hw.frames, "100");
assert.equal(pair[1].hw.frames, "101");
assert.deepEqual(Array.from(pair[0].rows, r => r.id), ["1","2","3"]);
assert.deepEqual(Array.from(pair[1].rows, r => r.id), ["1","3","4"]);
const pasted = readPair(before + "\n" + trip, after + "\n" + other);
for (const i of [0, 1]) assert.deepEqual(pair[i].lines, pasted[i].lines);

reject(() => parseFile(template));
reject(() => parseFile("x".repeat(128 * 1024) + "\n" + trip));
reject(() => parseFile(trip + "\nAfter\n" + other));
reject(() => readPair(report, ""), /Before/);
assert.equal(parseFile("\uFEFF" + trip)[0].trip.rows, 5);
reject(() => readPair("", " \t"));
reject(() => readPair("PRIVATE", trip), /Before/);
reject(() => readPair(trip, "ADV_TRIP v=1 token=PRIVATE"), /After/);
reject(() => readPair(hw + "\n" + hw, next), /Before/);
reject(() => readPair(trip, trip + "\n" + other), /After/);
reject(() => parseFile(filledReport([trip, trip + "\n" + other], [before, after])));
reject(() => parseFile(filledReport([trip, other], [before, group + "\n" + first])));
for (const one of [readPair("", other), parseFile(filledReport(["", other], ["", after]))]) {
    assert.equal(one[0], null);
    assert.equal(one[1].trip.state, "COMPLETE");
    const single = buildComparison(...one);
    assert.deepEqual(row(single, "GPS coverage"), ["—", "75%", "—"]);
    assert.match(serialize(single), /^GPS coverage\t75%$/m);
}
assert.equal(readPair(trip, "")[1], null);

// Trips are independent reports. A zero-row trip has no GPS coverage sample.
const model = buildComparison(...pair);
assert.deepEqual(row(model, "CSV rows"), ["5", "4", "-1"]);
assert.deepEqual(row(model, "Display rows"), ["1856", "1856", "—"]);
assert.deepEqual(row(model, "GPS coverage"), ["60%", "75%", "+15 pp"]);
assert.deepEqual(row(compare(zero, trip), "GPS coverage"), ["—", "60%", "—"]);
assert.deepEqual(row(compare(other, zero), "GPS coverage"), ["75%", "—", "—"]);
const empty = zero.replace("COMPLETE slot=1 count=1 seconds=5", "EMPTY slot=0 count=0 seconds=0");
assert.deepEqual(row(compare(empty, zero), "CSV rows"), ["—", "0", "—"]);
assert.deepEqual(row(compare(trip, trip), "CSV rows"), ["5", "5", "0"]);
for (const state of ["LIVE", "FINISHING", "UNSAVED", "INTERRUPTED"]) {
    let data = trip.replace("COMPLETE", state);
    if (state === "UNSAVED") data = data.replace("count=2", "count=5").replace("history_error=0", "history_error=1");
    const result = compare(trip, data);
    assert(result.warnings.length);
    assert.match(serialize(result), new RegExp(state, "i"));
}
for (const flag of ["write_error", "history_error"])
    assert(compare(trip, trip.replace(flag + "=0", flag + "=1")).warnings.length);

// ADV counters have no boot identity. A reset or decrease invalidates even
// the counters that happen to be increasing on an otherwise plausible pair.
assert.deepEqual(row(model, "Frames"), ["100", "101", "—"]);
assert.equal(row(compare(hw, next, true), "Frames")[2], "+1");
const unavailable = compare(hw, next.replace("battery_mv=3950","battery_mv=0").replace("flushes=4","flushes=0"));
assert.deepEqual(row(unavailable, "Battery (mV)"), ["3950", "—", "—"]);
assert.deepEqual(row(unavailable, "Peak flush (µs)"), ["3400", "—", "—"]);
assert.deepEqual(row(compare(check, check.replace("READY", "NO SD CARD")), "SD free (MiB)"),
    ["12668", "—", "—"]);
for (const changed of [next.replace("reset=1", "reset=3"), next.replace("polls=52", "polls=0"),
                       next.replace("frames=101", "frames=1")]) {
    const result = compare(hw, changed, true);
    assert.equal(row(result, "Frames")[2], "—");
    assert(result.warnings.length);
}

// Node IDs survive reordering. Absence and a zero placeholder without
// a health sample must never turn into a measured zero.
assert.deepEqual(row(model, "Retries", "Node 1"), ["1", "4", "—"]);
assert.equal(row(model, "Node 2 build", "Cluster")[1], "—");
assert.equal(row(model, "Node 4 build", "Cluster")[0], "—");
assert(compare(hw, next.replace("writer=1","writer=0")).warnings.length);
assert.deepEqual(row(buildComparison(...pair, true), "Retries", "Node 1"), ["1", "4", "—"]);
assert.deepEqual(row(model, "Retries", "Node 2"), ["9", "—", "—"]);
assert.deepEqual(row(model, "Retries", "Node 3"), ["—", "—", "—"]);
assert.deepEqual(row(model, "Retries", "Node 4"), ["—", "9", "—"]);
const idle = compare(nodes, reordered.replace("link=1", "link=0"));
assert.deepEqual(row(idle, "Online", "Node 1"), ["Yes", "—", "—"]);
assert.deepEqual(row(idle, "Version", "Node 3"), ["—", "—", "—"]);

// Raw handoff notes and unrecognized serial fields must not be shareable.
const privateReport = report.replace("Other notes", "Other notes\r\nPRIVATE <img>")
    .replace("online=1 build", "online=1 token=PRIVATE build");
const safe = buildComparison(...parseFile(privateReport));
const exported = serialize(safe);
assert.doesNotMatch(JSON.stringify(safe) + exported, /PRIVATE|<img>|token=|Other notes/);
assert.equal(exported, serialize(model));
assert.match(exported, /GPS coverage/);
assert.match(exported, /\+15 pp/);
assert.match(serialize(safe, true), /sample|simulated/i);
assert.doesNotMatch(exported, /\bNaN\b|\bInfinity\b|\bundefined\b/);
console.log("Comparison passed paired handoffs, missing readings, counter resets, node alignment and private exports");
