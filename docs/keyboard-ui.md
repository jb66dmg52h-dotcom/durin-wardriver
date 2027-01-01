# Keyboard dashboard

## Cardputer ADV 1.2 review build

[Released 1.1 controls](adv-110.md) differ. On 1.1 **Shift+D** opens Delete All.
On 1.2 **RESTART REVIEW** can appear before the regular startup panel.
Use **8** for trip history, **6** for settings, **T** for a storage check or
**1** to dismiss. Start shortcuts and G0 are blocked during review.

The startup panel shows the mounted card, GPS, battery, nodes and any
previous trip warning. **T** runs the full storage check. **STORAGE READY**
leaves the ADV stopped. **1** closes the panel.

| Keys | What they do |
| --- | --- |
| **1** | Home. **T** checks the card while stopped. |
| **R** / **S** | Start or stop. **S** opens the trip totals when recording stops. |
| **Shift+L** | Lock or unlock Home. Release Shift between presses. Unlock before stopping. |
| **2** / **3** | Nodes or GPS details. **I** on Nodes checks versions without writing. |
| **4** | Files. Select a file and press **H** for history. Press **E** to eject when stopped. |
| **Shift+D** on Files | Preview eligible sent or duplicate files. Arrows browse. **Enter** removes the displayed batch. Backspace cancels or stops further removals. |
| **D** on Files | Review one log. **Shift+Enter** permanently deletes it even if unsent. |
| **5** | WDG results. **U** or **Enter** starts an upload. **S** cancels one in progress. |
| **6** / **7** | Settings or MeshCore. In Settings, **Enter** toggles **TRIP BEEP**. |
| **DISPLAY** on Settings | **Enter** cycles Day, Dim and Night. |
| **FORGET** on Settings | **Enter** reviews sign-in removal. **Shift+Enter** confirms. Backspace cancels. |
| **8** | Trip Stats. **;** and **.** browse saved trips. **Enter** returns home. |
| **Tab** / **Opt** | Next page or page menu. Check the highlighted action before pressing Enter. |

See the [1.2 guide](adv-120.md), [ADV manual](../firmware/adv-wardriver/README.md),
[node controls](adv-050.md) and [file history](adv-051.md). The first
keypress wakes a sleeping display.

## Original native-IDF master

Seven full-screen pages follow `ui-concept.png`: Session, Nodes, GNSS, Storage,
Uploads, Settings, and MeshCore reception. Built for the ADV's TCA8418 controller at I2C address 0x34,
SDA 8 / SCL 9. The original Cardputer GPIO keyboard is not supported.

| Key | Action |
| --- | --- |
| 1–7 | Open the corresponding page |
| Tab, right `/`, down `.` | Next page (wraps) |
| Left `,`, up `;` | Previous page (wraps) |
| Esc/backtick, Backspace | Session page |
| P, Space | Start/stop collection |
| S | Stop collection, retaining counters |
| R | Start collection, retaining counters |
| C | Toggle solo/cluster, if peers have been provisioned |
| Enter | Session: activate the selected bottom-bar action. Settings: edit or cycle the selected row |
| E on Storage (page 4) | Flush queued records, close and unmount SD; wait for SAFE TO REMOVE SD |

The physical arrow keys work with or without Fn; modifiers are ignored for these
navigation shortcuts. One action is emitted per hardware press event. Hardware
debounce is enabled. Releases do not trigger actions. The Settings editor tracks
the physical Shift key, supports uppercase and shifted symbols, masks passwords,
and writes Wi-Fi values through verified temporary files before replacement.
Pairing/key management remains in the trusted USB console. Page 7 shows the
three latest decoded MeshCore adverts and live RX/advert/log/error counters.
Page 5 keeps an UPLOAD ALL button selected; Enter or U runs the existing queue.
Page 6 uses the arrows and Enter to edit Wi-Fi name/password or cycle theme,
built-in RGB LED mode, and display-only screen-saver timeout. Backtick cancels
text editing. A sleeping display wakes on the first key without triggering that
key's action; capture and SD logging continue while the display is off.

Boot and GPS lock never start capture. A valid fix changes the dashboard to
READY; Start/Enter, P, or R is required. Uploading also leaves capture stopped.

In solo mode the master sweeps channels 1–11 even with paired nodes in NVS. In
cluster mode it stays on channel 6. Reboot always starts solo; C explicitly activates
the provisioned cluster. Switching does not erase keys.

Stop disables local capture and stops issuing node sync/ACK responses. Existing
node firmware stops scanning when its four-second sync timeout expires. This is
not an instantaneous remote stop command. Resume/cluster re-entry establishes fresh
peer sessions through HELLO/SYNC. The keyboard does not modify the node firmware.

The clock counts running time since boot, excluding pauses/stops. AP is the local
unique BSSID count, capped at 256; a new unseen BSSID after capacity displays
`256+` and a yellow AP LIMIT warning. It is not the node aggregate. RX is accepted
diagnostic batches, not saved records. Counters persist across pause/stop/mode
switches and disappear on reboot; local SD CSV files persist. Nodes show authenticated
activity within six seconds, not proof of report delivery. Page 3 shows live
[GNSS receiver status](gnss.md), and page 4 shows [SD logging status](storage.md).
BLE, service export and uploads remain unimplemented.

The driver uses bounded I2C timeouts and polls every 20 ms, draining up to ten
events. Three consecutive I2C errors disable the keyboard until restart and show
an error on screen; the radio worker continues. Screen refresh is at the existing
250 ms display cadence, on channel changes, or immediately after processing a key.
USB telemetry remains on a two-second cadence. Solo hopping gives each channel at
least 250 ms of enabled capture, in order 1–11, and starts at 1 after resume or
return from cluster. Delayed UI/worker iterations extend a dwell rather than skip
channels. A nominal complete sweep takes 2.75 seconds plus scheduling overhead.

## Checks and current evidence

Run `bash tests/run-ui.sh`: sanitizer-enabled C tests cover ADV event mapping,
invalid/release events, page wrapping, unprovisioned mode protection and control
transitions. It also renders the real display code into
`tests/build/ui-preview.ppm` with illustrative data for visual inspection.

Master firmware compiles on the pinned ESP-IDF 5.5.3 toolchain and was flashed to
the ADV with write hashes verified. Hardware logs confirm keyboard initialization,
physical page changes (2, 3, 4, 3), solo channel changes and increasing AP counts.
Individual P/S/R/C/Enter behavior and node re-sync still need physical checks.
The current ADV reports no saved cluster configuration.

Hardware mapping references: [M5Stack ADV pin map](https://docs.m5stack.com/en/core/Cardputer-Adv),
[M5Stack TCA8418 reader](https://github.com/m5stack/M5Cardputer/blob/master/src/utility/Keyboard/KeyboardReader/TCA8418.cpp),
[M5Stack keyboard layout](https://github.com/m5stack/M5Cardputer/blob/master/src/utility/Keyboard/Keyboard.h).
Implementation uses native ESP-IDF I2C and the existing stripe renderer; no
Arduino dependency was added.
