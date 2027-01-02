// Exercise the shipped ADV state machine and wire codec, replacing only the SDK,
// storage worker and radio. No serial port, network or real device is involved.
#include "adv_nodes.h"
#include "node_writer.h"
#include <esp_app_desc.h>
#include <esp_app_format.h>
#include <esp_now.h>
#include <nvs.h>
#include <cassert>
#include <cstdio>
#include <deque>
extern "C" {
#include "../firmware/common/config.h"
}

constexpr uint32_t clusterId = 77, infoCaps = CL_CAP_BOOT_INFO | CL_CAP_BOOT_REPORT;
static constexpr uint8_t base[] = {4, 1, 3}; // Deliberately sparse and out of order.
static peer_config peer(uint8_t id) {
    peer_config p{};
    p.mac[0] = 2;
    p.node = p.mac[5] = p.lmk[0] = id;
    return p;
}
bool config_load(app_config *cfg) {
    *cfg = {};
    cfg->version = 1;
    cfg->cluster = clusterId;
    cfg->pmk[0] = 7;
    for (auto id : base) cfg->peers[cfg->count++] = peer(id);
    return true;
}
int nvs_get_blob(int, const char *key, void *out, size_t *size) {
    struct { uint32_t version, cluster; peer_config p; } aux{1, clusterId, peer(5)};
    assert(!strcmp(key, "node5") && *size == sizeof(aux));
    memcpy(out, &aux, sizeof(aux));
    return ESP_OK;
}
bool config_save(const app_config *) { return false; }
bool nodeWriterStart() { return true; }
static std::deque<NodeWrite> completed;
bool nodeWriterPoll(NodeWrite &job) {
    if (completed.empty()) return false;
    job = completed.front();
    completed.pop_front();
    return true;
}
static bool tripFixture;
static uint8_t fakeResult = CL_SAVED;
bool nodeWriterOffer(const NodeWrite &job) {
    assert(tripFixture && job.node == 5);
    if (fakeResult == CL_WRITER_FULL) return false;
    completed.push_back(job);
    return true;
}
static bool localPending;
bool localWritesPending() { return localPending; }
bool localRowsReady(unsigned) { return !localPending; }
void countLocalWrite(const NodeWrite &job) {
    assert(localPending && job.local && job.local->sealed);
    localPending = false;
}
bool advLogNode(const cl_observation &, uint8_t) { assert(false); return false; }
void prepareNodeWrite(NodeWrite &job, const cl_observation &, bool capture) {
    assert(tripFixture && capture && job.node == 5);
    job.drive = 14;
    job.result = fakeResult;
}
void countNodeWrite(const NodeWrite &) {}

static uint8_t image[4096];
static const auto buildId = image + 176;
static std::deque<cl_msg> tx;
static bool peerTag(const uint8_t *key, const uint8_t *, size_t, uint8_t *out) {
    memset(out, key[0], CL_TAG);
    return true;
}
int esp_now_send(const uint8_t *mac, const uint8_t *data, size_t size) {
    cl_msg m{};
    auto p = peer(mac[5]);
    assert(!memcmp(p.mac, mac, sizeof(p.mac)));
    assert(cl_decode(data, size, p.lmk, peerTag, &m));
    assert(m.node == p.node && m.cluster == clusterId);
    if (m.node == 5) {
        assert(tripFixture && !advNodesUpdateStatus().active);
        assert(m.type == CL_SYNC || m.type == CL_ACK);
    }
    if (advNodesUpdateStatus().inventory)
        assert(m.type == CL_SYNC && m.ack == (infoCaps | CL_SYNC_INFO_ONLY));
    tx.push_back(m);
    return ESP_OK;
}
static cl_msg take(uint8_t id, uint8_t type) {
    assert(!tx.empty());
    cl_msg m = tx.front();
    tx.pop_front();
    assert(m.node == id && m.type == type);
    return m;
}
static void inject(cl_msg m, unsigned copies = 1) {
    static uint32_t seq;
    m.cluster = clusterId;
    m.seq = ++seq;
    uint8_t data[CL_MAX_FRAME];
    auto p = peer(m.node);
    size_t n = cl_encode(&m, p.lmk, peerTag, data);
    assert(hostReceive && n);
    esp_now_recv_info_t rx{p.mac, nullptr};
    for (unsigned copy = 0; copy < copies; ++copy) hostReceive(&rx, data, int(n));
    advNodesService(tripFixture);
}
static void hello(uint8_t id, uint64_t boot, uint32_t caps = infoCaps) {
    cl_msg m{};
    m.type = CL_HELLO;
    m.node = id;
    m.boot = boot;
    m.ack = caps;
    m.length = CL_HELLO_BASE_BYTES;
    cl_put64(m.payload, 99);
    inject(m);
}
static cl_msg report(const cl_msg &sync, bool same = true) {
    assert(sync.ack & CL_CAP_BOOT_REPORT);
    cl_msg m{};
    m.type = CL_OTA_STATUS;
    m.node = sync.node;
    m.boot = cl_get64(sync.payload);
    m.session = sync.session;
    m.ack = sync.seq;
    m.length = CL_BOOT_REPORT_BYTES;
    m.payload[0] = CL_BOOT_VALID;
    memcpy(m.payload + 1, buildId, 32);
    if (!same) m.payload[1] ^= 1; // Same version string, different build.
    if (sync.ack & CL_CAP_BOOT_INFO) {
        const cl_boot_info info{"0.4.2", 310, 75000, 61234, 1};
        assert(cl_write_boot_info(&m, &info));
    }
    return m;
}
static AdvNodeDetail row(uint8_t id) {
    AdvNodeDetail rows[5]{};
    auto n = advNodeDetails(rows, 5);
    for (unsigned i = 0; i < n; ++i)
        if (rows[i].node == id) return rows[i];
    assert(false);
    return {};
}

