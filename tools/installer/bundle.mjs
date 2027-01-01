// Produce one file://-compatible page. No CDN, remote imports or runtime fetches.
import { readFileSync } from "node:fs";
import { build } from "esbuild";

const read = path => readFileSync(path, "utf8").replace(/\r\n/g, "\n");
const payload = JSON.parse(read(0));
const { outputFiles } = await build({
    entryPoints: ["app.mjs"], platform: "browser", format: "iife", target: "es2022",
    bundle: true, minify: true, legalComments: "inline", write: false,
});
const script = outputFiles[0].text;
if (outputFiles.length !== 1 || /<\/script|\bimport\s*\(/i.test(script))
    throw Error("The flasher must be self-contained");

const licenses = [
    ["@espressif/esptool-js", "LICENSE"], ["esp-flasher-stub", "LICENSE-MIT"],
    ["pako", "LICENSE"], ["atob-lite", "LICENSE.md"],
].map(([name, file]) => {
    const pkg = "node_modules/" + name + "/";
    return name + " " + JSON.parse(read(pkg + "package.json")).version + "\n" + read(pkg + file);
}).join("\n\n");
const escape = s => s.replaceAll("&", "&amp;").replaceAll("<", "&lt;");
const html = read("index.html")
    .replace("@NOTICES@", () => escape(licenses))
    .replace("@PAYLOAD@", () => JSON.stringify(payload).replaceAll("<", "\\u003c"))
    .replace("@APP@", () => script);
process.stdout.write(html);
