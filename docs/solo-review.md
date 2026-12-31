# Solo ADV scan review

The scanner now boots solo regardless of paired peers. C explicitly activates the
cluster; C again returns to solo. Pairing keys remain in NVS. Both modes retain
their existing RAM counters when switching.

Findings corrected:

- Previously, merely having provisioned peers caused boot to lock onto channel 6.
- Absolute-clock hopping could start partway through a dwell and skip channels
  after a slow worker iteration. The new sequential sweep starts at channel 1,
  gives each channel at least 250 ms after capture is enabled and never catches
  up by skipping. It visits 1–11 before returning to 1.
- The channel display updated only every two seconds despite 250 ms hopping.
  It now refreshes on every hop, and the solo page describes the scan plan.
- The AP count silently saturated at 256. It now shows 256+ and AP LIMIT after
  seeing an additional unknown address. Duplicate sightings do not trigger it.
- Malformed zero or multicast BSSIDs are no longer counted as unique APs.

Pause/stop turn off local capture immediately through the Wi-Fi driver. Resume
starts a fresh sweep at channel 1. In cluster mode the master remains on channel 6;
nodes scan until their existing four-second synchronization timeout after the
master is paused/stopped or switched to solo.

Actual scope: passive Wi-Fi beacon counting and unique BSSID counting on the ADV's
2.4 GHz radio. It now logs local BSSID/channel/RSSI observations with fresh GNSS
snapshots to native SD CSV; see [storage.md](storage.md) and [gnss.md](gnss.md).
SSID/security records, BLE and service exports/uploads remain unimplemented.
A moving scanner can miss APs while
listening to another channel; the count is not a complete inventory. AP memory is
fixed at 256 entries and resets on reboot. C5 scan results remain diagnostic batch
counts, not an aggregate AP database.

Validation: sanitizer-enabled tests (`bash tests/run-ui.sh`) cover 33 sequential
channel visits, delayed execution without skipped channels, minimum dwell,
restart at channel 1, deduplication, invalid BSSIDs and capacity warnings, alongside
the keyboard tests and desktop screen render. ESP-IDF master build is checked.
Hardware logs now confirm solo channel changes and increasing AP counts alongside
GNSS reception and physical keyboard page changes. Full RF coverage/timing,
pause/resume and node rejoin checks remain outstanding.
