// Run the exact offline parser shipped in the handoff with built-in Node APIs.
import assert from "node:assert/strict";
import {readFileSync} from "node:fs";
import vm from "node:vm";

const html = readFileSync(new URL("../tools/cluster-health.html", import.meta.url), "utf8");
const reader = html.match(/<script id="reader">([\s\S]*?)<\/script>/)[1];
const {readReport, sample} = vm.runInNewContext(reader + "\n({readReport, sample})");
assert.match(html, /default-src 'none'/);
assert.doesNotMatch(html, /\b(fetch|XMLHttpRequest|WebSocket|localStorage|sessionStorage|innerHTML|document\.write)\b/);

const example = readReport(sample.replaceAll("\n", "\r\n"));
assert.equal(example.rows.length, 3);
assert.equal(example.rows[0].info.label, "0.4.2");
assert.equal(example.rows[1].build, "OTHER");
assert.equal(example.rows[2].info, undefined);
assert.equal(example.hw.ready, true);
assert.equal(example.check.result, "READY");
assert.equal(readReport(sample.replace("READY","NO SD CARD")).check.result, "NO SD CARD");

const [, , head, first, second] = sample.split("\n");
const one = head.replace("paired=3", "paired=1").replace("completed=3", "completed=1") +
            "\n" + second;
const latest = readReport(sample + "\n" + one);
assert.equal(latest.rows.length, 1);
assert.equal(latest.rows[0].id, "2");
assert.throws(() => readReport(sample + "\n" + head), /Missing/);
assert.throws(() => readReport(first), /Incomplete/);
assert.throws(() => readReport(sample + "\n" + first), /Incomplete/);
assert.throws(() => readReport("x".repeat(65537)), /single snapshot/);
assert.throws(() => readReport("unrelated text"), /Paste/);
for (const [from, to] of [
    ["id=1","id=6"], ["id=1","id=1 id=2"], ["MATCH","constructor"],
    ["MATCH","<script>"], ["minimum=66512", "minimum=90000"], ["version=0.4.2","version=<img>"],
    ["uptime_s=2450","uptime_s=-1"], ["drops=0","drops=4294967296"], ["active=0","active=8"]
]) assert.throws(() => readReport(sample.replace(from,to)), /Incomplete/);
const filtered = readReport("other PRIVATE\n" + sample.replace("online=0 build", "unrelated=PRIVATE online=0 build"));
assert.doesNotMatch(JSON.stringify(filtered), /PRIVATE/);
console.log("Viewer passed sample, replacement, incomplete rows, input bounds and unwanted fields");
