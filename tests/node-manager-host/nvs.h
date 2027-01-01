#pragma once
#include "Arduino.h"
using nvs_handle_t = int;
constexpr int NVS_READONLY = 0, NVS_READWRITE = 1, ESP_ERR_NVS_NOT_FOUND = 2;
inline int nvs_open(const char *, int mode, int *h) { *h = mode; return ESP_OK; }
inline int nvs_get_u64(int, const char *, uint64_t *) { return ESP_ERR_NVS_NOT_FOUND; }
inline int nvs_set_u64(int, const char *, uint64_t) { return ESP_OK; }
inline int nvs_set_blob(int, const char *, const void *, size_t) { return -1; }
inline int nvs_commit(int) { return ESP_OK; }
inline void nvs_close(int) {}
int nvs_get_blob(int, const char *, void *, size_t *);
