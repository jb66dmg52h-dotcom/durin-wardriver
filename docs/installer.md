# Cardputer ADV browser installer

The [1.2.1 installer](https://github.com/n30nex/durin-wardriver/releases/download/v1.2.1/durin-cardputer-adv.html) is a single offline HTML file for the **M5Stack Cardputer ADV with 8 MiB flash**. It contains the ADV firmware. Paired C5 nodes stay on their current firmware. Use the separate C5 recovery package only if you specifically need to restore a node.

## Install on the ADV

1. Save `durin-cardputer-adv.html` from [Durin 1.2.1](https://github.com/n30nex/durin-wardriver/releases/tag/v1.2.1). Compare the downloaded file with its entry in `SHA256SUMS.txt` on that release. The ZIP checksum shown inside the page identifies the source firmware package. Use a trusted release.
2. Back up settings and files. Stop recording and wait for outstanding writes. Disconnect the C5 nodes from USB, connect the ADV with a data cable and close other serial tools.
3. Open `durin-cardputer-adv.html` in desktop Chrome or Edge. The firmware and USB software are already included. No local server, package installation, account or internet connection is needed for the installer.
4. Click **Choose USB port** and select the ADV. This may restart the board. The check reads the chip, flash size, security settings and partition table. Choose **Disconnect** to stop before writing.
5. Verify the physical board. Other boards can have the same ESP32-S3 chip and flash size. Tick the confirmation box and select **Install firmware**. Keep power connected and the tab open until **Firmware verified** appears. Reset the board if needed. Press **T** to check storage after startup.

The installer accepts a matching Durin partition table or an empty table. It refuses other layouts, unsupported security settings, unknown flash sizes and incompatible chips. An empty table does not guarantee that the rest of the device is blank. Back up valuable data before installing.

It writes the bootloader at `0x0000`, partition table at `0x8000` and factory application at `0x10000` independently. It skips the Durin pairing partition at `0x9000–0xEFFF` and the adjacent PHY sector. It performs no full erase or C5 slot selection. Installed firmware can change settings when it boots.

## Troubleshooting

- **No USB access** — Some browsers or device policies restrict [Web Serial](https://developer.chrome.com/docs/capabilities/serial). Try a supported desktop browser. The [ADV ZIP installation instructions](releases.md) remain available. Keep security protections enabled.
- **Different partition layout** — A factory image or another application may store data in different locations. Stop and review the existing board layout before considering migration.
- **Interrupted write** — Keep your backups. Use the board’s documented bootloader mode and select the new port. Repeat the complete installation and wait for verification.

## Build and check the installer

Maintainers need the [verified release packages](releases.md), Python 3.12, Node.js 22 and npm. Run these commands at the same checkout used to create the ZIPs, after `python tests/test_release.py`.

```sh
npm ci --prefix tools/installer --ignore-scripts --no-audit --no-fund
python tests/test_installer.py
python tools/build_installer.py
```

Only dependency installation needs npm registry access. The remaining commands run offline. The builder checks the source ADV ZIP against the release checksum list and the checkout commit. It restricts member names, image lengths, chip identity, version, partition records and flash arguments. It writes the page and its own checksum list to `artifacts/installer/`.

The page bundles [Espressif’s browser flasher](https://github.com/espressif/esptool-js) and runtime license notices. The browser checks embedded image hashes before enabling USB selection. Tests use a synthetic ZIP, a simulated port and a mock loader. They cannot establish browser permissions or verify a real installation. Use a backed-up spare ADV for the [physical checks](hardware-performance.md#adv-12-bench-checks).
