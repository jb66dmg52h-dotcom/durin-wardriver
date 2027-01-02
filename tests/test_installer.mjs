import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import vm from "node:vm";
import { verify } from "../tools/installer/flow.mjs";
import { start } from "../tools/installer/screen.mjs";

const html = readFileSync(process.argv[2], "utf8");
const raw = html.match(/id="payload">(.*?)<\/script>/)[1];
const manifest = JSON.parse(raw);
const files = await verify(manifest.parts);
for (const edit of [
    parts => parts.pop(),
    parts => parts.reverse(),
    parts => { parts[1].address = 0x9000; },
    parts => { parts[2].data = parts[2].data.slice(0, -8); },
    parts => { parts[0].sha256 = "0".repeat(64); },
]) {
    const parts = structuredClone(manifest.parts);
    edit(parts);
    await assert.rejects(verify(parts));
}

function page() {
    const elements = Object.fromEntries(Array.from(html.matchAll(/ id="(\w+)"/g), m => [m[1], { dataset: {} }]));
    elements.payload.textContent = raw;
    return { elements, getElementById: id => elements[id] };
}

// Execute the real, fully bundled script with no serial API or network.
const bundled = page();
const script = html.match(/<script>([\s\S]*?)<\/script>/)[1];
vm.runInNewContext(script, {
    navigator: {}, document: bundled, window: {}, atob, btoa, TextEncoder, TextDecoder,
    isSecureContext: false,
});
assert.equal(bundled.elements.panel.dataset.state, "blocked");
assert(bundled.elements.choose.disabled);

const calls = [];
let fail = "";
const port = {
    readable: true,
    addEventListener(_, fn) { this.lost = fn; },
    removeEventListener() { this.lost = null; },
    async close() { calls.push("fallback"); },
};
const serial = { async requestPort() {
    calls.push("choose");
    if (fail === "cancel") throw { name: "NotFoundError" };
    return port;
} };
class Transport {
    constructor(p) { assert.equal(p, port); }
    async disconnect() { calls.push("disconnect"); if (fail === "close") throw Error(); }
}
class Loader {
    async detectChip() {
        if (fail === "connect") throw Error("private identifier");
        this.chip = { CHIP_NAME: fail === "board" ? "ESP32-C5" : "ESP32-S3", async postConnect() {} };
        this.secureDownloadMode = fail === "secure";
    }
    async getSecurityInfo() {
        return { chipId: 9, flashCryptCnt: fail === "encrypted" ? 1 : 0,
            parsedFlags: { SECURE_BOOT_EN: fail === "signed", SECURE_DOWNLOAD_ENABLE: false } };
    }
    async runStub() {
        if (["board", "secure", "encrypted", "signed"].includes(fail)) calls.push("unsafe stub");
        this.IS_STUB = fail !== "stub";
    }
    async detectFlashSize() { return fail === "size" ? "4MB" : fail === "unknown" ? undefined : "8MB"; }
    async readFlash(address, length) {
        assert.equal(address, 0x8000);
        assert.equal(length, 0xc00);
        if (fail === "short") return new Uint8Array();
        if (fail === "layout") return new Uint8Array(length);
        if (fail === "empty") return new Uint8Array(length).fill(0xff);
        return files[1].data;
    }
    async writeFlash(options) {
        calls.push("write");
        assert.deepEqual(options.fileArray, files);
        assert.deepEqual(options.fileArray.map(f => f.address), [0, 0x8000, 0x10000]);
        assert.equal(options.eraseAll, false);
        assert.equal(options.flashSize, "8MB");
        for (const [i, part] of options.fileArray.entries()) {
            const end = part.address + Math.ceil(part.data.length / 4096) * 4096;
            assert(end <= 0x9000 || (part.address >= 0x10000 && end <= 0x800000));
            options.reportProgress(i, 1, 1);
        }
        if (fail === "verify") throw Error("digest mismatch");
    }
    async after() { calls.push("reset"); if (fail === "reset") throw Error(); }
}

Object.defineProperty(globalThis, "navigator", { value: { serial } });
globalThis.window = { addEventListener() {} };
globalThis.isSecureContext = true;
for (fail of ["cancel", "connect", "board", "stub", "secure", "encrypted", "signed", "size",
              "unknown", "short", "layout", "disconnect", "lost", "close", "verify", "reset", "empty", ""]) {
    calls.length = 0;
    globalThis.document = page();
    const el = document.elements;
    const state = () => el.panel.dataset.state;
    await start(manifest, Loader, Transport);
    assert.equal(state(), "idle");
    assert.deepEqual(calls, []);
    await Promise.all([el.choose.onclick(), el.choose.onclick()]);
    assert(!calls.includes("write"));
    assert(!el.status.textContent.includes("private identifier"));
    if (fail === "cancel") {
        assert.equal(state(), "idle");
        assert.deepEqual(calls, ["choose"]);
    } else if (["disconnect", "lost", "close", "verify", "empty", "reset", ""].includes(fail)) {
        assert.equal(state(), "ready", fail);
        assert(el.write.disabled);
        await el.write.onclick();
        assert.deepEqual(calls, ["choose"]);
        if (fail === "disconnect" || fail === "close") {
            await el.cancel.onclick();
            assert.equal(state(), "idle");
            assert(!calls.includes("write"));
            if (fail === "close") assert(calls.includes("fallback"));
        } else if (fail === "lost") {
            await port.lost();
            assert.equal(state(), "error");
            assert(!calls.includes("write"));
        } else {
            el.agree.checked = true;
            el.agree.onchange();
            await Promise.all([el.write.onclick(), el.write.onclick()]);
            assert.equal(state(), fail === "verify" ? "error" : "done");
            assert.deepEqual(calls, ["choose", "write", ...(fail === "verify" ? [] : ["reset"]), "disconnect"]);
        }
    } else {
        assert.equal(state(), "error", fail);
        assert.deepEqual(calls, ["choose", "disconnect"]);
    }
}
console.log("Installer package, consent, device guards, verification and disconnect checks passed offline");
