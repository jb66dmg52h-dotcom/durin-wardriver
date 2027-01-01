#include "mesh_radio.h"

#include <Preferences.h>
#include <RadioLib.h>
#include <SD.h>
#include <Wire.h>
#include <esp_system.h>
#include <helpers/ArduinoHelpers.h>
#include <helpers/BaseChatMesh.h>
#include <helpers/SimpleMeshTables.h>
#include <helpers/StaticPoolPacketManager.h>

#include "config.h"
#include "trip_session.h"

namespace {

constexpr uint8_t IO_EXPANDER_ADDRESS = 0x43;
constexpr uint8_t IO_EXPANDER_ID = 0x01;
constexpr uint8_t IO_EXPANDER_DIRECTION = 0x03;
constexpr uint8_t IO_EXPANDER_OUTPUT = 0x05;
constexpr uint8_t IO_EXPANDER_HIGH_IMPEDANCE = 0x07;
constexpr uint8_t ANTENNA_SWITCH_MASK = 0x01;
constexpr uint32_t MESH_LOG_FLUSH_MS = 1000;
constexpr uint8_t MESH_LOG_FLUSH_ROWS = 8;
constexpr char PUBLIC_GROUP_PSK[] = "izOH6cXN6mrJ5e26oRXNcg==";
constexpr uint32_t FALLBACK_EPOCH = 1767225600UL;  // 2026-01-01 UTC; GNSS corrects it.

enum RadioState : uint8_t { RADIO_IDLE, RADIO_RX, RADIO_TX, RADIO_SUSPENDED };

Module *radioModule = nullptr;
SX1262 *radio = nullptr;
volatile bool radioIrq = false;
RadioState radioState = RADIO_IDLE;
bool radioSuspended = false;
MeshRadioStatus status = {};
MeshRadioPacket pendingRaw = {};
bool pendingRawReady = false;
MeshRadioMessage messageQueue[4] = {};
uint8_t messageRead = 0;
uint8_t messageCount = 0;
uint8_t echoHash[MAX_HASH_SIZE] = {};
uint32_t echoTimestamp = 0;
uint8_t echoRepeats = 0;
bool echoWaitTx = false;
bool echoHashReady = false;
File meshLog;
String meshPath;
uint8_t pendingRows = 0;
uint32_t lastFlushMs = 0;

void IRAM_ATTR onRadioIrq() {
  radioIrq = true;
}

bool readIoRegister(uint8_t reg, uint8_t &value) {
  Wire.beginTransmission(IO_EXPANDER_ADDRESS);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom(IO_EXPANDER_ADDRESS, (uint8_t)1) != 1) return false;
  value = Wire.read();
  return true;
}

