#pragma once
#include "Arduino.h"
struct HostRx { int8_t rssi; };
struct esp_now_recv_info_t { const uint8_t *src_addr; HostRx *rx_ctrl; };
struct esp_now_peer_info_t { uint8_t channel, ifidx, peer_addr[6], lmk[16]; bool encrypt; };
using HostReceive = void (*)(const esp_now_recv_info_t *, const uint8_t *, int);
inline HostReceive hostReceive = nullptr;
inline int esp_now_register_recv_cb(HostReceive cb) { hostReceive = cb; return ESP_OK; }
inline void esp_now_unregister_recv_cb() { hostReceive = nullptr; }
inline int esp_now_init() { return ESP_OK; }
inline void esp_now_deinit() {}
inline int esp_now_set_pmk(const uint8_t *) { return ESP_OK; }
inline int esp_now_add_peer(const esp_now_peer_info_t *) { return ESP_OK; }
int esp_now_send(const uint8_t *, const uint8_t *, size_t);