// Exercise display accounting independently of C5 maintenance and radio.
static void auxiliaryCounts() {
    advNodesBeginTrip(12);
    verifiedCsv::Batch block{};
    block.sealed = localPending = true;
    NodeWrite local{};
    local.local = &block;
    local.peer = verifiedCsv::noPeer; // Never index the peer table for a local write.
    completed.push_back(local);
    assert(advNodeWritesPending());
    advNodesService(false);
    assert(!advNodeWritesPending() && !row(5).saved && !row(1).tripSaved);
    advNodesLegacySaved(0);
    assert(row(base[0]).tripSaved == 1);
    advNodesBeginTrip(12);
    NodeWrite w{};
    w.peer = 3; // N5 follows the three sparse base peers in this fixture.
    w.node = 5;
    w.drive = 11;
    w.result = CL_SAVED;
    completed.push_back(w);
    w.drive = 12;
    w.result = CL_DUPLICATE;
    completed.push_back(w);
    w.result = CL_SD_ERROR;
    completed.push_back(w);
    advNodesDrainWrites();
    assert(!row(5).tripSaved);
    w.result = CL_SAVED;
    completed.push_back(w);
    completed.push_back(w);
    advNodesDrainWrites();
    assert(row(5).tripSaved == 2 && row(5).firmware == NodeFirmware::Auxiliary);
    assert(!row(4).tripSaved && !row(3).tripSaved && !row(1).tripSaved);
    advNodesBeginTrip(13);
    assert(!row(5).tripSaved && !row(5).tripReports && row(5).saved == 3);
}

static void auxiliarySession() {
    // Local fixture for the original eight-byte HELLO and the single-row
    // delivery envelope. Do not require a C5 boot or health extension.
    assert(advNodesSet(true));
    tripFixture = true;
    advNodesBeginTrip(14);
    hello(5, 23, 0);
    auto sync = take(5, CL_SYNC);
    assert(sync.length == 16 && sync.session && cl_get64(sync.payload) == 23);
    assert(cl_get64(sync.payload + 8) == 99);
    assert(row(5).online && !row(5).tripReports && !row(5).hasInfo);

    cl_msg m{};
    m.type = CL_BATCH;
    m.boot = 23;
    m.node = 5;
    m.session = sync.session;
    cl_observation sample{};
    sample.bssid[0] = 2;
    sample.channel = 1;
    sample.rssi = -50;
    m.length = cl_obs_encode(m.payload, &sample, 1);
    assert(m.length == 48);
    m.payload[0] = CL_DELIVERY_VERSION;
    uint32_t attempts = 0;
    for (auto code : {CL_NO_POSITION, CL_SD_ERROR, CL_DUPLICATE, CL_WRITER_FULL, CL_SAVED}) {
        fakeResult = code;
        inject(m);
        ++attempts;
        auto response = take(5, CL_ACK);
        assert(response.length == 2 && response.payload[0] == CL_DELIVERY_VERSION);
        assert(response.payload[1] == (code == CL_WRITER_FULL ? CL_WRITER_FULL : CL_QUEUED));
        assert(!row(5).tripSaved && row(5).tripReports == attempts);
        if (code != CL_WRITER_FULL) {
            assert(row(5).tripOutcome == CL_QUEUED);
            advNodesDrainWrites();
            auto final = take(5, CL_ACK);
            assert(final.ack == response.ack && final.payload[1] == code);
        }
        assert(row(5).tripOutcome == code);
        assert(row(5).tripSaved == (code == CL_SAVED ? 1u : 0u));
    }
    hostMs += 5999;
    assert(row(5).online);
    ++hostMs;
    assert(!row(5).online && row(5).ageMs == 6000 && row(5).tripSaved == 1);
    advNodesBeginTrip(15);
    assert(!row(5).tripSaved && !row(5).tripReports && !row(5).tripOutcome);
    assert(tx.empty() && !advNodeWritesPending());
    tripFixture = false;
    advNodesSet(false);
}

