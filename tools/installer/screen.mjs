import { verify, inspect, install, disconnect, Refused } from "./flow.mjs";

const get = id => document.getElementById(id);

export async function start(manifest, Loader, Transport) {
    const choose = get("choose"), write = get("write"), cancel = get("cancel");
    const agree = get("agree"), progress = get("progress");
    const serial = navigator.serial;
    let files, port, transport, loader;
    let state = "checking";

    function show(next, title, message) {
        state = next;
        get("title").textContent = title;
        get("status").textContent = message;
        get("panel").dataset.state = next;
        choose.hidden = ["ready", "writing", "done"].includes(next);
        choose.disabled = next !== "idle" && next !== "error";
        get("confirm").hidden = cancel.hidden = next !== "ready";
        agree.checked = false;
        write.hidden = next !== "ready" && next !== "writing";
        write.disabled = true;
        progress.hidden = next !== "writing";
    }

    async function close() {
        if (!port) return;
        port.removeEventListener("disconnect", lost);
        await disconnect(port, transport);
        port = transport = loader = undefined;
    }

    async function lost() {
        if (state !== "ready") return;
        show("closing", "Board disconnected", "Closing the USB connection.");
        await close();
        show("error", "Board disconnected", "Reconnect the ADV and check the port again.");
    }

    get("version").textContent = "ADV " + manifest.version + "  /  USB";
    get("hash").textContent = manifest.zipHash;
    get("commit").textContent = manifest.commit;
    if (!globalThis.isSecureContext || !serial?.requestPort || !globalThis.crypto?.subtle) {
        show("blocked", "USB access unavailable", "Open this file in desktop Chrome or Edge with Web Serial enabled. The ADV ZIP is also available for manual installation.");
        return;
    }
    try {
        files = await verify(manifest.parts);
    } catch {
        show("blocked", "Firmware check failed", "Get a fresh copy of the installer from a trusted build.");
        return;
    }

    choose.onclick = async () => {
        if (!["idle", "error"].includes(state)) return;
        show("checking", "Checking the board", "Select the USB port for the connected Cardputer ADV.");
        try {
            port = await serial.requestPort();
            get("status").textContent = "Checking chip, security settings, flash size and partitions. Keep the cable attached.";
            transport = new Transport(port);
            // Suppress the library's console output, which can include hardware identifiers.
            loader = new Loader({ transport, baudrate: 115200, romBaudrate: 115200, terminal: { clean() {}, write() {}, writeLine() {} } });
            const result = await inspect(loader, files);
            port.addEventListener("disconnect", lost);
            if (!port.readable) throw Error("Port unavailable");
            show("ready", "Ready to install", "ESP32-S3 · 8 MiB · " + result + ". Confirm your board before writing.");
        } catch (err) {
            const canceled = !port && err?.name === "NotFoundError";
            await close();
            if (canceled) show("idle", "No port selected", "No changes made. Choose the ADV when ready.");
            else show("error", "Board check stopped", err instanceof Refused ? err.message :
                "No firmware written. Check the USB cable, close other serial tools and select the ADV port again.");
        }
    };
    agree.onchange = () => { write.disabled = state !== "ready" || !agree.checked; };
    cancel.onclick = async () => {
        if (state !== "ready") return;
        show("closing", "Disconnecting", "Closing the USB connection.");
        await close();
        show("idle", "Disconnected", "No firmware written. Reset your ADV to return to its existing firmware.");
    };
    write.onclick = async () => {
        if (state !== "ready" || !agree.checked || !port) return;
        show("writing", "Installing Durin", "Keep the cable attached and this tab open until verification finishes.");
        progress.value = 0;
        let reset;
        try {
            reset = await install(loader, files, (i, written, total) => {
                const labels = ["bootloader", "partitions", "application"];
                const ratio = Math.min(1, written / total);
                progress.value = Math.min(99, Math.floor((i + ratio) * 100 / 3));
                get("title").textContent = (ratio === 1 ? "Verifying " : "Writing ") + labels[i] + " · " + (i + 1) + " of 3";
            });
        } catch {
            await close();
            show("error", "Install incomplete", "A write or verification failed. Reconnect in bootloader mode and retry the full install. Avoid a full erase.");
            return;
        }
        await close();
        show("done", "Firmware verified", reset ?
            "Wait for the ADV to restart. If needed, reset the board. Press T to check storage." :
            "Reset the ADV manually to start Durin. Press T to check storage.");
    };
    window.addEventListener("beforeunload", event => {
        if (state === "writing") {
            event.preventDefault();
            event.returnValue = true;
        }
    });
    window.addEventListener("pagehide", () => { if (state === "ready") lost(); });
    show("idle", "Firmware checks passed", "Choose the port to check your board. This step does not write firmware.");
}
