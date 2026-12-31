#pragma once
#include "cluster.h"
#include <stdbool.h>
#include <stdint.h>
typedef struct {
    uint8_t mac[6], lmk[16], node;
} peer_config;
typedef struct {
    uint32_t version, cluster;
    uint8_t pmk[16], node, count;
    peer_config peers[CL_NODES];
} app_config;
bool config_load(app_config *out);
bool config_save(const app_config *config);
void config_console(void);
