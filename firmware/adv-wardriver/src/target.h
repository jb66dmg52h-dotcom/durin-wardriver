#pragma once

// MeshCore compiles generic board helpers even though Durin does not use them.
// These declarations let those unused objects compile without pulling their
// companion-radio board layer or Bluetooth stack into the final firmware.
#include <Arduino.h>
#include <helpers/SensorManager.h>

#define P_LORA_NSS 5

class DurinUnusedTargetRadio {
public:
  void powerOff();
  bool setRxBoostedGainMode(bool enabled);
  void setTxPower(int8_t dbm);
};

extern DurinUnusedTargetRadio radio_driver;
extern SensorManager sensors;
