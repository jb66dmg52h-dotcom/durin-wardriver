# Phase 0 hardware experiment plan

Software progression was authorized by the user on 2026-11-07 despite the boards not yet being available. The hardware experiment remains pending.

This is a proposed radio feasibility experiment, not the final architecture. Hardware: Cardputer ADV + GNSS cap, first one and then four co-located XIAO C5 nodes, Canada. Four is the current maximum, so the four-node test also covers maximum count. No remote uploads or LoRa transmissions.

## Preparation and boundaries

Candidate common ESP-IDF baseline: v5.5.3 at 2c211b236707889e8400c4dc5644dd5c4ee071e0. Lock actual toolchains/submodules and sdkconfig with the implementation. First compile both targets and run board identity checks. A minimal IDF screen/keyboard probe should precede committing to Arduino-as-component. Serial diagnostics are necessary but do not replace the required display.

Provision a random non-default 16-byte PMK and four different random 16-byte LMKs by local USB, with physical approval on the master. Keys are never logged, sent in discovery, checked into source, or stored on SD. Provisioning/secret-storage and reset recovery must be designed before code. A key mismatch must fail closed. Unknown/revoked nodes cannot submit accepted batches. No OTA.

Use home channel 6 as a proposed configurable 2.4 GHz rendezvous, subject to verified CA regulatory configuration. Scan only an approved passive channel plan. Initial probe: 2.4 GHz 1/6/11 and 5 GHz 36; expand only after Canadian channel/driver restriction verification. Use management-frame filters and discard everything except required beacon metadata; no payloads. BLE discovery is passive, no scan request. ESP-NOW control traffic is permitted by the project; the passive restriction applies to observed devices.

## Experiment sequence

1. Identity and peripheral probes: verify each chip/flash/RAM, keyboard/display, receive-only GNSS UART, SD bus isolation, supply/brownout behaviour. Record revisions and build/config hashes.
2. Pair one C5 to master; exchange encrypted 240-byte-or-smaller total application frames on home channel. Establish timestamped sequence/test-batch and application receipt ACK. Inject loss/duplicates/reordering locally in the transport test harness. Synthetic diagnostic counters are never wardriving exports or uploads.
3. C5 alternates passive 2.4 GHz and 5 GHz scan epochs, returns home before its report slot, reports actual capture metadata plus sequence/timing/health. Master remains home. Test absence and resync.
4. Add passive BLE windows on C5; GNSS UART, display updates and bounded SD diagnostic write activity on master. These are feasibility probes, not the later journal/GNSS product modules. Stop with explicit error if any probe cannot initialize safely.
5. Repeat at four nodes with assigned report slots. Rotate channel assignments every epoch; log per-channel dwell and missed assignments. Cap total pending data and expose overflow counts.
6. Reboot nodes/master independently, obstruct RF, force missed sync, use wrong keys/replayed frames, remove SD, and restore each condition. No busy loop/watchdog disabling to hide stalls.

## Proposed starting schedule

A 2-second epoch, all values tunable from measured results:

| Offset | Window | Action |
|---|---|---|
| 0–100 ms | Sync/assignment | Authenticated unicast sync and assignments for each paired node |
| 100–1300 ms | Wi-Fi scan | Six assigned passive channel dwells of 200 ms; avoid duplicating simultaneous plans |
| 1300–1400 ms | Guard/return | Stop capture, return explicitly to 2.4 GHz home and verify API success |
| 1400–2000 ms | Reports | Four assigned 150 ms slots with application ACK and bounded retry; overflow carries to future epochs |

This offers limited throughput; measure it before adding features. Report total envelope+payload <=240 bytes. Reject larger incoming frames before copying. Larger ESP-NOW v2 payloads remain disabled. A node missing sync returns home to reacquire instead of inventing a schedule. Nodes must not expect master reception during off-home capture.

ACK is explicitly RECEIVED_VOLATILE in Phase 0. It never means persisted; reboot can lose these diagnostics. PERSISTED must remain unsupported until a separately approved, power-cut-tested journal stage. Do not use the Phase-0 build for durable field collection.

## Measurements and proposed acceptance thresholds

These thresholds are engineering targets for approval, not measured results or hardware guarantees. Test at normal carrying distance and with all four boards physically together, antennas installed; repeat with realistic interference.

| Measurement | Method | Pass criterion |
|---|---|---|
| Interoperability | 10,000 numbered batches per node for 1-node and 4-node configurations | >=99.9% receive an application ACK within 3 epochs; all outstanding gaps accounted for; zero silent losses |
| Delivery latency | Capture-to-master receive and batch-to-ACK histograms | p99 capture-to-receive <=6 s; p99 report-to-ACK <=1 s under defined offered load |
| Return-home latency | Time band/channel request to first successful home exchange | p99 <=80 ms, maximum <100 ms; otherwise increase guard and rerun |
| Clock alignment/drift | Two-way exchange with RTT uncertainty, compare timestamped bench event where possible | Estimated sync error <=10 ms; measured free-run drift reported in ppm; uncertainty >20 ms forces resync/quarantine |
| Reconnection | 30 RF interruptions and 30 node resets; include master reset | Rejoin within 10 s after RF restoration/boot-ready; no old boot/session replay accepted |
| Security | Wrong PMK/LMK, unknown/revoked sender, replay, malformed/truncated/oversized frames | Zero unauthorised batches accepted; no crash or out-of-bounds access; counters visible |
| Shared workload | Same runs with BLE, GNSS input, display and SD probes enabled | Delivery targets still hold; no watchdog reset or starvation; record BLE discovery and Wi-Fi dwell loss |
| Bounded resources | Track heap low-water, task stack margins, fixed queue depth and dropped counts | No leak trend over 2 h after warm-up, no unbounded allocation; queue overflow exactly accounted and visible |
| SD failure isolation | Remove/full/error simulation while radio active | No crash; health displays failure; no persisted ACK emitted |
| Passive capture | Monitor controlled AP/BLE transmitter and over-air sniffer | No probe requests, BLE scan requests, association/authentication or unrelated transmissions; only intentional cluster frames |
| Coverage | Compare assigned/actual channel dwell and epoch counters | >=99% scheduled dwells completed; no disallowed channels; rotate node assignments |

Define offered load as one 240-byte-or-smaller test batch/node/epoch initially, then increase to the two-frame/node/epoch ceiling. Retain histograms and errors separately at each load; do not report an average that conceals saturation. Test overload at 2× the configured capacity for 10 min: bounded queues, explicit backpressure/drop counters, recovery within 10 epochs after normal load returns. No silent overwrite.

Collect host logs per node and master, anonymized identifiers, firmware/config hashes, queue high-water, attempts/ACKs/gaps, latency percentiles, drift uncertainty, reset reasons, SD latency, GNSS UART errors and per-channel dwell. A report template must distinguish compiled, simulated, and hardware-measured results. No hardware test has been run in this workspace.

## Gate and current authorization

The original prompt required approval at this point. On 2026-11-07 the user authorized further firmware work without the boards. That authorization permits architecture, the first compiling software slice and host-side validation. Hardware experiments remain pending until the equipment arrives. Later journal, GNSS, CSV and upload slices retain their incremental validation requirements; no software test implies hardware acceptance.
