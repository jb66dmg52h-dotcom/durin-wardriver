#include "adv_nodes.h"
#include "node_boot_check.h"
#include <esp_app_desc.h>
#include <esp_app_format.h>
#include "node_writer.h"
#include <Arduino.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_timer.h>
#include <esp_random.h>
#include <nvs.h>
#include <mbedtls/md.h>
#include <mbedtls/base64.h>
#include <mbedtls/sha256.h>
#include <freertos/queue.h>
extern "C" {
#include "../../common/config.h"
}
namespace {
app_config config;
constexpr uint8_t AUX_NODE_ID = 5;
constexpr uint8_t MAX_NODE_PEERS = CL_NODES + 1;
struct AuxConfig { uint32_t version, cluster; peer_config peer; };
peer_config auxPeer;
bool auxReady;
cl_peer_state peers[MAX_NODE_PEERS];
AdvNodesStatus status;
uint64_t boot;
uint32_t sequence;
QueueHandle_t queue;
int8_t lastRssi[MAX_NODE_PEERS];
struct NodeStats { uint32_t batches, observations, duplicates; } nodeStats[MAX_NODE_PEERS];
// Report attempts can repeat. Count a saved row only once its writer
// confirms it. Keep this display state separate from wire ACK statistics.
struct TripCounts { uint32_t reports, saved; uint8_t outcome; } tripCounts[MAX_NODE_PEERS];
uint32_t displayedDrive;
cl_node_health nodeHealth[MAX_NODE_PEERS];
// Keep boot identity across temporary link shutdown and fresh inventory runs.
uint64_t lastSeenBoot[MAX_NODE_PEERS];
bool healthKnown[MAX_NODE_PEERS];
struct NodeSnapshot {
    NodeFirmware state;
    uint32_t request, reportedMs;
    uint8_t error;
    bool heard, hasInfo;
    cl_boot_info info;
};
NodeSnapshot snapshots[MAX_NODE_PEERS];
constexpr uint32_t INVENTORY_MS = 15000;
uint32_t inventoryStarted;
constexpr uint32_t INFO_CAPS = CL_CAP_BOOT_REPORT | CL_CAP_BOOT_INFO;
enum UpdatePhase { UPDATE_IDLE, UPDATE_WAIT_NODE, UPDATE_BEGIN, UPDATE_DATA, UPDATE_END, UPDATE_VERIFY };
AdvNodeUpdateStatus otaStatus;
UpdatePhase updatePhase;
const uint8_t *updateImage;
uint8_t updatePeer, updateAttempts;
uint32_t updateLastTxMs, updateRequestSeq;
uint64_t transferBoot;
NodeBootCheck bootCheck;
const uint8_t *targetElf;
constexpr uint8_t UNCONFIRMED = 254; // Local only, never a transfer ACK.
uint8_t updateHash[32];
struct Packet { uint8_t mac[6], data[CL_MAX_FRAME]; uint16_t length; int8_t rssi; };
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
uint8_t peerCount() { return config.count + (auxReady ? 1 : 0); }
peer_config &peerAt(unsigned i) { return i < config.count ? config.peers[i] : auxPeer; }
bool nonzero(const uint8_t *data, size_t length) {
    uint8_t value = 0;
    while (length--) value |= *data++;
    return value != 0;
}
bool validAux(const AuxConfig &aux) {
    if (aux.version != 1 || aux.cluster != config.cluster || aux.peer.node != AUX_NODE_ID ||
        !nonzero(aux.peer.mac, sizeof(aux.peer.mac)) || (aux.peer.mac[0] & 1) ||
        !nonzero(aux.peer.lmk, sizeof(aux.peer.lmk))) return false;
    for (unsigned i = 0; i < config.count; ++i)
        if (!memcmp(aux.peer.mac, config.peers[i].mac, sizeof(aux.peer.mac)) ||
            !memcmp(aux.peer.lmk, config.peers[i].lmk, sizeof(aux.peer.lmk))) return false;
    return true;
}
bool loadAux() {
    nvs_handle_t handle;
    AuxConfig aux = {};
    size_t size = sizeof(aux);
    if (nvs_open("cluster_aux", NVS_READONLY, &handle) != ESP_OK) return false;
    esp_err_t error = nvs_get_blob(handle, "node5", &aux, &size);
    nvs_close(handle);
    if (error != ESP_OK || size != sizeof(aux) || !validAux(aux)) return false;
    auxPeer = aux.peer;
    memset(&aux, 0, sizeof(aux));
    return true;
}
uint64_t random64() {
    uint64_t value;
    do { esp_fill_random(&value, sizeof(value)); } while (!value);
    return value;
}
uint64_t persistentBootId() {
    nvs_handle_t handle;
    uint64_t current = 0;
    if (nvs_open("cluster_master", NVS_READWRITE, &handle) == ESP_OK) {
        esp_err_t read = nvs_get_u64(handle, "boot_id", &current);
        if ((read == ESP_OK || read == ESP_ERR_NVS_NOT_FOUND) && current != UINT64_MAX) {
            uint64_t next = current + 1;
            if (nvs_set_u64(handle, "boot_id", next) == ESP_OK && nvs_commit(handle) == ESP_OK) {
                nvs_close(handle);
                return next;
            }
        }
        nvs_close(handle);
    }
    return random64();
}
bool tag(const uint8_t key[16], const uint8_t *data, size_t size, uint8_t out[16]) {
    uint8_t digest[32];
    auto info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (!info || mbedtls_md_hmac(info, key, 16, data, size, digest)) return false;
    memcpy(out, digest, 16);
    memset(digest, 0, sizeof(digest));
    return true;
}
void receive(const esp_now_recv_info_t *info, const uint8_t *data, int length) {
    if (!info || !data || length < CL_HEADER + CL_TAG || length > CL_MAX_FRAME) return;
    Packet p = {};
    p.length = length;
    p.rssi = info->rx_ctrl ? info->rx_ctrl->rssi : 0;
    memcpy(p.mac, info->src_addr, 6);
    memcpy(p.data, data, length);
    if (xQueueSend(queue, &p, 0) != pdTRUE) {
        portENTER_CRITICAL(&lock); status.dropped++; portEXIT_CRITICAL(&lock);
    }
}
bool send(unsigned i, cl_msg &m) {
    if (sequence == UINT32_MAX) { advNodesSet(false); return false; }
    peer_config &target = peerAt(i);
    m.node = target.node;
    m.cluster = config.cluster;
    m.boot = boot;
    m.seq = ++sequence;
    uint8_t data[CL_MAX_FRAME];
    size_t n = cl_encode(&m, target.lmk, tag, data);
    bool ok = n && esp_now_send(target.mac, data, n) == ESP_OK;
    if (!ok) status.rejected++;
    return ok;
}
uint8_t active2gMask(int64_t now) {
    uint8_t mask = 0;
    for (unsigned i = 0; i < peerCount(); ++i)
        if (peerAt(i).node <= 3 && peers[i].last_us &&
            now - peers[i].last_us < 6000000)
            mask |= static_cast<uint8_t>(1u << (peerAt(i).node - 1));
    return mask;
}
void finishUpdate(uint8_t error) {
    updateImage = nullptr;
    otaStatus.active = false;
    if (error) otaStatus.error = error;
    Serial.printf("Node OTA finished completed=%u failed=%u total=%u error=%u node=%u phase=%u sent=%lu/%lu\n",
                  otaStatus.completed, otaStatus.failed, otaStatus.total, otaStatus.error, otaStatus.node,
                  static_cast<unsigned>(updatePhase), static_cast<unsigned long>(otaStatus.sent),
                  static_cast<unsigned long>(otaStatus.size));
    updatePhase = UPDATE_IDLE;
}
// A fresh inventory only talks to nodes that can report without starting
// their normal work. It has no transfer phase, image pointer or write fallback.
void inventoryResult(unsigned i, NodeFirmware result) {
    auto &s = snapshots[i];
    if (s.state != NodeFirmware::Checking) return;
    s.state = result;
    s.request = 0;
    const uint8_t bit = 1u << (peerAt(i).node - 1);
    if (result == NodeFirmware::Offline || result == NodeFirmware::Unconfirmed) {
        otaStatus.failed++;
        otaStatus.failedMask |= bit;
        if (result == NodeFirmware::Unconfirmed) otaStatus.unconfirmedMask |= bit;
    } else {
        otaStatus.completed++;
        if (result == NodeFirmware::Current) otaStatus.current++;
        if (result == NodeFirmware::Legacy) otaStatus.legacy++;
        if (result == NodeFirmware::Different) otaStatus.different++;
    }
    if (otaStatus.completed + otaStatus.failed == otaStatus.total) {
        otaStatus.active = false;
        Serial.printf("Node inventory current=%u different=%u legacy=%u missing=%u\n",
                      otaStatus.current, otaStatus.different, otaStatus.legacy, otaStatus.failed);
    }
}
void inventoryHello(unsigned i, const cl_msg &hello, cl_msg &reply) {
    if (i >= config.count || snapshots[i].state != NodeFirmware::Checking) return;
    auto &s = snapshots[i];
    s.heard = true;
    s.request = 0;
    if ((hello.ack & INFO_CAPS) != INFO_CAPS) {
        inventoryResult(i, NodeFirmware::Legacy);
        return;
    }
    reply.ack = INFO_CAPS | CL_SYNC_INFO_ONLY;
    if (send(i, reply)) s.request = reply.seq;
}
bool readSnapshot(unsigned i, const cl_msg &m) {
    if (!nonzero(m.payload + 1, 32) ||
        (m.payload[0] != CL_BOOT_VALID && m.payload[0] != CL_BOOT_UNVERIFIED))
        return false;
    cl_boot_info info = {};
    if (m.length == CL_BOOT_INFO_BYTES && !cl_read_boot_info(&m, &info)) return false;
    auto &s = snapshots[i];
    s.reportedMs = millis();
    s.hasInfo = m.length == CL_BOOT_INFO_BYTES;
    s.info = info;
    return true;
}
void inventoryReport(unsigned i, const cl_msg &m) {
    auto &s = snapshots[i];
    const auto &p = peers[i];
    if (i >= config.count || s.state != NodeFirmware::Checking || !s.request ||
        m.length != CL_BOOT_INFO_BYTES || m.ack != s.request || m.boot != p.boot ||
        !p.session || m.session != p.session || !readSnapshot(i, m))
        return;
    s.request = 0;
    if (m.payload[0] == CL_BOOT_VALID)
        inventoryResult(i, memcmp(m.payload + 1, targetElf, 32)
                               ? NodeFirmware::Different : NodeFirmware::Current);
}
void selectUpdatePeer(uint8_t index) {
    updatePeer = index;
    otaStatus.node = config.peers[index].node;
    otaStatus.sent = 0;
    updatePhase = UPDATE_WAIT_NODE;
    updateAttempts = 0;
    updateLastTxMs = updateRequestSeq = 0;
    bootCheck = NodeBootCheck(millis());
    snapshots[index] = {};
    snapshots[index].state = NodeFirmware::Checking;
}
void advanceUpdate(uint8_t error) {
    auto &s = snapshots[updatePeer];
    s.error = error;
    s.state = !error ? NodeFirmware::Current :
              error == UNCONFIRMED ? NodeFirmware::Unconfirmed :
              error == CL_OTA_ERR_REQUEST && updatePhase == UPDATE_WAIT_NODE
                   ? NodeFirmware::Offline : NodeFirmware::Failed;
    if (error) {
        otaStatus.failed++;
        otaStatus.failedMask |= 1u << (otaStatus.node - 1);
        if (error == UNCONFIRMED)
            otaStatus.unconfirmedMask |= 1u << (otaStatus.node - 1);
        if (!otaStatus.error) otaStatus.error = error;
        Serial.printf("Node OTA skipped node=%u error=%u completed=%u failed=%u total=%u\n",
                      otaStatus.node, error, otaStatus.completed, otaStatus.failed, otaStatus.total);
    }
    if (otaStatus.completed + otaStatus.failed >= otaStatus.total) {
        finishUpdate(0);
        return;
    }
    selectUpdatePeer(updatePeer + 1);
}
void verifyReboot() {
    updatePhase = UPDATE_VERIFY;
    updateRequestSeq = 0;
    bootCheck = NodeBootCheck(millis(), transferBoot);
}
void applyCheck(NodeBootCheck::Result result) {
    switch (result) {
    case NodeBootCheck::WAIT:
        return;
    case NodeBootCheck::TRANSFER:
        transferBoot = peers[updatePeer].boot;
        updatePhase = UPDATE_BEGIN;
        return;
    case NodeBootCheck::CURRENT:
    case NodeBootCheck::VERIFIED:
        if (result == NodeBootCheck::CURRENT) ++otaStatus.current;
        ++otaStatus.completed;
        Serial.printf("Node OTA node=%u %s\n", otaStatus.node,
                      result == NodeBootCheck::CURRENT ? "already current" : "boot verified");
        advanceUpdate(0);
        return;
    case NodeBootCheck::DIFFERENT:
        advanceUpdate(CL_OTA_ERR_IMAGE);
        return;
    case NodeBootCheck::OFFLINE:
        advanceUpdate(CL_OTA_ERR_REQUEST);
        return;
    case NodeBootCheck::UNCONFIRMED:
        advanceUpdate(UNCONFIRMED);
        return;
    }
}
void fillUpdateMeta(cl_msg &m) {
    m.length = CL_OTA_META;
    cl_put32(m.payload, otaStatus.size);
    memcpy(m.payload + 4, updateHash, sizeof(updateHash));
}
bool sendUpdateFrame() {
    if (!otaStatus.active || otaStatus.inventory || !updateImage || updatePeer >= config.count ||
        !peers[updatePeer].session) return false;
    cl_msg m = {};
    m.session = peers[updatePeer].session;
    if (updatePhase == UPDATE_BEGIN) {
        m.type = CL_OTA_BEGIN;
        fillUpdateMeta(m);
    } else if (updatePhase == UPDATE_DATA) {
        uint32_t remaining = otaStatus.size - otaStatus.sent;
        size_t bytes = min<uint32_t>(remaining, CL_OTA_CHUNK);
        m.type = CL_OTA_DATA;
        m.length = bytes + 4;
        cl_put32(m.payload, otaStatus.sent);
        memcpy(m.payload + 4, updateImage + otaStatus.sent, bytes);
    } else if (updatePhase == UPDATE_END) {
        m.type = CL_OTA_END;
        fillUpdateMeta(m);
    } else return false;
    bool ok = send(updatePeer, m);
    updateRequestSeq = m.seq;
    updateLastTxMs = millis();
    updateAttempts++;
    return ok;
}
void serviceUpdate() {
    if (!otaStatus.active) return;
    uint32_t now = millis();
    if (otaStatus.inventory) {
        if (now - inventoryStarted >= INVENTORY_MS) {
            for (unsigned i = 0; i < config.count; ++i)
                inventoryResult(i, snapshots[i].heard ? NodeFirmware::Unconfirmed : NodeFirmware::Offline);
        }
        return;
    }
    if (updatePhase == UPDATE_WAIT_NODE || updatePhase == UPDATE_VERIFY) {
        applyCheck(bootCheck.timeout(now));
        return;
    }
    if (!updateLastTxMs || now - updateLastTxMs >= 250) {
        if (updateAttempts >= 20) {
            // A reboot may have swallowed the last transfer ACK.
            if (updatePhase == UPDATE_END) {
                verifyReboot();
                return;
            }
            advanceUpdate(CL_OTA_ERR_REQUEST);
            return;
        }
        sendUpdateFrame();
    }
}
}
bool advNodesCheckStorage() {
    status.writerReady = nodeWriterStart();
    if (!queue) queue = xQueueCreate(12, sizeof(Packet));
    status.inboxReady = queue != nullptr;
    return status.writerReady && status.inboxReady;
}
void advNodesBeginTrip(uint32_t drive) {
    displayedDrive = drive;
    memset(tripCounts, 0, sizeof(tripCounts));
}

