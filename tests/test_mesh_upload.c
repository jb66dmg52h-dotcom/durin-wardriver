#include "mesh_upload.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    const char *key = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    char row[512];
    snprintf(row, sizeof(row),
             "\"2026-11-11 18:30:00\",-91.5,7.25,910.525,2,4,%s,REPEATER,"
             "\"Toronto \"\"North\"\"\",43.653000,-79.383000,1,43.65,-79.38,abcd",
             key);
    mesh_wdg_record record;
    assert(mesh_parse_mcl_row(row, &record));
    assert(!strcmp(record.first_seen, "2026-11-11 18:30:00"));
    assert(!strcmp(record.node_id, "0123456789abcdef"));
    assert(!strcmp(record.node_type, "REPEATER"));
    assert(!strcmp(record.name, "Toronto \"North\""));
    assert(record.path_hops == 2 && record.path_length == 4);
    assert(record.latitude > 43.65 && record.longitude < -79.38);

    snprintf(row, sizeof(row),
             "\"2026-11-11 18:30:00\",-70,1,910.525,0,0,%s,CHAT,\"\",43,-79",
             key);
    assert(mesh_parse_mcl_row(row, &record));
    assert(!strcmp(record.node_type, "COMPANION"));
    assert(!strcmp(record.name, record.node_id));

    row[1] = 'u';
    assert(!mesh_parse_mcl_row(row, &record));

    snprintf(row, sizeof(row),
             "\"2026-11-11 18:30:00\",-70,1,910.525,0,0,%s,CHAT,\"", key);
    assert(!mesh_parse_mcl_row(row, &record));
    puts("MeshCore MCL to WDG record parsing: PASS");
}