static void inventory() {
    assert(advNodesInventoryStart(image, sizeof(image)));
    assert(!advNodesUpdateStart(image, sizeof(image), 1));
    hello(5, 1);
    hello(1, 1, CL_CAP_BOOT_REPORT); // Earlier build must stay idle.
    assert(tx.empty() && row(1).firmware == NodeFirmware::Legacy);
    assert(row(5).firmware == NodeFirmware::Auxiliary);

    hello(4, 1);
    auto stale = report(take(4, CL_SYNC));
    hello(4, 1);
    auto valid = report(take(4, CL_SYNC));
    hello(3, 1); // Two outstanding requests must be tracked independently.
    auto other = report(take(3, CL_SYNC), false);
    inject(stale);
    auto wrong = valid;
    ++wrong.session;
    inject(wrong);
    wrong = valid;
    wrong.payload[CL_BOOT_REPORT_BYTES] = 0; // Empty version in an otherwise matched reply.
    inject(wrong);
    assert(!row(4).hasInfo && row(4).firmware == NodeFirmware::Checking);
    inject(valid);
    inject(other);
    auto s = advNodesUpdateStatus();
    assert(!s.active && s.inventory && s.total == 3 && s.completed == 3);
    assert(s.current == 1 && s.different == 1 && s.legacy == 1 && tx.empty());
    assert(row(4).firmware == NodeFirmware::Current && row(4).hasInfo);
    assert(row(4).info.uptime_s == 310 && row(4).info.min_heap == 61234);
    assert(row(3).firmware == NodeFirmware::Different);

    // An inspection may borrow the link while stopped. A new boot after
    // deinit must invalidate the prior build even with no new health data.
    assert(!advNodesSet(false) && advNodesSet(true));
    hello(3, 2);
    assert(!row(3).hasInfo && row(3).firmware == NodeFirmware::Unknown);
    // No carry-over of last run's good state. Cross the millisecond wrap.
    hostMs = UINT32_MAX - 5000;
    assert(advNodesInventoryStart(image, sizeof(image)));
    hello(4, 2);
    auto late = report(take(4, CL_SYNC));
    hello(3, 1, 0);
    hostMs += 15001;
    advNodesService(false);
    inject(late);
    s = advNodesUpdateStatus();
    assert(!s.active && s.failedMask == 9 && s.unconfirmedMask == 8);
    assert(row(1).firmware == NodeFirmware::Offline);
    assert(row(4).firmware == NodeFirmware::Unconfirmed && !row(4).hasInfo);
    assert(tx.empty());
}

static void ack(const cl_msg &request, uint64_t boot, uint32_t offset) {
    cl_msg m{};
    m.type = CL_OTA_STATUS;
    m.node = request.node;
    m.boot = boot;
    m.session = request.session;
    m.ack = request.seq;
    m.length = 5;
    m.payload[0] = request.type == CL_OTA_END ? CL_OTA_COMPLETE : CL_OTA_READY;
    cl_put32(m.payload + 1, offset);
    // The ADV drains up to four packets before issuing another request.
    // An ACK already in that same drain cannot acknowledge the next chunk.
    inject(m, 2);
}

static void selectedUpdate() {
    assert(advNodesUpdateStart(image, sizeof(image), 1));
    assert(!advNodesInventoryStart(image, sizeof(image)));
    auto s = advNodesUpdateStatus();
    assert(s.active && !s.inventory && s.node == 1 && s.total == 1);
    hello(4, 2);
    hello(3, 1);
    hello(5, 1);
    assert(tx.empty());
    hello(1, 1, CL_CAP_BOOT_REPORT);
    auto sync = take(1, CL_SYNC);
    assert(!(sync.ack & (CL_CAP_BOOT_INFO | CL_SYNC_INFO_ONLY)));
    inject(report(sync, false)); // Existing 0.4.1 boot report, 33 bytes.
    auto begin = take(1, CL_OTA_BEGIN);
    assert(begin.length == CL_OTA_META && cl_get32(begin.payload) == sizeof(image));
    uint32_t offset = 0;
    ack(begin, 1, offset);
    while (offset < sizeof(image)) {
        auto data = take(1, CL_OTA_DATA);
        assert(data.length > 4 && cl_get32(data.payload) == offset);
        const auto bytes = data.length - 4;
        assert(offset + bytes <= sizeof(image));
        assert(!memcmp(data.payload + 4, image + offset, bytes));
        offset += bytes;
        ack(data, 1, offset);
    }
    auto end = take(1, CL_OTA_END);
    assert(end.length == CL_OTA_META && !memcmp(end.payload, begin.payload, CL_OTA_META));
    // Drop the END acknowledgment. A new boot still needs a validated report.
    hello(1, 2);
    auto pending = report(take(1, CL_SYNC));
    pending.payload[0] = CL_BOOT_UNVERIFIED;
    inject(pending);
    assert(advNodesUpdateStatus().verifying && !advNodesUpdateStatus().completed);
    hostMs += 11000;
    hello(1, 2);
    auto valid = report(take(1, CL_SYNC));
    auto stale = valid;
    --stale.boot;
    inject(stale);
    assert(advNodesUpdateStatus().verifying);
    inject(valid);
    s = advNodesUpdateStatus();
    assert(!s.active && s.completed == 1 && !s.current && !s.failed && tx.empty());
    assert(row(1).firmware == NodeFirmware::Current && row(1).hasInfo);
}

