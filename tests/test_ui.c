#include "ui.h"
#include "node_auto.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void) {
    /* Known physical keys: upper-right Enter and the ADV's P, C, Fn and arrows. */
    assert(ui_key(0x80 | 52) == 'p');
    assert(ui_key(0x80 | 28) == 'c');
    assert(ui_key(0x80 | 67) == '\r');
    assert(ui_key(0x80 | 3) == 0);
    assert(ui_key(0x80 | 58) == '.');
    assert(ui_key(0x80 | 54) == ',');
    assert(ui_key(0x80 | 64) == '/');
    assert(ui_key(0x80 | 57) == ';');
    assert(ui_key_is_shift(0x80 | 7));
    assert(ui_key_is_shift(7));
    assert(ui_key_is_opt(0x80 | 8));
    assert(ui_key_is_opt(8));
    assert(!ui_key_is_opt(0x80 | 7));
    assert(ui_key_text(0x80 | 52, true) == 'P');
    assert(ui_key_text(0x80 | 64, true) == '?');
    assert(ui_key_text(0x80 | 52, false) == 'p');
    assert(ui_saver_timeout_ms(0) == 0);
    assert(ui_saver_timeout_ms(1) == 30000);
    assert(ui_saver_timeout_ms(3) == 300000);
    unsigned printable = 0;
    for (unsigned raw = 0; raw < 128; raw++) {
        assert(ui_key(raw) == 0); /* Releases cannot trigger actions. */
        if (ui_key(raw | 0x80)) printable++;
    }
    assert(printable == 51); /* 56 keys minus five modifiers. */
    uint8_t selected = 0;
    selected = ui_dashboard_move(selected, -1);
    assert(selected == 2 && ui_dashboard_action(selected) == 'c');
    selected = ui_dashboard_move(selected, 1);
    assert(selected == 0 && ui_dashboard_action(selected) == 'p');
    selected = ui_dashboard_move(selected, 1);
    assert(selected == 1 && ui_dashboard_action(selected) == 'm');
    assert(ui_counter_text_size(3) == 3);
    assert(ui_counter_text_size(4) == 2);
    assert(ui_counter_text_size(6) == 2);
    assert(ui_counter_text_size(7) == 1);
    assert(ui_counter_text_size(10) == 1);
    assert(ui_rate_per_minute(0, 0) == 0);
    assert(ui_rate_per_minute(120, 60000) == 120);
    assert(ui_rate_per_minute(30, 30000) == 60);
    assert(ui_menu_ward_action(0, true, false) == UI_WARD_START);
    assert(ui_menu_ward_action(0, false, false) == UI_WARD_NONE);
    assert(ui_menu_ward_action(0, true, true) == UI_WARD_STOP);
    assert(ui_menu_ward_action(1, true, false) == UI_WARD_NONE);
    assert(ui_go_starts_wardrive(true, false));
    assert(!ui_go_starts_wardrive(false, false));
    assert(!ui_go_starts_wardrive(true, true));
    assert(!ui_pickup_pose_changed(0, 0, 1, 0, 0, 1, 0.70f));
    assert(!ui_pickup_pose_changed(0, 0, 1, 0.342f, 0, 0.940f, 0.70f));
    assert(ui_pickup_pose_changed(0, 0, 1, 0.707f, 0, 0.707f, 0.70f));
    assert(!ui_pickup_motion_detected(0, 0, 1, 0, 0, 0, 0.64f, 1.44f, 2500));
    assert(ui_pickup_motion_detected(0, 0, 1.3f, 0, 0, 0, 0.64f, 1.44f, 2500));
    assert(ui_pickup_motion_detected(0, 0, 1, 0, 0, 60, 0.64f, 1.44f, 2500));
    assert(ui_pickup_wake_active(true, true, true));
    assert(!ui_pickup_wake_active(false, true, true));
    assert(!ui_pickup_wake_active(true, false, true));
    assert(!ui_pickup_wake_active(true, true, false));
    assert(ui_menu_move(0, -1, 9) == 8);
    assert(ui_menu_move(8, 1, 9) == 0);
    assert(ui_menu_move(4, 1, 0) == 0);
    assert(ui_grid_move_3x3(4, ',') == 3);
    assert(ui_grid_move_3x3(4, '/') == 5);
    assert(ui_grid_move_3x3(4, ';') == 1);
    assert(ui_grid_move_3x3(4, '.') == 7);
    assert(ui_grid_move_3x3(0, ',') == 2);
    assert(ui_grid_move_3x3(0, ';') == 6);
    assert(ui_grid_move_2x5(0, ',') == 1);
    assert(ui_grid_move_2x5(1, '/') == 0);
    assert(ui_grid_move_2x5(0, ';') == 8);
    assert(ui_grid_move_2x5(8, '.') == 0);
    assert(ui_delete_all_requested('d', true, true));
    assert(!ui_delete_all_requested('d', false, true));
    assert(!ui_delete_all_requested('d', true, false));
    assert(!ui_capture_start_allowed(true));
    assert(ui_capture_start_allowed(false));
    assert(ui_axon_idle_allowed(true, false, false, false));
    assert(!ui_axon_idle_allowed(false, false, false, false));
    assert(!ui_axon_idle_allowed(true, true, false, false));
    assert(!ui_axon_idle_allowed(true, false, true, false));
    assert(!ui_axon_idle_allowed(true, false, false, true));
    assert(ui_upload_all_action(4, 'u'));
    assert(ui_upload_all_action(4, '\r'));
    assert(!ui_upload_all_action(3, '\r'));
    assert(ui_node_update_key('u', false) == UI_NODE_ASK_ONE);
    assert(ui_node_update_key('a', false) == UI_NODE_ASK_ALL);
    assert(ui_node_update_key('i', false) == UI_NODE_INVENTORY);
    assert(ui_node_update_key('\r', false) == UI_NODE_KEY_PASS);
    for (int key = 0; key < 128; ++key) {
        assert(ui_node_update_key((char)key, false) != UI_NODE_UPDATE_START);
        assert(ui_node_update_key((char)key, true) ==
               (key == '\r' ? UI_NODE_UPDATE_START : UI_NODE_UPDATE_CANCEL));
    }
    assert(ui_node_confirm_live(29999, 0) && !ui_node_confirm_live(30000, 0));
    assert(ui_node_confirm_live(3, UINT32_MAX - 10));
    assert(!ui_node_confirm_live(29989, UINT32_MAX - 10));
    assert(!ui_missing_upload_config(true, true));
    assert(!strcmp(ui_missing_upload_config(false, true), "SET WI-FI NAME"));
    assert(!strcmp(ui_missing_upload_config(true, false), "WDG API KEY MISSING"));
    assert(!strcmp(ui_missing_upload_config(false, false), "SET WIFI + WDG KEY"));
    assert(ui_node_disconnect_alert(true, true, 4, 0));
    assert(!ui_node_disconnect_alert(false, true, 4, 0));
    assert(!ui_node_disconnect_alert(true, false, 4, 0));
    assert(!ui_node_disconnect_alert(true, true, 0, 0));
    assert(!ui_node_disconnect_alert(true, true, 4, 3));
    assert(ui_battery_percent(3200, 3300, 4100) == 0);
    assert(ui_battery_percent(3700, 3300, 4100) == 50);
    assert(ui_battery_percent(4200, 3300, 4100) == 100);
    node_auto_state nodes = {0};
    assert(node_auto_step(&nodes, 0, true, true, false, false, 3000, 30000) == NODE_AUTO_START);
    assert(nodes.probing && nodes.deadline_ms == 3000);
    assert(node_auto_step(&nodes, 1000, true, true, true, true, 3000, 30000) == NODE_AUTO_NONE);
    assert(!nodes.probing); /* Authenticated peer keeps cluster mode active. */
    nodes = (node_auto_state){0};
    assert(node_auto_step(&nodes, 0, true, true, false, false, 3000, 30000) == NODE_AUTO_START);
    assert(node_auto_step(&nodes, 3000, true, true, true, false, 3000, 30000) == NODE_AUTO_STOP);
    assert(node_auto_step(&nodes, 32999, true, true, false, false, 3000, 30000) == NODE_AUTO_NONE);
    assert(node_auto_step(&nodes, 33000, true, true, false, false, 3000, 30000) == NODE_AUTO_START);
    nodes.suppressed = true;
    assert(node_auto_step(&nodes, 33001, true, true, true, false, 3000, 30000) == NODE_AUTO_STOP);
    assert(!nodes.probing);
    ui_state u = {0};
    ui_press(&u, 'c', false);
    assert(!u.cluster);
    ui_press(&u, 'c', true);
    assert(u.cluster);
    ui_press(&u, 'p', true);
    assert(u.state == UI_PAUSED);
    ui_press(&u, 'p', true);
    assert(u.state == UI_RUNNING);
    ui_press(&u, 's', true);
    assert(u.state == UI_STOPPED);
    ui_press(&u, 'r', true);
    assert(u.state == UI_RUNNING);
    ui_press(&u, ',', true);
    assert(u.page == 9);
    ui_press(&u, '\t', true);
    assert(u.page == 0);
    ui_press(&u, '6', true);
    ui_press(&u, '\r', true);
    assert(u.cluster);
    ui_press(&u, '\t', true);
    assert(u.page == 6);
    for (char k = '1'; k <= '8'; k++) {
        ui_press(&u, k, true);
        assert(u.page == k - '1');
    }
    ui_press(&u, '`', true);
    assert(u.page == 0);
    ui_press(&u, '\r', true);
    assert(u.state == UI_PAUSED);
    puts("UI key mapping and controls: PASS");
}
