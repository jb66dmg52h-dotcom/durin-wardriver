# AP capture scheduler — DURIN v0.16

Nodes 1–3 use a synchronized 17-dwell weighted cycle. Channels 1, 6 and 11 each
appear three times; channels 2–5 and 7–10 appear once. Active nodes take different
positions in the cycle, so they do not duplicate a dwell, while every individual
node still covers channels 1–11 during each complete cycle.

The ADV sends the current active 2.4 GHz node mask in the previously unused SYNC
ack field. A node that has not reported for six seconds is removed from the mask;
the remaining nodes immediately redistribute the cycle between themselves. A
returning node is added on its next HELLO/SYNC exchange. Node 4 retains the complete
Canadian 5 GHz schedule.

SYNC also advertises a capability bit. Nodes send the original eight-byte HELLO
until that bit is observed, preserving connection and OTA compatibility with v0.15
ADV firmware. New HELLO health fields report cumulative beacon captures, callback
queue drops, immediate send errors, discarded observations and unacknowledged batch
retries. The Nodes screen shows per-node AP, queue-drop and retry counts.

Deployment order is ADV v0.16 first, followed by the embedded C5 v0.3.0-scheduler
image through the Nodes-page OTA command. Existing NVS pairing data is unchanged.

Validation:

- Host protocol tests cover every active-node mask, full per-node channel coverage,
  priority-channel weighting and simultaneous-channel non-overlap.
- Authentication/replay/loss simulation and 100,000 malformed-frame cases pass.
- Observation parser and 100,000-case fuzz test pass.
- ESP32-C5 and Cardputer ADV release builds pass; hardware RF behavior remains to
  be checked after deployment.
