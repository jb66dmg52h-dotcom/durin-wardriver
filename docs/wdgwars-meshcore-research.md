# WDGWars and MeshCore research — 2026-11-07

Research only. No firmware/radio settings changed, credentials used, or uploads performed.

## Official service evidence

[WDGWars changelog](https://wdgwars.pl/changelog) confirms separate MeshCore/Meshtastic mesh reporting, per-file parsing results and rejection explanations. It distinguishes mesh statistics from Wi-Fi capture mechanics. [Terms v1.2, effective 2026-10-16](https://wdgwars.pl/terms) require personally collected public broadcast metadata and prohibit invented/copied observations and communication-content collection. They also describe a mesh/public-chat bridge. These public pages are now accessible through web research; the earlier audit's terms-access uncertainty is superseded for these pages. Authenticated upload contracts remain untested.

## Source-confirmed client behavior

[Creator's WatchDogsGo snapshot](https://github.com/LOCOSP/WatchDogsGo/tree/6412603d6fa7c8f2e6fe76873531d83c61adc63d): `watchdogs/lora_manager.py` decodes LoRa MeshCore adverts; `plugins/wardrive_upload.py::_parse_meshcore` reads meshcore_nodes.csv. `_sign_payload` wraps compact JSON containing meshcore_nodes in Base64 data plus nonce and HMAC-SHA256 signature. It defaults to https://wdgwars.pl/api/upload/ and uses the account API key. This is an Internet upload from the collector, separate from LoRa reception; it is not evidence that arbitrary wardriving files travel to WDGWars over LoRa.

[Heimdall snapshot](https://github.com/Yggdrasil-AI-labs/meshcore-to-wdgwars/tree/dfcd39b82e8b9e79cf1585da4185a37124705c2a), MIT: current default is /endpoint/upload/, illustrating endpoint drift. Records use node_id, node_type, name, lat, lon, rssi, first_seen, type=MESHCORE, network=meshcore. Optional public_key/path_hops/path_length preserve identity/path provenance. Preferred ID: first eight public-key bytes, 16 lowercase hex characters. Maintainer-reported server gates require a recognized role, usable position and acceptable ID. Debug-log parsing uses advertised positions, not phone coordinates; it prefers more direct sightings. It does not verify advert signatures. Response accounting includes imported/already_seen/merged/rejected plus reasons and explicit duplicate/skip responses; HTTP200 alone cannot establish row acceptance. These ingest rules are third-party reports and inspected client behavior, not our authenticated server tests.

The source snapshots and tree metadata are retained in references/meshcore-research/; they are research material, not firmware dependencies.

## Protocol evidence

[MeshCore upstream payload specification](https://github.com/meshcore-dev/MeshCore/blob/main/docs/payloads.md) describes advertisements carrying a 32-byte public key, timestamp, 64-byte Ed25519 signature and optional app data. App data flags indicate role, optional coordinates and name. Coordinates use signed integer degrees ×1e6. An advertisement may traverse repeaters. Reception RSSI then describes the last radio link, not necessarily a direct link to the origin. A signed advertised location is a node's claim; it is not proof of a current GNSS fix.

## Implications for our project

Proposed future pipeline: cap receive-only SX1262 → bounded queue → strict MeshCore advert parsing/signature verification → immutable local mesh observation journal → independent WDGWars JSON export/delivery ledger. Keep ESP-NOW for all four C5 nodes. Keep Wi-Fi/BLE WiGLE CSV separate; no MeshCore-to-WiGLE support is established by this research.

Preserve two distinct positions: advertised origin position and receiver GNSS fix at reception. Never substitute collector coordinates for a remote origin, especially for relayed advertisements. Retain full public key locally, advertisement time, receiver time, verified-signature status, hop metadata, frequency/modulation, RSSI/SNR and location provenance. Missing/stale origin position stays local unless a verified server contract defines a correct representation. Ignore chat content; no transmissions, discovery requests, adverts or relay behavior in our passive mode.

The cap's stated 868–923 MHz hardware coverage alone does not define the Canadian MeshCore profile. Verify the local network's frequency/BW/SF/CR/sync word and board receive-path control before implementation; do not copy the creator's EU settings. Shared SD SPI and cap RF-switch initialization require a hardware test. A stock MeshCore companion/repeater build must not be assumed passive: our receive-only integration must explicitly exclude its TX/relay behavior.

Unresolved: official authenticated MeshCore API schema, canonical endpoint/redirect behavior, exact dedupe/position-ranking/credit rules, limits and retry/idempotency guarantees; local Canadian RF profile; receiver support on the actual cap. No live MeshCore acceptance or regional radio compatibility was claimed.