void advNodesInit() {
    bool loaded = config_load(&config);
    if (loaded) {
        auxReady = loadAux();
        status.configured = peerCount();
    }
    else memset(&config, 0, sizeof(config));
    Serial.printf("Node pairing NVS=%s configured=%u aux5=%s\n",
                  loaded ? "ready" : "missing", status.configured,
                  auxReady ? "ready" : "missing");
    if (!advNodesCheckStorage())
        Serial.printf("Node storage unavailable writer=%u inbox=%u\n",
                      status.writerReady, status.inboxReady);
    boot = persistentBootId();
}
bool advNodesRestoreConfigBase64(const char *encoded) {
    if (!encoded) return false;
    app_config restored = {};
    size_t decoded = 0;
    int result = mbedtls_base64_decode(reinterpret_cast<uint8_t *>(&restored),
                                       sizeof(restored), &decoded,
                                       reinterpret_cast<const uint8_t *>(encoded),
                                       strlen(encoded));
    bool saved = result == 0 && decoded == sizeof(restored) && config_save(&restored);
    memset(&restored, 0, sizeof(restored));
    return saved;
}
bool advNodesRestoreAuxBase64(const char *encoded) {
    if (!encoded || !config.count) return false;
    AuxConfig aux = {.version = 1, .cluster = config.cluster, .peer = {}};
    size_t decoded = 0;
    int result = mbedtls_base64_decode(reinterpret_cast<uint8_t *>(&aux.peer),
                                       sizeof(aux.peer), &decoded,
                                       reinterpret_cast<const uint8_t *>(encoded),
                                       strlen(encoded));
    if (result || decoded != sizeof(aux.peer) || !validAux(aux)) {
        memset(&aux, 0, sizeof(aux));
        return false;
    }
    nvs_handle_t handle;
    esp_err_t error = nvs_open("cluster_aux", NVS_READWRITE, &handle);
    if (error == ESP_OK) {
        error = nvs_set_blob(handle, "node5", &aux, sizeof(aux));
        if (error == ESP_OK) error = nvs_commit(handle);
        nvs_close(handle);
    }
    memset(&aux, 0, sizeof(aux));
    return error == ESP_OK;
}
bool advNodesSet(bool enabled) {
    if (!enabled && otaStatus.active) return true;
    if (enabled == status.enabled) return enabled;
    if (!enabled) {
        esp_now_unregister_recv_cb();
        esp_now_deinit();
        status.enabled = status.ready = false;
        status.online = 0;
        memset(peers, 0, sizeof(peers));
        if (queue) xQueueReset(queue);
        return false;
    }
    if (!peerCount() || !queue) return false;
    if (esp_wifi_set_channel(CL_HOME, WIFI_SECOND_CHAN_NONE) != ESP_OK ||
        esp_now_init() != ESP_OK) return false;
    bool ok = esp_now_set_pmk(config.pmk) == ESP_OK;
    for (unsigned i = 0; i < peerCount() && ok; i++) {
        peer_config &target = peerAt(i);
        esp_now_peer_info_t p = {};
        p.channel = CL_HOME; p.ifidx = WIFI_IF_STA; p.encrypt = true;
        memcpy(p.peer_addr, target.mac, 6);
        memcpy(p.lmk, target.lmk, 16);
        ok = esp_now_add_peer(&p) == ESP_OK;
    }
    if (ok) ok = esp_now_register_recv_cb(receive) == ESP_OK;
    if (!ok) { esp_now_deinit(); return false; }
    status.enabled = status.ready = true;
    return true;
}
static NodeWrite activeWrites[MAX_NODE_PEERS];
void advNodesLegacySaved(uint8_t peer) {
    if (peer >= MAX_NODE_PEERS) return;
    ++status.saved;
    ++tripCounts[peer].saved;
}
bool advNodeWritesPending() {
    if (localWritesPending()) return true;
    for(const auto &w:activeWrites) if(w.seq) return true;
    return false;
}
static uint32_t delivery[MAX_NODE_PEERS][8], receivedRows[MAX_NODE_PEERS];
static void deliveryAck(unsigned i,uint32_t seq,uint64_t session,NodeResult outcome) {
    cl_msg ack={}; ack.type=CL_ACK; ack.session=session; ack.ack=seq; ack.length=2;
    ack.payload[0]=CL_DELIVERY_VERSION; ack.payload[1]=outcome; send(i,ack);
}
// Let a pending trip summary account for completed rows before a newly
// received job can refill the same slot. This poll never waits for SD I/O.
void advNodesDrainWrites() {
    NodeWrite done;
    while(nodeWriterPoll(done)) {
        if (done.local) {
            countLocalWrite(done);
            continue;
        }
        unsigned i=done.peer;
        activeWrites[i]={};
        ++delivery[i][done.result];
        countNodeWrite(done);
        if (done.drive == displayedDrive && done.result != CL_INACTIVE && tripCounts[i].reports)
            tripCounts[i].outcome = done.result;
        if (done.result == CL_SAVED) {
            ++status.saved;
            if (done.drive == displayedDrive) ++tripCounts[i].saved;
        }
        if(done.result>=CL_NO_POSITION) ++status.skipped;
        if(status.enabled && i<peerCount() && peers[i].boot==done.boot &&
           peers[i].session==done.session)
            deliveryAck(i,done.seq,done.session,(NodeResult)done.result);
    }
}

