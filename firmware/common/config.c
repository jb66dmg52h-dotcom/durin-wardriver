#include "config.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* Phase-0 lab provisioning only. NVS is plaintext unless platform encryption is enabled.
 * Provision through a trusted local USB connection; never use these keys in production. */
static bool nonzero(const uint8_t *p, size_t n) {
    uint8_t v = 0;
    for (size_t i = 0; i < n; i++)
        v |= p[i];
    return v != 0;
}
static bool valid(const app_config *c) {
    if (c->version != 1 || !c->cluster || !nonzero(c->pmk, 16) || !c->count || c->count > 4)
        return false;
#if APP_MASTER
    if (c->node != 0)
        return false;
#else
    if (c->node < 1 || c->node > 4 || c->count != 1)
        return false;
#endif
    for (unsigned i = 0; i < c->count; i++) {
        const peer_config *p = &c->peers[i];
        if (p->node < 1 || p->node > 4 || !nonzero(p->lmk, 16) || !nonzero(p->mac, 6) ||
            (p->mac[0] & 1))
            return false;
#if !APP_MASTER
        if (p->node != c->node)
            return false;
#endif
        for (unsigned j = 0; j < i; j++)
            if (p->node == c->peers[j].node || !memcmp(p->mac, c->peers[j].mac, 6) ||
                !memcmp(p->lmk, c->peers[j].lmk, 16))
                return false;
    }
    return true;
}
bool config_load(app_config *out) {
    nvs_handle_t h;
    size_t n = sizeof(*out);
    if (nvs_open("cluster", NVS_READONLY, &h) != ESP_OK)
        return false;
    esp_err_t e = nvs_get_blob(h, "lab_v1", out, &n);
    nvs_close(h);
    return e == ESP_OK && n == sizeof(*out) && valid(out);
}
bool config_save(const app_config *config) {
    if (!config || !valid(config))
        return false;
    nvs_handle_t h;
    esp_err_t e = nvs_open("cluster", NVS_READWRITE, &h);
    if (e == ESP_OK) {
        e = nvs_set_blob(h, "lab_v1", config, sizeof(*config));
        if (e == ESP_OK)
            e = nvs_commit(h);
        nvs_close(h);
    }
    return e == ESP_OK;
}
static bool hex(const char *s, uint8_t *out, size_t n) {
    if (strlen(s) != n * 2)
        return false;
    for (size_t i = 0; i < n; i++) {
        char b[3] = {s[i * 2], s[i * 2 + 1], 0};
        char *end;
        unsigned long v = strtoul(b, &end, 16);
        if (*end || v > 255 || strspn(b, "0123456789abcdefABCDEF") != 2)
            return false;
        out[i] = (uint8_t)v;
    }
    return true;
}
void config_console(void) {
    app_config c = {.version = 1};
    char line[256];
    puts("LAB SETUP: plaintext NVS. Trusted USB only. Input is not echoed by firmware.");
    puts("Commands: base <cluster-decimal> <node:0=master> <pmk32hex>; peer <node1..4> <mac12hex> "
         "<lmk32hex>; save");
    for (;;) {
        if (!fgets(line, sizeof(line), stdin)) {
            vTaskDelay(pdMS_TO_TICKS(50));
            clearerr(stdin);
            continue;
        }
        char *args[5] = {0};
        unsigned n = 0;
        char *save;
        for (char *t = strtok_r(line, " \r\n", &save); t && n < 5;
             t = strtok_r(NULL, " \r\n", &save))
            args[n++] = t;
        bool ok = false;
        if (n == 4 && !strcmp(args[0], "base")) {
            char *a, *b;
            unsigned long cluster = strtoul(args[1], &a, 10), node = strtoul(args[2], &b, 10);
            if (!*a && !*b && cluster > 0 && cluster <= UINT32_MAX && node <= 4 &&
                hex(args[3], c.pmk, 16)) {
                c.cluster = (uint32_t)cluster;
                c.node = (uint8_t)node;
                ok = true;
            }
        } else if (n == 4 && !strcmp(args[0], "peer") && c.count < 4) {
            char *end;
            unsigned long node = strtoul(args[1], &end, 10);
            peer_config p = {0};
            if (!*end && node >= 1 && node <= 4 && hex(args[2], p.mac, 6) &&
                hex(args[3], p.lmk, 16)) {
                p.node = (uint8_t)node;
                c.peers[c.count++] = p;
                ok = true;
            }
        } else if (n == 1 && !strcmp(args[0], "save") && valid(&c)) {
            if (config_save(&c)) {
                memset(&c, 0, sizeof(c));
                memset(line, 0, sizeof(line));
                puts("SAVED; rebooting");
                esp_restart();
            }
        }
        memset(line, 0, sizeof(line));
        puts(ok ? "OK" : "REJECTED");
    }
}