static void duplicateEnd() {
    // Resume a complete image that still needs its END request. Two END
    // acknowledgements still require exactly one validated new boot.
    assert(advNodesUpdateStart(image, sizeof(image), 1));
    hello(1, 2);
    inject(report(take(1, CL_SYNC), false));
    ack(take(1, CL_OTA_BEGIN), 2, sizeof(image));
    ack(take(1, CL_OTA_END), 2, sizeof(image));
    auto s = advNodesUpdateStatus();
    assert(s.verifying && !s.completed && !s.failed && tx.empty());
    hello(1, 3);
    inject(report(take(1, CL_SYNC)));
    s = advNodesUpdateStatus();
    assert(!s.active && s.completed == 1 && !s.failed && tx.empty());
}

static void updateFailuresAndRepeat() {
    // A legacy node can resume at BEGIN. Backwards DATA offsets must terminate.
    assert(advNodesUpdateStart(image, sizeof(image), 3));
    hello(3, 1, 0);
    take(3, CL_SYNC);
    ack(take(3, CL_OTA_BEGIN), 1, CL_OTA_CHUNK);
    auto data = take(3, CL_OTA_DATA);
    assert(cl_get32(data.payload) == CL_OTA_CHUNK);
    ack(data, 1, 0);
    auto s = advNodesUpdateStatus();
    assert(!s.active && s.failedMask == 4 && s.error == CL_OTA_ERR_OFFSET);
    assert(row(3).firmware == NodeFirmware::Failed && tx.empty());

    // All paired base nodes already match. No BEGIN, even after a previous failure.
    assert(advNodesUpdateStart(image, sizeof(image)));
    for (uint8_t id : base) {
        assert(advNodesUpdateStatus().node == id);
        hello(id, 3);
        inject(report(take(id, CL_SYNC)));
    }
    s = advNodesUpdateStatus();
    assert(!s.active && s.total == 3 && s.completed == 3 && s.current == 3);
    assert(!s.failed && !s.failedMask && tx.empty());
    hello(3, 4); // New boot after completion invalidates the cached version.
    assert(row(3).firmware == NodeFirmware::Unknown && !row(3).hasInfo);

    // Silence from a reporting node is not permission to flash it.
    assert(advNodesUpdateStart(image, sizeof(image), 4));
    hello(4, 3);
    take(4, CL_SYNC);
    hostMs += 30001;
    advNodesService(false);
    s = advNodesUpdateStatus();
    assert(!s.active && s.failedMask == 8 && s.unconfirmedMask == 8 && tx.empty());
}

int main() {
    advNodesInit();
    assert(advNodesStatus().configured == 4);
    assert(!advNodesInventoryStart(image, sizeof(image)));
    image[0] = ESP_IMAGE_HEADER_MAGIC;
    image[12] = ESP_CHIP_ID_ESP32C5;
    cl_put32(image + 32, ESP_APP_DESC_MAGIC_WORD);
    memcpy(image + 48, "0.4.2", 6);
    for (unsigned i = 176; i < sizeof(image); ++i) image[i] = uint8_t(i * 13);
    assert(!advNodesUpdateStart(image, sizeof(image), 2)); // Unpaired.
    assert(!advNodesUpdateStart(image, sizeof(image), 5)); // Paired but auxiliary.
    auxiliaryCounts();
    auxiliarySession();
    inventory();
    selectedUpdate();
    duplicateEnd();
    updateFailuresAndRepeat();
    puts("Node manager PASS: N5 delivery and restart, passive inventory, targeted OTA, duplicate ACKs, lost END, stale reports, offsets and skip");
}
