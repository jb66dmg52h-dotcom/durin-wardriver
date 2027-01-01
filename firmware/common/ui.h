#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { UI_RUNNING, UI_PAUSED, UI_STOPPED };
enum { UI_PAGE_COUNT = 10 };
typedef struct {
    uint8_t page, state;
    bool cluster;
} ui_state;

/* ADV electrical matrix: seven rows, eight columns, mapped to four physical rows. */
static inline char ui_key(uint8_t event) {
    static const char keys[4][15] = {
        "`1234567890-=\b", "\tqwertyuiop[]\\", "\0\0asdfghjkl;'\r",
        "\0\0\0zxcvbnm,./ "};
    unsigned code = event & 0x7f;
    if (!(event & 0x80) || !code)
        return 0;
    unsigned row = (code - 1) / 10, col = (code - 1) % 10;
    if (row >= 7 || col >= 8)
        return 0;
    return keys[col % 4][row * 2 + col / 4];
}

static inline bool ui_key_is_shift(uint8_t event) {
    return (event & 0x7f) == 7;
}

static inline bool ui_key_is_opt(uint8_t event) {
    return (event & 0x7f) == 8;
}

static inline char ui_key_text(uint8_t event, bool shifted) {
    char key = ui_key(event);
    if (!key || !shifted) return key;
    if (key >= 'a' && key <= 'z') return (char)(key - ('a' - 'A'));
    const char *plain = "`1234567890-=\\[];',./";
    const char *upper = "~!@#$%^&*()_+|{}:\"<>?";
    for (unsigned i = 0; plain[i]; ++i)
        if (key == plain[i]) return upper[i];
    return key;
}

static inline uint32_t ui_saver_timeout_ms(uint8_t option) {
    switch (option) {
        case 1: return 30000;
        case 2: return 60000;
        case 3: return 300000;
        default: return 0;
    }
}

static inline uint8_t ui_menu_move(uint8_t selected, int8_t direction, uint8_t count) {
    if (!count) return 0;
    return (selected + count + (direction < 0 ? -1 : 1)) % count;
}

static inline uint8_t ui_grid_move_3x3(uint8_t selected, char key) {
    selected %= 9;
    if (key == ',') return selected % 3 ? selected - 1 : selected + 2;
    if (key == '/') return selected % 3 < 2 ? selected + 1 : selected - 2;
    if (key == ';') return selected >= 3 ? selected - 3 : selected + 6;
    if (key == '.') return selected < 6 ? selected + 3 : selected - 6;
    return selected;
}

static inline uint8_t ui_grid_move_2x5(uint8_t selected, char key) {
    selected %= 10;
    uint8_t row = selected / 2, column = selected % 2;
    if (key == ',' || key == '/') column = 1 - column;
    else if (key == ';') row = (row + 4) % 5;
    else if (key == '.') row = (row + 1) % 5;
    return row * 2 + column;
}

static inline bool ui_delete_all_requested(char key, bool shift, bool storage_ready) {
    return key == 'd' && shift && storage_ready;
}

static inline uint8_t ui_dashboard_move(uint8_t selected, int8_t direction) {
    return ui_menu_move(selected, direction, 3);
}

static inline uint8_t ui_counter_text_size(uint8_t characters) {
    return characters <= 3 ? 3 : characters <= 6 ? 2 : 1;
}

static inline uint32_t ui_rate_per_minute(uint32_t count, uint32_t elapsed_ms) {
    return elapsed_ms ? (uint32_t)(((uint64_t)count * 60000u) / elapsed_ms) : 0;
}

enum { UI_WARD_NONE, UI_WARD_START, UI_WARD_STOP };

static inline uint8_t ui_menu_ward_action(uint8_t page, bool gps_fix, bool running) {
    if (page != 0) return UI_WARD_NONE;
    if (running) return UI_WARD_STOP;
    return gps_fix ? UI_WARD_START : UI_WARD_NONE;
}

static inline bool ui_go_starts_wardrive(bool gps_fix, bool running) {
    return gps_fix && !running;
}

