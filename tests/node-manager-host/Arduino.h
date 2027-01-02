#pragma once
#if defined(ARDUINO) || defined(ESP_PLATFORM)
#error "The node-manager shims are for host tests only"
#endif
#include <algorithm>
#include <cstdint>
using std::min;
using esp_err_t = int;
constexpr esp_err_t ESP_OK = 0;
using portMUX_TYPE = int;
constexpr int portMUX_INITIALIZER_UNLOCKED = 0;
inline void portENTER_CRITICAL(portMUX_TYPE *) {}
inline void portEXIT_CRITICAL(portMUX_TYPE *) {}
inline struct HostConsole { void printf(const char *, ...) {} } Serial;
inline uint32_t hostMs = 100;
inline uint32_t millis() { return hostMs; }
