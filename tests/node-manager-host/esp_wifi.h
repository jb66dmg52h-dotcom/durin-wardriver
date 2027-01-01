#pragma once
#include "Arduino.h"
constexpr int WIFI_SECOND_CHAN_NONE = 0, WIFI_IF_STA = 0;
inline int esp_wifi_set_channel(int, int) { return ESP_OK; }
