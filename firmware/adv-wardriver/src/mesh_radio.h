#pragma once

#include <Arduino.h>
#include <SPI.h>

extern "C" {
#include "../../common/mesh_advert.h"
}

struct MeshRadioPacket {
  uint8_t bytes[255];
  size_t length;
  float rssi;
  float snr;
  float frequencyError;
  bool isAdvert;
  bool wdgEligible;
  mesh_advert advert;
};

struct MeshRadioStatus {
  bool detected;
  bool listening;
  bool logOpen;
  int16_t lastError;
  uint32_t packets;
  uint32_t adverts;
  uint32_t wdgAdverts;
  uint32_t logged;
  uint32_t crcErrors;
  float lastRssi;
  float lastSnr;
  uint32_t lastPacketMs;
  uint32_t messages;
  uint32_t sent;
  uint32_t sendFailures;
  char nodeName[16];
};

struct MeshRadioMessage {
  char text[97];
  char channel[32];
  uint32_t timestamp;
  uint8_t hops;
  uint8_t channelIndex;
  bool outgoing;
};

bool meshRadioBegin(SPIClass &spi);
bool meshRadioPoll(MeshRadioPacket &packet);
bool meshRadioMessagePoll(MeshRadioMessage &message);
uint8_t meshRadioChannelCount();
bool meshRadioChannelName(uint8_t index, char *name, size_t length);
int8_t meshRadioJoinHashtag(const char *name);
bool meshRadioSend(uint8_t channelIndex, const char *text, uint32_t timestamp);
bool meshRadioRepeatCount(uint32_t timestamp, uint8_t &count);
void meshRadioSetUtc(uint32_t timestamp);
bool meshRadioLog(const MeshRadioPacket &packet,
                  const char *firstSeen,
                  bool receiverFix,
                  double receiverLatitude,
                  double receiverLongitude);
void meshRadioFlush(bool force = false);
bool meshRadioCloseLog();
bool meshRadioSuspend();
void meshRadioResume(bool resume);
MeshRadioStatus meshRadioStatus();
const char *meshRadioLogPath();
