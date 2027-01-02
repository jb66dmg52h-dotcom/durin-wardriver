import { ESPLoader, Transport } from "@espressif/esptool-js";
import { start } from "./screen.mjs";

const manifest = JSON.parse(document.getElementById("payload").textContent);
start(manifest, ESPLoader, Transport);