bool writeIoRegister(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(IO_EXPANDER_ADDRESS);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

bool updateIoRegister(uint8_t reg, uint8_t setMask, uint8_t clearMask) {
  uint8_t value = 0;
  return readIoRegister(reg, value) && writeIoRegister(reg, (value | setMask) & (uint8_t)~clearMask);
}

bool enableAntennaSwitch() {
  uint8_t id = 0;
  if (!readIoRegister(IO_EXPANDER_ID, id) || id == 0) return false;
  return updateIoRegister(IO_EXPANDER_DIRECTION, ANTENNA_SWITCH_MASK, 0) &&
         updateIoRegister(IO_EXPANDER_HIGH_IMPEDANCE, 0, ANTENNA_SWITCH_MASK) &&
         updateIoRegister(IO_EXPANDER_OUTPUT, ANTENNA_SWITCH_MASK, 0);
}

const char *roleName(uint8_t role) {
  switch (role) {
    case 1: return "COMPANION";
    case 2: return "REPEATER";
    case 3: return "ROOM_SERVER";
    case 4: return "SENSOR";
    default: return "UNKNOWN";
  }
}

void queueMessage(const char *text, const char *channel, uint8_t channelIndex,
                  uint32_t timestamp, uint8_t hops, bool outgoing) {
  uint8_t slot = (messageRead + messageCount) % 4;
  if (messageCount == 4) {
    messageRead = (messageRead + 1) % 4;
    slot = (messageRead + messageCount - 1) % 4;
  } else {
    ++messageCount;
  }
  MeshRadioMessage &message = messageQueue[slot];
  memset(&message, 0, sizeof(message));
  size_t out = 0;
  while (text && *text && out < sizeof(message.text) - 1) {
    uint8_t c = static_cast<uint8_t>(*text++);
    message.text[out++] = (c >= 0x20 && c <= 0x7e) ? static_cast<char>(c) : '?';
  }
  if (channel) StrHelper::strncpy(message.channel, channel, sizeof(message.channel));
  message.timestamp = timestamp;
  message.hops = hops;
  message.channelIndex = channelIndex;
  message.outgoing = outgoing;
}

void noteEchoPacketIn(const uint8_t *bytes, int length) {
  if (!echoHashReady) return;
  mesh::Packet packet;
  if (!packet.readFrom(bytes, length) || packet.getPayloadType() != PAYLOAD_TYPE_GRP_TXT ||
      !packet.isRouteFlood() || packet.getPathHashCount() == 0) return;
  uint8_t hash[MAX_HASH_SIZE];
  packet.calculatePacketHash(hash);
  if (memcmp(hash, echoHash, sizeof(hash)) == 0 && echoRepeats < 99) ++echoRepeats;
}

void noteEchoPacketOut(const uint8_t *bytes, int length) {
  if (!echoWaitTx) return;
  mesh::Packet packet;
  if (!packet.readFrom(bytes, length) || packet.getPayloadType() != PAYLOAD_TYPE_GRP_TXT) return;
  packet.calculatePacketHash(echoHash);
  echoWaitTx = false;
  echoHashReady = true;
}

class DurinClock : public mesh::RTCClock {
  uint32_t base_ = FALLBACK_EPOCH;
  uint32_t setAt_ = 0;
public:
  uint32_t getCurrentTime() override { return base_ + (millis() - setAt_) / 1000UL; }
  void setCurrentTime(uint32_t timestamp) override {
    if (timestamp < 1700000000UL) return;
    base_ = timestamp;
    setAt_ = millis();
  }
};

class DurinRng : public mesh::RNG {
public:
  void random(uint8_t *dest, size_t size) override {
    while (size) {
      uint32_t value = esp_random();
      size_t chunk = size < sizeof(value) ? size : sizeof(value);
      memcpy(dest, &value, chunk);
      dest += chunk;
      size -= chunk;
    }
  }
};

class DurinRadio : public mesh::Radio {
  void startReceive() {
    if (!radio || radioSuspended) return;
    radioIrq = false;
    int16_t result = radio->startReceive();
    status.lastError = result;
    status.listening = result == RADIOLIB_ERR_NONE;
    radioState = status.listening ? RADIO_RX : RADIO_IDLE;
  }

public:
  void begin() override {
    radio->setPacketReceivedAction(onRadioIrq);
    startReceive();
  }

  int recvRaw(uint8_t *bytes, int size) override {
    if (radioSuspended || radioState == RADIO_TX) return 0;
    if (!radioIrq) {
      if (radioState != RADIO_RX) startReceive();
      return 0;
    }
    radioIrq = false;
    radioState = RADIO_IDLE;
    status.listening = false;
    int length = radio->getPacketLength();
    if (length <= 0 || length > size) {
      ++status.crcErrors;
      status.lastError = RADIOLIB_ERR_PACKET_TOO_LONG;
      startReceive();
      return 0;
    }
    int16_t result = radio->readData(bytes, length);
    float rssi = radio->getRSSI();
    float snr = radio->getSNR();
    float frequencyError = radio->getFrequencyError();
    startReceive();
    if (result != RADIOLIB_ERR_NONE) {
      status.lastError = result;
      if (result == RADIOLIB_ERR_CRC_MISMATCH) ++status.crcErrors;
      return 0;
    }

    status.lastError = RADIOLIB_ERR_NONE;
    status.lastRssi = rssi;
    status.lastSnr = snr;
    status.lastPacketMs = millis();
    ++status.packets;
    noteEchoPacketIn(bytes, length);
    pendingRaw = {};
    memcpy(pendingRaw.bytes, bytes, length);
    pendingRaw.length = length;
    pendingRaw.rssi = rssi;
    pendingRaw.snr = snr;
    pendingRaw.frequencyError = frequencyError;
    pendingRaw.isAdvert = mesh_decode_advert(bytes, length, &pendingRaw.advert);
    pendingRaw.wdgEligible = pendingRaw.isAdvert && mesh_advert_wdg_eligible(&pendingRaw.advert);
    if (pendingRaw.isAdvert) ++status.adverts;
    if (pendingRaw.wdgEligible) ++status.wdgAdverts;
    pendingRawReady = true;
    return length;
  }

  uint32_t getEstAirtimeFor(int length) override { return radio->getTimeOnAir(length) / 1000UL; }

  float packetScore(float snr, int length) override {
    float snrScore = (snr + 7.5f) / 10.0f;
    if (snrScore < 0.0f) snrScore = 0.0f;
    if (snrScore > 1.0f) snrScore = 1.0f;
    return snrScore * (1.0f - length / 256.0f);
  }

  bool startSendRaw(const uint8_t *bytes, int length) override {
    if (!radio || radioSuspended) return false;
    radioIrq = false;
    status.listening = false;
    int16_t result = radio->startTransmit(bytes, length);
    status.lastError = result;
    if (result != RADIOLIB_ERR_NONE) {
      ++status.sendFailures;
      radioState = RADIO_IDLE;
      startReceive();
      return false;
    }
    noteEchoPacketOut(bytes, length);
    radioState = RADIO_TX;
    return true;
  }

  bool isSendComplete() override {
    if (radioState != RADIO_TX || !radioIrq) return false;
    radioIrq = false;
    radioState = RADIO_IDLE;
    ++status.sent;
    return true;
  }

  void onSendFinished() override {
    radio->finishTransmit();
    startReceive();
  }

  bool isInRecvMode() const override { return radioState == RADIO_RX; }
  bool isReceiving() override { return false; }
  float getLastRSSI() const override { return status.lastRssi; }
  float getLastSNR() const override { return status.lastSnr; }

  void suspend() {
    if (radio) radio->standby();
    radioSuspended = true;
    radioIrq = false;
    radioState = RADIO_SUSPENDED;
    status.listening = false;
  }

  void resume() {
    radioSuspended = false;
    radioState = RADIO_IDLE;
    startReceive();
  }
};

ArduinoMillis meshMillis;
DurinClock meshClock;
DurinRng meshRng;
SimpleMeshTables meshTables;
StaticPoolPacketManager packetManager(12);
DurinRadio radioDriver;

class DurinMesh : public BaseChatMesh {
  struct SavedHashtags {
    uint8_t version;
    char names[MAX_GROUP_CHANNELS - 1][32];
  };

  static bool normalizeHashtag(const char *input, char *output, size_t length) {
    if (!input || input[0] != '#' || !input[1] || length < 3) return false;
    size_t out = 0;
    while (input[out] && out < length - 1) {
      uint8_t c = static_cast<uint8_t>(input[out]);
      if (c < 0x20 || c > 0x7e) return false;
      output[out] = (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : static_cast<char>(c);
      ++out;
    }
    if (input[out]) return false;
    output[out] = 0;
    return out >= 2;
  }

  bool makeHashtagChannel(const char *name, ChannelDetails &channel) {
    char normalized[sizeof(channel.name)];
    if (!normalizeHashtag(name, normalized, sizeof(normalized))) return false;
    memset(&channel, 0, sizeof(channel));
    mesh::Utils::sha256(channel.channel.secret, 16,
                        reinterpret_cast<const uint8_t *>(normalized), strlen(normalized));
    StrHelper::strncpy(channel.name, normalized, sizeof(channel.name));
    return true;
  }

  void loadHashtags() {
    Preferences prefs;
    SavedHashtags saved = {};
    if (!prefs.begin("durinmesh", true)) return;
    size_t length = prefs.getBytes("hashtags", &saved, sizeof(saved));
    prefs.end();
    if (length != sizeof(saved) || saved.version != 1) return;
    for (uint8_t i = 1; i < MAX_GROUP_CHANNELS; ++i) {
      ChannelDetails channel = {};
      if (makeHashtagChannel(saved.names[i - 1], channel)) setChannel(i, channel);
    }
  }

  void saveHashtags() {
    SavedHashtags saved = {};
    saved.version = 1;
    for (uint8_t i = 1; i < MAX_GROUP_CHANNELS; ++i) {
      ChannelDetails channel = {};
      if (getChannel(i, channel) && channel.name[0]) {
        StrHelper::strncpy(saved.names[i - 1], channel.name, sizeof(saved.names[i - 1]));
      }
    }
    Preferences prefs;
    if (prefs.begin("durinmesh", false)) {
      prefs.putBytes("hashtags", &saved, sizeof(saved));
      prefs.end();
    }
  }

  bool loadIdentity() {
    Preferences prefs;
    bool storeReady = prefs.begin("durinmesh", false);
    uint8_t bytes[PRV_KEY_SIZE + PUB_KEY_SIZE];
    size_t length = storeReady ? prefs.getBytes("identity", bytes, sizeof(bytes)) : 0;
    bool loaded = length == sizeof(bytes);
    if (loaded) self_id.readFrom(bytes, length);
    if (!loaded || self_id.pub_key[0] == 0x00 || self_id.pub_key[0] == 0xff) {
      self_id = mesh::LocalIdentity(&meshRng);
      length = self_id.writeTo(bytes, sizeof(bytes));
      loaded = !storeReady || prefs.putBytes("identity", bytes, length) == length;
    }
    if (storeReady) prefs.end();
    StrHelper::strncpy(status.nodeName, "Toast.M5", sizeof(status.nodeName));
    return loaded;
  }

protected:
  float getAirtimeBudgetFactor() const override { return 19.0f; }
  int calcRxDelay(float, uint32_t) const override { return 0; }
  bool allowPacketForward(const mesh::Packet *) override { return false; }
  bool isAutoAddEnabled() const override { return false; }
  void sendFloodScoped(const ContactInfo &, mesh::Packet *packet, uint32_t delay = 0) override {
    sendFlood(packet, delay, 3);
  }
  void sendFloodScoped(const mesh::GroupChannel &, mesh::Packet *packet, uint32_t delay = 0) override {
    sendFlood(packet, delay, 3);
  }
  void onDiscoveredContact(ContactInfo &, bool, uint8_t, const uint8_t *) override {}
  ContactInfo *processAck(const uint8_t *) override { return nullptr; }
  void onContactPathUpdated(const ContactInfo &) override {}
  void onMessageRecv(const ContactInfo &, mesh::Packet *, uint32_t, const char *) override {}
  void onCommandDataRecv(const ContactInfo &, mesh::Packet *, uint32_t, const char *) override {}
  void onCLICommandRecv(const ContactInfo &, mesh::Packet *, uint32_t, const char *, char *) override {}
  void onSignedMessageRecv(const ContactInfo &, mesh::Packet *, uint32_t, const uint8_t *, const char *) override {}
  uint32_t calcFloodTimeoutMillisFor(uint32_t airtime) const override { return 500 + 16 * airtime; }
  uint32_t calcDirectTimeoutMillisFor(uint32_t airtime, uint8_t pathLength) const override {
    return 500 + (airtime * 6 + 250) * ((pathLength & 63) + 1);
  }
  void onSendTimeout() override { ++status.sendFailures; }
  void onChannelMessageRecv(const mesh::GroupChannel &group, mesh::Packet *packet,
                            uint32_t timestamp, const char *text) override {
    ++status.messages;
    int index = findChannelIdx(group);
    ChannelDetails channel = {};
    const char *name = (index >= 0 && getChannel(index, channel) && channel.name[0])
                         ? channel.name : "?";
    queueMessage(text, name, index >= 0 ? index : 0xff, timestamp, packet->path_len & 63, false);
  }
  uint8_t onContactRequest(const ContactInfo &, uint32_t, const uint8_t *, uint8_t, uint8_t *) override { return 0; }
  void onContactResponse(const ContactInfo &, const uint8_t *, uint8_t) override {}

public:
  DurinMesh() : BaseChatMesh(radioDriver, meshMillis, meshRng, meshClock, packetManager, meshTables) {}

  bool start() {
    loadIdentity();
    ChannelDetails *publicChannel = addChannel("Public", PUBLIC_GROUP_PSK);
    loadHashtags();
    BaseChatMesh::begin();
    return publicChannel != nullptr;
  }

  uint8_t channelCount() {
    uint8_t count = 0;
    ChannelDetails channel = {};
    for (uint8_t i = 0; i < MAX_GROUP_CHANNELS; ++i) {
      if (getChannel(i, channel) && channel.name[0]) ++count;
    }
    return count;
  }

  bool channelName(uint8_t index, char *name, size_t length) {
    ChannelDetails channel = {};
    if (!name || !length || !getChannel(index, channel) || !channel.name[0]) return false;
    StrHelper::strncpy(name, channel.name, length);
    return true;
  }

  int8_t joinHashtag(const char *name) {
    ChannelDetails candidate = {};
    if (!makeHashtagChannel(name, candidate)) return -1;
    int8_t freeIndex = -1;
    for (uint8_t i = 1; i < MAX_GROUP_CHANNELS; ++i) {
      ChannelDetails channel = {};
      if (!getChannel(i, channel)) continue;
      if (!channel.name[0] && freeIndex < 0) freeIndex = i;
      if (channel.name[0] && memcmp(channel.channel.secret, candidate.channel.secret, 16) == 0) return i;
    }
    if (freeIndex < 0 || !setChannel(freeIndex, candidate)) return -1;
    saveHashtags();
    return freeIndex;
  }

  bool send(uint8_t channelIndex, const char *text, uint32_t timestamp) {
    ChannelDetails channel = {};
    if (!text || !text[0] || !getChannel(channelIndex, channel) || !channel.name[0]) return false;
    if (timestamp >= 1700000000UL) meshClock.setCurrentTime(timestamp);
    uint32_t now = meshClock.getCurrentTime();
    echoTimestamp = now;
    echoRepeats = 0;
    echoWaitTx = true;
    echoHashReady = false;
    bool queued = sendGroupMessage(now, channel.channel, status.nodeName, text, strlen(text));
    if (queued) {
      char echo[sizeof(MeshRadioMessage::text)];
      snprintf(echo, sizeof(echo), "%s: %s", status.nodeName, text);
      queueMessage(echo, channel.name, channelIndex, now, 0, true);
    } else {
      echoWaitTx = false;
      ++status.sendFailures;
    }
    return queued;
  }
};

DurinMesh meshEngine;

void appendHex(String &text, const uint8_t *bytes, size_t length) {
  static const char hex[] = "0123456789abcdef";
  for (size_t i = 0; i < length; ++i) {
    text += hex[bytes[i] >> 4];
    text += hex[bytes[i] & 0x0f];
  }
}

void appendCsv(String &text, const char *value) {
  text += '"';
  if (value) {
    while (*value) {
      unsigned char c = static_cast<unsigned char>(*value++);
      if (c == '"') text += "\"\"";
      else if (c >= 0x20 && c != 0x7f) text += static_cast<char>(c);
    }
  }
  text += '"';
}

size_t expectedMeshBytes = 0;

bool openMeshLog() {
  if (meshLog) return true;
  if (!SD.exists("/wardrive") && !SD.mkdir("/wardrive")) return false;
  for (uint16_t i = 0; i < 1000; ++i) {
    char candidate[28];
    snprintf(candidate, sizeof(candidate), "/wardrive/MESH_%03u.MCL", i);
    if (SD.exists(candidate)) continue;
    meshLog = SD.open(candidate, FILE_WRITE);
    if (!meshLog) return false;
    meshPath = candidate;
    static constexpr char header[] =
        "CardputerADV-MeshCore-2\r\n"
        "FirstSeen,RSSI,SNR,FrequencyMHz,PathHops,PathBytes,PublicKey,NodeType,Name,"
        "NodeLatitude,NodeLongitude,WDGEligible,ReceiverLatitude,ReceiverLongitude,RawPacket\r\n";
    expectedMeshBytes = sizeof(header) - 1;
    bool ok = meshLog.print(header) == expectedMeshBytes;
    meshLog.flush();
    status.logOpen = ok;
    pendingRows = 0;
    lastFlushMs = millis();
    if (!ok) {
      meshLog.close();
      status.logOpen = false;
    }
    return ok;
  }
  return false;
}

}  // namespace

bool meshRadioBegin(SPIClass &spi) {
  if (status.detected) return status.listening;
  pinMode(PIN_LORA_CS, OUTPUT);
  pinMode(PIN_SD_CS, OUTPUT);
  digitalWrite(PIN_LORA_CS, HIGH);
  digitalWrite(PIN_SD_CS, HIGH);
  if (!enableAntennaSwitch()) {
    status.lastError = -1000;
    Serial.println("MeshCore radio unavailable: Cap LoRa-1262 antenna switch not found");
    return false;
  }

  radioModule = new Module(PIN_LORA_CS, PIN_LORA_IRQ, PIN_LORA_RST, PIN_LORA_BUSY,
                           spi, SPISettings(LORA_SPI_FREQUENCY_HZ, MSBFIRST, SPI_MODE0));
  radio = new SX1262(radioModule);
  int16_t result = radio->begin(MESHCORE_FREQUENCY_MHZ, MESHCORE_BANDWIDTH_KHZ,
                                MESHCORE_SPREADING_FACTOR, MESHCORE_CODING_RATE,
                                RADIOLIB_SX126X_SYNC_WORD_PRIVATE, MESHCORE_TX_POWER_DBM,
                                MESHCORE_PREAMBLE_SYMBOLS, LORA_TCXO_VOLTAGE, true);
  if (result == RADIOLIB_ERR_NONE) result = radio->setCRC(1);
  if (result == RADIOLIB_ERR_NONE) result = radio->setCurrentLimit(140.0f);
  if (result == RADIOLIB_ERR_NONE) result = radio->setRxBoostedGainMode(true);
  if (result == RADIOLIB_ERR_NONE) result = radio->setDio2AsRfSwitch(true);
  status.lastError = result;
  if (result != RADIOLIB_ERR_NONE) {
    Serial.printf("MeshCore radio init failed error=%d\n", result);
    delete radio;
    delete radioModule;
    radio = nullptr;
    radioModule = nullptr;
    return false;
  }
  status.detected = true;
  bool protocolReady = meshEngine.start();
  Serial.printf("MeshCore radio=%s protocol=%s node=%s freq=%.3f bw=%.1f sf=%u cr=4/%u tx=%ddBm\n",
                status.listening ? "listening" : "failed", protocolReady ? "ready" : "failed",
                status.nodeName, MESHCORE_FREQUENCY_MHZ, MESHCORE_BANDWIDTH_KHZ,
                MESHCORE_SPREADING_FACTOR, MESHCORE_CODING_RATE, MESHCORE_TX_POWER_DBM);
  return status.listening && protocolReady;
}

bool meshRadioPoll(MeshRadioPacket &packet) {
  if (!status.detected || radioSuspended) return false;
  meshClock.tick();
  meshEngine.loop();
  if (!pendingRawReady) return false;
  packet = pendingRaw;
  pendingRawReady = false;
  return true;
}

bool meshRadioMessagePoll(MeshRadioMessage &message) {
  if (!messageCount) return false;
  message = messageQueue[messageRead];
  messageRead = (messageRead + 1) % 4;
  --messageCount;
  return true;
}

uint8_t meshRadioChannelCount() {
  return meshEngine.channelCount();
}

bool meshRadioChannelName(uint8_t index, char *name, size_t length) {
  return meshEngine.channelName(index, name, length);
}

int8_t meshRadioJoinHashtag(const char *name) {
  return status.detected ? meshEngine.joinHashtag(name) : -1;
}

bool meshRadioSend(uint8_t channelIndex, const char *text, uint32_t timestamp) {
  return status.detected && !radioSuspended && meshEngine.send(channelIndex, text, timestamp);
}

bool meshRadioRepeatCount(uint32_t timestamp, uint8_t &count) {
  if (!echoTimestamp || timestamp != echoTimestamp) return false;
  count = echoRepeats;
  return true;
}

void meshRadioSetUtc(uint32_t timestamp) {
  meshClock.setCurrentTime(timestamp);
}

bool meshRadioLog(const MeshRadioPacket &packet, const char *firstSeen, bool receiverFix,
                  double receiverLatitude, double receiverLongitude) {
  if (!packet.isAdvert || !openMeshLog()) return false;
  String row;
  row.reserve(800);
  appendCsv(row, firstSeen);
  row += ','; row += String(packet.rssi, 1);
  row += ','; row += String(packet.snr, 2);
  row += ','; row += String(MESHCORE_FREQUENCY_MHZ, 3);
  row += ','; row += String(packet.advert.path_hops);
  row += ','; row += String(packet.advert.path_bytes);
  row += ','; appendHex(row, packet.advert.public_key, sizeof(packet.advert.public_key));
  row += ','; row += roleName(packet.advert.role);
  row += ','; appendCsv(row, packet.advert.name);
  row += ',';
  if (packet.advert.has_location) row += String(packet.advert.latitude_e6 / 1000000.0, 6);
  row += ',';
  if (packet.advert.has_location) row += String(packet.advert.longitude_e6 / 1000000.0, 6);
  row += ','; row += packet.wdgEligible ? '1' : '0';
  row += ',';
  if (receiverFix) row += String(receiverLatitude, 7);
  row += ',';
  if (receiverFix) row += String(receiverLongitude, 7);
  row += ','; appendHex(row, packet.bytes, packet.length);
  row += "\r\n";
  size_t written = meshLog.print(row);
  if (written != row.length()) {
    status.lastError = -1001;
    return false;
  }
  expectedMeshBytes += written;
  ++status.logged;
  ++pendingRows;
  meshRadioFlush(false);
  return true;
}

void meshRadioFlush(bool force) {
  if (!meshLog || pendingRows == 0) return;
  uint32_t now = millis();
  if (!force && pendingRows < MESH_LOG_FLUSH_ROWS && now - lastFlushMs < MESH_LOG_FLUSH_MS) return;
  meshLog.flush();
  pendingRows = 0;
  lastFlushMs = now;
}

bool meshRadioCloseLog() {
  if (!meshLog) return true;
  meshRadioFlush(true);
  meshLog.close();
  status.logOpen = false;
  Serial.printf("MeshCore log closed path=%s rows=%lu\n", meshPath.c_str(), static_cast<unsigned long>(status.logged));
  return triplog::closedLogMatches(SD, meshPath.c_str(), expectedMeshBytes);
}

bool meshRadioSuspend() {
  bool resume = status.detected && !radioSuspended;
  if (status.detected) radioDriver.suspend();
  return resume;
}

void meshRadioResume(bool resume) {
  if (resume && status.detected) radioDriver.resume();
}

MeshRadioStatus meshRadioStatus() {
  status.logOpen = static_cast<bool>(meshLog);
  return status;
}

const char *meshRadioLogPath() {
  return meshPath.c_str();
}
