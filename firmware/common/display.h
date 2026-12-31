#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "ui.h"
#include "gnss.h"
#include "storage.h"
typedef struct {
    ui_state ui;
    uint32_t aps, channel, nodes, configured_nodes, batches, errors, seconds, heap_kb;
    bool keyboard, ap_limit;
    uint8_t node_ids[4];
    bool node_online[4];
    gnss_state gps;
    int64_t now_us;
    storage_status sd;
} display_data;
void display_init(void);
void display_status(const display_data *data);
