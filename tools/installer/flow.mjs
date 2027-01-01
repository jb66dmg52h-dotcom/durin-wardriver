// No port enumeration or reconnect. The caller must pass the selected port.
const layout = [[0, 0x8000], [0x8000, 0x1000], [0x10000, 0x7f0000]];
export class Refused extends Error {}

export async function verify(parts) {
    if (!Array.isArray(parts) || parts.length !== layout.length) throw Error("Invalid plan");
    return Promise.all(parts.map(async (part, i) => {
        const [address, capacity] = layout[i];
        const data = Uint8Array.from(atob(part.data), ch => ch.charCodeAt(0));
        if (part.address !== address || !data.length || data.length > capacity || data.length % 4 ||
            (i === 1 ? data.length !== 0xc00 : data[0] !== 0xe9 || data[12] !== 9 || data[13] !== 0))
            throw Error("Invalid segment");
        const hash = new Uint8Array(await crypto.subtle.digest("SHA-256", data));
        if (Array.from(hash, n => n.toString(16).padStart(2, "0")).join("") !== part.sha256)
            throw Error("Checksum mismatch");
        return { address, data };
    }));
}

export async function inspect(loader, files) {
    // Check the ROM before starting Espressif's temporary RAM helper.
    await loader.detectChip();
    if (loader.chip?.CHIP_NAME !== "ESP32-S3")
        throw new Refused("Wrong chip. Choose the Cardputer ADV port, then try again.");
    if (loader.secureDownloadMode)
        throw new Refused("This device cannot use the verified USB installer.");
    const security = await loader.getSecurityInfo();
    if (security.chipId !== 9 || security.flashCryptCnt !== 0 ||
        security.parsedFlags?.SECURE_BOOT_EN !== false ||
        security.parsedFlags?.SECURE_DOWNLOAD_ENABLE !== false)
        throw new Refused("The board has unsupported security settings. Keep its protections enabled.");
    await loader.chip.postConnect(loader);
    await loader.runStub();
    if (!loader.IS_STUB) throw new Refused("USB verification support is unavailable.");
    if (await loader.detectFlashSize() !== "8MB")
        throw new Refused("An 8 MiB flash chip could not be confirmed. Check the board model.");
    // Read only partition metadata. No reads of the pairing or credentials area.
    const table = files[1].data;
    const current = await loader.readFlash(0x8000, table.length);
    if (current.length !== table.length) throw new Refused("Incomplete partition check.");
    if (current.every(byte => byte === 0xff)) return "Empty partition table";
    if (!current.every((byte, i) => byte === table[i]))
        throw new Refused("Different partition layout. Stop and review the existing layout before replacing firmware.");
    return "Matching partition table";
}

// 0.8.3 verifies each write on the S3 stub. Keep the three files separate.
// Erasing a single continuous range would also erase the pairing partition.
export async function install(loader, files, reportProgress) {
    await loader.writeFlash({
        fileArray: files, flashMode: "dio", flashFreq: "80m", flashSize: "8MB",
        eraseAll: false, compress: true, reportProgress,
    });
    try {
        await loader.after("hard_reset");
        return true;
    } catch {
        return false; // The write was verified. A manual reset may be needed.
    }
}

export async function disconnect(port, transport) {
    try {
        if (transport) return await transport.disconnect();
    } catch { /* Fall back to closing the selected port. */ }
    try { await port.close(); } catch { /* Unplugged or already closed. */ }
}