static inline bool ui_pickup_pose_changed(float bx, float by, float bz,
                                          float x, float y, float z,
                                          float cos_squared) {
    float base_squared = bx * bx + by * by + bz * bz;
    float current_squared = x * x + y * y + z * z;
    if (base_squared < 0.25f || current_squared < 0.25f) return false;
    float dot = bx * x + by * y + bz * z;
    return dot <= 0.0f || dot * dot < cos_squared * base_squared * current_squared;
}

static inline bool ui_pickup_motion_detected(float ax, float ay, float az,
                                             float gx, float gy, float gz,
                                             float accel_min_squared,
                                             float accel_max_squared,
                                             float gyro_squared) {
    float accel = ax * ax + ay * ay + az * az;
    float gyro = gx * gx + gy * gy + gz * gz;
    return accel < accel_min_squared || accel > accel_max_squared || gyro > gyro_squared;
}

static inline bool ui_pickup_wake_active(bool enabled, bool sleeping, bool imu_ready) {
    return enabled && sleeping && imu_ready;
}

static inline char ui_dashboard_action(uint8_t selected) {
    return "pmc"[selected % 3];
}

static inline bool ui_capture_start_allowed(bool busy) {
    return !busy;
}

static inline bool ui_axon_idle_allowed(bool enabled, bool wardrive,
                                        bool nodes, bool busy) {
    return enabled && !wardrive && !nodes && !busy;
}

static inline bool ui_upload_all_action(uint8_t page, char key) {
    return page == 4 && (key == 'u' || key == '\r');
}

enum {
    UI_NODE_KEY_PASS, UI_NODE_ASK_ONE, UI_NODE_ASK_ALL, UI_NODE_INVENTORY,
    UI_NODE_UPDATE_CANCEL, UI_NODE_UPDATE_START
};
static inline uint8_t ui_node_update_key(char key, bool confirming) {
    if (confirming) return key == '\r' ? UI_NODE_UPDATE_START : UI_NODE_UPDATE_CANCEL;
    if (key == 'i') return UI_NODE_INVENTORY;
    if (key == 'u') return UI_NODE_ASK_ONE;
    if (key == 'a') return UI_NODE_ASK_ALL;
    return UI_NODE_KEY_PASS;
}

/* A stale prompt can never authorize a later Enter press, even across millis wrap. */
static inline bool ui_node_confirm_live(uint32_t now, uint32_t opened) {
    return now - opened < 30000u;
}

static inline const char *ui_missing_upload_config(bool has_ssid, bool has_key) {
    if (!has_ssid && !has_key) return "SET WIFI + WDG KEY";
    if (!has_ssid) return "SET WI-FI NAME";
    return has_key ? 0 : "WDG API KEY MISSING";
}

static inline bool ui_node_disconnect_alert(bool wardrive, bool enabled,
                                            uint8_t previous, uint8_t current) {
    return wardrive && enabled && previous > 0 && current == 0;
}

static inline uint8_t ui_battery_percent(uint16_t millivolts,
                                         uint16_t empty_mv,
                                         uint16_t full_mv) {
    if (millivolts <= empty_mv || full_mv <= empty_mv) return 0;
    if (millivolts >= full_mv) return 100;
    return (uint8_t)(((uint32_t)(millivolts - empty_mv) * 100) /
                     (full_mv - empty_mv));
}

static inline void ui_press(ui_state *u, char key, bool provisioned) {
    if (key >= '1' && key <= '8') u->page = key - '1';
    else if (key == '\t' || key == '/' || key == '.') u->page = (u->page + 1) % UI_PAGE_COUNT;
    else if (key == ',' || key == ';') u->page = (u->page + UI_PAGE_COUNT - 1) % UI_PAGE_COUNT;
    else if (key == '`' || key == '\b') u->page = 0;
    else if (key == 'p' || key == ' ' || (key == '\r' && u->page == 0))
        u->state = u->state == UI_RUNNING ? UI_PAUSED : UI_RUNNING;
    else if (key == 's') u->state = UI_STOPPED;
    else if (key == 'r') u->state = UI_RUNNING;
    else if (key == 'c' && provisioned)
        u->cluster = !u->cluster;
}