void advNodesService(bool capture) {
    advNodesDrainWrites();
    if (!status.enabled) return;
    static uint32_t lastDeliveryLog;
    if(millis()-lastDeliveryLog>=10000) {
        lastDeliveryLog=millis();
        for(unsigned i=0;i<peerCount();++i) if(receivedRows[i]) {
            auto &d=delivery[i];
            Serial.printf("delivery node=%u receipts=%lu queued=%lu saved=%lu duplicate=%lu no_position=%lu sd_error=%lu full=%lu inactive=%lu\n",
                peerAt(i).node,receivedRows[i],d[CL_QUEUED],d[CL_SAVED],d[CL_DUPLICATE],d[CL_NO_POSITION],d[CL_SD_ERROR],d[CL_WRITER_FULL],d[CL_INACTIVE]);
        }
    }
    Packet rx;
    // Bounded work leaves keyboard, GPS and SD services responsive.
    for (unsigned work = 0; work < 4 && xQueueReceive(queue, &rx, 0) == pdTRUE; work++) {
        unsigned i = 0;
        while (i < peerCount() && memcmp(rx.mac, peerAt(i).mac, 6)) i++;
        cl_msg m;
        if (i == peerCount() ||
            !cl_decode(rx.data, rx.length, peerAt(i).lmk, tag, &m) ||
            m.cluster != config.cluster || m.node != peerAt(i).node) {
            status.rejected++; continue;
        }
        auto &p = peers[i];
        lastRssi[i] = rx.rssi;
        int64_t now = esp_timer_get_time();
        if (m.type == CL_HELLO &&
            (m.length == CL_HELLO_BASE_BYTES || m.length == CL_HELLO_HEALTH_BYTES) &&
            !m.session) {
            uint64_t previousBoot = p.boot;
            if (!cl_peer_hello(&p, &m, random64())) { status.rejected++; continue; }
            auto &snapshot = snapshots[i];
            if (lastSeenBoot[i] && lastSeenBoot[i] != p.boot) {
                nodeStats[i] = {};
                nodeHealth[i] = {};
                healthKnown[i] = false;
                const bool checking = snapshot.state == NodeFirmware::Checking;
                snapshot = {};
                if (checking) snapshot.state = NodeFirmware::Checking;
            }
            lastSeenBoot[i] = p.boot;
            cl_node_health health;
            if (cl_hello_health(&m, &health)) {
                nodeHealth[i] = health;
                healthKnown[i] = true;
            }
            p.last_us = now;
            // A normal SYNC can wake a paused C5. During maintenance only
            // the selected peer (or a read-only inventory peer) gets a reply.
            bool target = otaStatus.active && !otaStatus.inventory && i == updatePeer;
            if (otaStatus.active ? (otaStatus.inventory || target) : capture) {
                cl_msg reply = {};
                reply.type = CL_SYNC; reply.session = p.session;
                reply.epoch = now / 2000000; reply.time_us = now; reply.length = 16;
                reply.ack = CL_SYNC_CAP_HEALTH | active2gMask(now);
                cl_put64(reply.payload, p.boot);
                cl_put64(reply.payload + 8, p.challenge);
                if (otaStatus.active && otaStatus.inventory) {
                    inventoryHello(i, m, reply);
                    continue;
                }
                if (target && previousBoot && previousBoot != p.boot) {
                    if (updatePhase == UPDATE_END && updateAttempts)
                        verifyReboot(); // Lost END reply, new HELLO already here.
                    else if (updatePhase >= UPDATE_BEGIN && updatePhase <= UPDATE_END) {
                        advanceUpdate(CL_OTA_ERR_REQUEST);
                        continue;
                    }
                }
                bool check = target && (updatePhase == UPDATE_WAIT_NODE || updatePhase == UPDATE_VERIFY);
                if (check && bootCheck.probe(p.boot, m.ack))
                    reply.ack |= CL_CAP_BOOT_REPORT | (m.ack & CL_CAP_BOOT_INFO);
                if (send(i, reply) && check)
                    applyCheck(bootCheck.synced(p.boot, m.ack, reply.seq));
            }
        } else if (m.type == CL_OTA_STATUS && otaStatus.active && otaStatus.inventory) {
            inventoryReport(i, m);
        } else if (m.type == CL_OTA_STATUS && otaStatus.active && i == updatePeer &&
                   (updatePhase == UPDATE_WAIT_NODE || updatePhase == UPDATE_VERIFY)) {
            if (bootCheck.matches(m, p.boot, p.session) && readSnapshot(i, m))
                applyCheck(bootCheck.report(m, p.boot, p.session, targetElf));
        } else if (m.type == CL_OTA_STATUS && otaStatus.active && i == updatePeer &&
                   updatePhase >= UPDATE_BEGIN && updatePhase <= UPDATE_END &&
                   m.boot == p.boot && m.session == p.session && p.session &&
                   m.length == 5 && updateRequestSeq && m.ack == updateRequestSeq) {
            p.last_us = now;
            uint8_t result = m.payload[0];
            uint32_t next = cl_get32(m.payload + 1);
            // BEGIN can resume a partial image. DATA must acknowledge the
            // exact chunk sent, including on retry, or a stale offset can loop.
            const uint32_t expected = otaStatus.sent +
                min<uint32_t>(CL_OTA_CHUNK, otaStatus.size - otaStatus.sent);
            if (result >= CL_OTA_ERR_REQUEST || next > otaStatus.size ||
                (updatePhase == UPDATE_DATA && next != expected)) {
                Serial.printf("Node OTA rejected node=%u phase=%u result=%u next=%lu sent=%lu\n",
                              otaStatus.node, static_cast<unsigned>(updatePhase), result,
                              static_cast<unsigned long>(next),
                              static_cast<unsigned long>(otaStatus.sent));
                advanceUpdate(result >= CL_OTA_ERR_REQUEST ? result : static_cast<uint8_t>(CL_OTA_ERR_OFFSET));
            } else if ((updatePhase == UPDATE_BEGIN || updatePhase == UPDATE_DATA) &&
                       result == CL_OTA_READY) {
                // Retire this request before draining more queued packets.
                // A duplicate ACK in the same service pass belongs to this
                // chunk, even if the next frame has not been sent yet.
                updateRequestSeq = 0;
                otaStatus.sent = next;
                updatePhase = next < otaStatus.size ? UPDATE_DATA : UPDATE_END;
                updateAttempts = 0;
                updateLastTxMs = 0;
            } else if (updatePhase == UPDATE_END && result == CL_OTA_COMPLETE &&
                       next == otaStatus.size) {
                verifyReboot();
            } else status.rejected++;
        } else if (m.type == CL_BATCH && m.boot == p.boot && m.session == p.session && p.session) {
            if(m.length==2+CL_OBS_BYTES && m.payload[0]==CL_DELIVERY_VERSION) {
                m.payload[0]=CL_OBS_VERSION;
                cl_observation o;
                if(cl_obs_decode(m.payload,m.length,&o)!=1) { ++status.rejected; continue; }
                ++receivedRows[i]; p.last_us=now;
                if (capture) ++tripCounts[i].reports;
                NodeResult outcome=CL_WRITER_FULL;
                auto &current=activeWrites[i];
                if(current.seq && current.seq==m.seq && current.boot==m.boot) outcome=CL_QUEUED;
                else if(!current.seq) {
                    NodeWrite j={}; j.peer=i; j.node=m.node; j.seq=m.seq; j.session=m.session; j.boot=m.boot;
                    bool busy=false;
                    for(const auto &w:activeWrites) if(w.seq && !memcmp(w.bssid,o.bssid,6)) busy=true;
                    if(!busy) {
                        prepareNodeWrite(j,o,capture);
                        if(nodeWriterOffer(j)) { current=j; outcome=CL_QUEUED; }
                    }
                }
                // Count every delivery status sent, including QUEUED lease
                // renewals, so receipt and ACK outcome totals are auditable.
                ++delivery[i][outcome];
                if (capture) tripCounts[i].outcome = outcome;
                deliveryAck(i,m.seq,m.session,outcome);
                continue;
            }
            cl_observation items[CL_OBS_MAX];
            unsigned count = cl_obs_decode(m.payload, m.length, items);
            // Legacy counters remain visible, but are never mistaken for scan records.
            if (!count && m.length != 16) { status.rejected++; continue; }
            // Leave the legacy sequence untouched until the whole packet fits.
            if (capture && count && !localRowsReady(count)) continue;
            unsigned result = cl_peer_batch(&p, &m);
            if (!result) { status.rejected++; continue; }
            p.last_us = now;
            if (result == 1) {
                status.batches++;
                nodeStats[i].batches++;
                nodeStats[i].observations += count;
                for (unsigned j = 0; j < count; j++) {
                    if (capture) ++tripCounts[i].reports;
                    if (!capture || !advLogNode(items[j], i)) ++status.skipped;
                }
            } else {
                status.duplicates++;
                nodeStats[i].duplicates++;
            }
            cl_msg ack = {};
            ack.type = CL_ACK; ack.session = p.session; ack.ack = m.seq; ack.length = 1;
            ack.payload[0] = 0; // Receipt only, NOT a promise of durable SD storage.
            send(i, ack);
        } else status.rejected++;
    }
    serviceUpdate();
    status.online = 0;
    int64_t now = esp_timer_get_time();
    for (unsigned i = 0; i < peerCount(); i++)
        if (peers[i].last_us && now - peers[i].last_us < 6000000) status.online++;
}
bool advNodesCanScan(uint32_t dwellMs) {
    if (!status.enabled || otaStatus.active) return false;
    uint32_t offset = static_cast<uint32_t>(esp_timer_get_time() / 1000) % CL_EPOCH_MS;
    return cl_master_scan_fits(offset, dwellMs, 75);
}
void advNodesReturnHome() {
    if (status.enabled) esp_wifi_set_channel(CL_HOME, WIFI_SECOND_CHAN_NONE);
}
AdvNodesStatus advNodesStatus() {
    portENTER_CRITICAL(&lock);
    AdvNodesStatus copy = status;
    portEXIT_CRITICAL(&lock);
    return copy;
}
uint8_t advNodeDetails(AdvNodeDetail *details, uint8_t capacity) {
    if (!details || !capacity) return 0;
    uint8_t count = min<uint8_t>(peerCount(), capacity);
    int64_t now = esp_timer_get_time();
    for (uint8_t i = 0; i < count; ++i) {
        int64_t ageUs = peers[i].last_us ? now - peers[i].last_us : -1;
        details[i].node = peerAt(i).node;
        details[i].online = ageUs >= 0 && ageUs < 6000000;
        details[i].rssi = lastRssi[i];
        details[i].ageMs = ageUs >= 0 ? static_cast<uint32_t>(ageUs / 1000) : UINT32_MAX;
        details[i].tripReports = tripCounts[i].reports;
        details[i].tripSaved = tripCounts[i].saved;
        details[i].tripOutcome = tripCounts[i].outcome;
        details[i].receipts=receivedRows[i];
        details[i].queued=delivery[i][CL_QUEUED];
        details[i].duplicates=delivery[i][CL_DUPLICATE];
        details[i].saved=delivery[i][CL_SAVED];
        details[i].nacks=delivery[i][CL_NO_POSITION]+delivery[i][CL_SD_ERROR]+delivery[i][CL_WRITER_FULL]+delivery[i][CL_INACTIVE];
        details[i].batches = nodeStats[i].batches;
        details[i].observations = nodeStats[i].observations;
        details[i].batchDuplicates = nodeStats[i].duplicates;
        const auto &s = snapshots[i];
        details[i].firmware = i < config.count ? s.state : NodeFirmware::Auxiliary;
        details[i].error = s.error;
        details[i].hasHealth = healthKnown[i];
        details[i].hasInfo = s.hasInfo;
        details[i].info = s.info;
        details[i].infoAgeMs = s.hasInfo ? millis() - s.reportedMs : UINT32_MAX;
        details[i].beacons = nodeHealth[i].beacons;
        details[i].queueDrops = nodeHealth[i].queue_drops;
        details[i].sendErrors = nodeHealth[i].send_errors;
        details[i].discarded = nodeHealth[i].discarded;
        details[i].retries = nodeHealth[i].retries;
    }
    return count;
}
// ESP-IDF puts the app descriptor at the start of the first data segment.
// Use byte offsets so the embedded blob need not be aligned.
static constexpr size_t descOffset = sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t);
static constexpr size_t elfOffset = descOffset + offsetof(esp_app_desc_t, app_elf_sha256);
const char *advNodeImageVersion(const uint8_t *image, uint32_t size) {
    if (!image || size < 4096 || size > 0x200000 || image[0] != ESP_IMAGE_HEADER_MAGIC ||
        cl_get32(image + descOffset) != ESP_APP_DESC_MAGIC_WORD ||
        !nonzero(image + elfOffset, 32)) return nullptr;
    esp_image_header_t header;
    memcpy(&header, image, sizeof(header));
    if (header.chip_id != ESP_CHIP_ID_ESP32C5) return nullptr;
    const char *version = reinterpret_cast<const char *>(image + descOffset +
                                                         offsetof(esp_app_desc_t, version));
    return *version && memchr(version, 0, sizeof(esp_app_desc_t::version)) ? version : nullptr;
}
bool advNodesInventoryStart(const uint8_t *image, uint32_t size) {
    if (otaStatus.active || !config.count || !queue || !advNodeImageVersion(image, size) ||
        !advNodesSet(true)) return false;
    updatePhase = UPDATE_IDLE;
    updateImage = nullptr;
    targetElf = image + elfOffset;
    otaStatus = {};
    otaStatus.active = otaStatus.inventory = true;
    otaStatus.total = config.count;
    inventoryStarted = millis();
    for (unsigned i = 0; i < config.count; ++i) {
        snapshots[i] = {};
        snapshots[i].state = NodeFirmware::Checking;
    }
    return true;
}
bool advNodesUpdateStart(const uint8_t *image, uint32_t size, uint8_t node) {
    if (otaStatus.active || !config.count || !queue || !advNodeImageVersion(image, size)) return false;
    uint8_t index = 0;
    if (node) {
        while (index < config.count && config.peers[index].node != node) ++index;
        if (index == config.count || node > CL_NODES) return false;
    }
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    bool ok = mbedtls_sha256_starts(&sha, 0) == 0 &&
              mbedtls_sha256_update(&sha, image, size) == 0 &&
              mbedtls_sha256_finish(&sha, updateHash) == 0;
    mbedtls_sha256_free(&sha);
    if (!ok || !advNodesSet(true)) return false;
    updateImage = image;
    otaStatus = {};
    otaStatus.active = true;
    otaStatus.total = node ? 1 : config.count;
    otaStatus.size = size;
    targetElf = image + elfOffset;
    selectUpdatePeer(index);
    Serial.printf("Node OTA started source=flash size=%lu nodes=%u\n",
                  static_cast<unsigned long>(size), otaStatus.total);
    return true;
}
AdvNodeUpdateStatus advNodesUpdateStatus() {
    AdvNodeUpdateStatus view = otaStatus;
    view.checking = updatePhase == UPDATE_WAIT_NODE;
    view.verifying = updatePhase == UPDATE_VERIFY;
    return view;
}
