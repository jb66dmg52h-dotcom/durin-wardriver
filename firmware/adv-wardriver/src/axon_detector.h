#pragma once

#include <stdint.h>

enum AxonEvidence : uint8_t {
  AXON_EVIDENCE_NONE = 0,
  AXON_EVIDENCE_OUI = 1,
  AXON_EVIDENCE_COMPANY = 2,
  AXON_EVIDENCE_SERVICE = 4,
};

constexpr bool axonHexEqual(char actual, char expected) {
  return actual == expected ||
         (expected >= 'A' && expected <= 'F' && actual == expected + ('a' - 'A'));
}

constexpr bool axonOui(const char *mac) {
  return mac &&
         axonHexEqual(mac[0], '0') && axonHexEqual(mac[1], '0') && mac[2] == ':' &&
         axonHexEqual(mac[3], '2') && axonHexEqual(mac[4], '5') && mac[5] == ':' &&
         axonHexEqual(mac[6], 'D') && axonHexEqual(mac[7], 'F');
}

constexpr bool axonService(uint16_t uuid) {
  return uuid == 0xFC81 || uuid == 0xFE6B || uuid == 0xFE6C;
}

constexpr uint8_t axonEvidenceCount(uint8_t evidence) {
  return static_cast<uint8_t>((evidence & AXON_EVIDENCE_OUI ? 1 : 0) +
                              (evidence & AXON_EVIDENCE_COMPANY ? 1 : 0) +
                              (evidence & AXON_EVIDENCE_SERVICE ? 1 : 0));
}

static_assert(axonOui("00:25:DF:12:34:56"), "Axon OUI must match");
static_assert(axonOui("00:25:df:12:34:56"), "Axon OUI match is case-insensitive");
static_assert(!axonOui("02:25:DF:12:34:56"), "Random addresses must not get OUI evidence");
static_assert(axonService(0xFC81) && axonService(0xFE6B) && axonService(0xFE6C),
              "Known Axon services must match");
static_assert(!axonService(0x180F), "Unrelated BLE services must not match");
