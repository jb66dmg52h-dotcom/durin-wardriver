#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char first_seen[20];
    char public_key[65];
    char node_id[17];
    char node_type[16];
    char name[33];
    double latitude;
    double longitude;
    float rssi;
    uint8_t path_hops;
    uint8_t path_length;
} mesh_wdg_record;

/* Parses the stable first eleven columns shared by MCL v1 and v2 rows. */
bool mesh_parse_mcl_row(const char *line, mesh_wdg_record *record);

#ifdef __cplusplus
}
#endif
