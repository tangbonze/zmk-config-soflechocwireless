/*
 * Copyright (c) 2020 The ZMK Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <lvgl.h>

#include <zmk/ble.h>
#include <zmk/display.h>
#include <zmk/display/widgets/battery_status.h>
#include <zmk/display/widgets/layer_status.h>
#include <zmk/display/widgets/peripheral_status.h>
#include <zmk/endpoints.h>
#include <zmk/event_manager.h>
#include <zmk/events/ble_active_profile_changed.h>
#include <zmk/events/endpoint_changed.h>
#include <zmk/events/usb_conn_state_changed.h>

#define SOFLE_STATUS_REFRESH_MS 200

struct sofle_status_state {
    enum zmk_transport selected_transport;
    enum zmk_transport preferred_transport;
    uint8_t active_profile;
    bool active_bonded;
    bool active_connected;
};

struct sofle_status_widget {
    sys_snode_t node;
    lv_obj_t *obj;
};

static sys_slist_t widgets = SYS_SLIST_STATIC_INIT(&widgets);

static struct sofle_status_state get_state(const zmk_event_t *_eh) {
    struct zmk_endpoint_instance selected = zmk_endpoint_get_selected();

    return (struct sofle_status_state){
        .selected_transport = selected.transport,
        .preferred_transport = zmk_endpoint_get_preferred_transport(),
        .active_profile = (uint8_t)zmk_ble_active_profile_index(),
        .active_bonded = !zmk_ble_active_profile_is_open(),
        .active_connected = zmk_ble_active_profile_is_connected(),
    };
}

static void format_endpoint(char *text, size_t len, enum zmk_transport transport, bool connected,
                            const struct sofle_status_state *state) {
    switch (transport) {
    case ZMK_TRANSPORT_NONE:
        snprintf(text, len, "%s", LV_SYMBOL_CLOSE);
        break;

    case ZMK_TRANSPORT_USB:
        snprintf(text, len, "%s %s", LV_SYMBOL_USB, connected ? LV_SYMBOL_OK : LV_SYMBOL_CLOSE);
        break;

    case ZMK_TRANSPORT_BLE:
        if (state->active_connected) {
            snprintf(text, len, "%s %u %s", LV_SYMBOL_WIFI, state->active_profile + 1,
                     LV_SYMBOL_OK);
        } else if (state->active_bonded) {
            snprintf(text, len, "%s %u %s", LV_SYMBOL_WIFI, state->active_profile + 1,
                     LV_SYMBOL_CLOSE);
        } else {
            snprintf(text, len, "%s %u %s", LV_SYMBOL_WIFI, state->active_profile + 1,
                     LV_SYMBOL_SETTINGS);
        }
        break;
    }
}

static void format_transport_symbol(char *text, size_t len, enum zmk_transport transport) {
    switch (transport) {
    case ZMK_TRANSPORT_NONE:
        snprintf(text, len, "%s", LV_SYMBOL_CLOSE);
        break;

    case ZMK_TRANSPORT_USB:
        snprintf(text, len, "%s", LV_SYMBOL_USB);
        break;

    case ZMK_TRANSPORT_BLE:
        snprintf(text, len, "%s", LV_SYMBOL_WIFI);
        break;
    }
}

static void build_status_text(char *text, size_t len, const struct sofle_status_state *state) {
    char current_text[24] = {};
    char target_text[24] = {};

    if (state->selected_transport == ZMK_TRANSPORT_NONE) {
        format_endpoint(text, len, state->preferred_transport, false, state);
    } else if (state->selected_transport == state->preferred_transport) {
        format_endpoint(text, len, state->selected_transport, true, state);
    } else {
        format_transport_symbol(current_text, sizeof(current_text), state->selected_transport);
        format_endpoint(target_text, sizeof(target_text), state->preferred_transport, false, state);
        snprintf(text, len, "%s > %s", current_text, target_text);
    }
}

static void set_status_label(struct sofle_status_widget *widget,
                             const struct sofle_status_state *state) {
    char text[32] = {};

    build_status_text(text, sizeof(text), state);
    if (strcmp(lv_label_get_text(widget->obj), text) != 0) {
        lv_label_set_text(widget->obj, text);
    }
}

static void update_cb(struct sofle_status_state state) {
    struct sofle_status_widget *widget;

    SYS_SLIST_FOR_EACH_CONTAINER(&widgets, widget, node) { set_status_label(widget, &state); }
}

ZMK_DISPLAY_WIDGET_LISTENER(widget_sofle_status, struct sofle_status_state, update_cb, get_state)
ZMK_SUBSCRIPTION(widget_sofle_status, zmk_endpoint_changed);
ZMK_SUBSCRIPTION(widget_sofle_status, zmk_ble_active_profile_changed);
#if IS_ENABLED(CONFIG_ZMK_USB)
ZMK_SUBSCRIPTION(widget_sofle_status, zmk_usb_conn_state_changed);
#endif

static void refresh_timer_cb(lv_timer_t *timer) {
    (void)timer;
    update_cb(get_state(NULL));
}

static int widget_init(struct sofle_status_widget *widget, lv_obj_t *parent) {
    widget->obj = lv_label_create(parent);

    sys_slist_append(&widgets, &widget->node);
    widget_sofle_status_init();
    return 0;
}

#if IS_ENABLED(CONFIG_ZMK_WIDGET_BATTERY_STATUS)
static struct zmk_widget_battery_status battery_status_widget;
#endif

#if IS_ENABLED(CONFIG_ZMK_WIDGET_PERIPHERAL_STATUS)
static struct zmk_widget_peripheral_status peripheral_status_widget;
#endif

#if IS_ENABLED(CONFIG_ZMK_WIDGET_LAYER_STATUS)
static struct zmk_widget_layer_status layer_status_widget;
#endif

static struct sofle_status_widget sofle_status_widget;

lv_obj_t *zmk_display_status_screen(void) {
    lv_obj_t *screen = lv_obj_create(NULL);

#if IS_ENABLED(CONFIG_ZMK_WIDGET_BATTERY_STATUS)
    zmk_widget_battery_status_init(&battery_status_widget, screen);
    lv_obj_align(zmk_widget_battery_status_obj(&battery_status_widget), LV_ALIGN_TOP_RIGHT, 0, 0);
#endif

    widget_init(&sofle_status_widget, screen);
    lv_obj_align(sofle_status_widget.obj, LV_ALIGN_TOP_LEFT, 0, 0);

#if IS_ENABLED(CONFIG_ZMK_WIDGET_PERIPHERAL_STATUS)
    zmk_widget_peripheral_status_init(&peripheral_status_widget, screen);
    lv_obj_align(zmk_widget_peripheral_status_obj(&peripheral_status_widget), LV_ALIGN_TOP_LEFT, 0,
                 0);
#endif

#if IS_ENABLED(CONFIG_ZMK_WIDGET_LAYER_STATUS)
    zmk_widget_layer_status_init(&layer_status_widget, screen);
    lv_obj_set_style_text_font(zmk_widget_layer_status_obj(&layer_status_widget),
                               lv_theme_get_font_small(screen), LV_PART_MAIN);
    lv_obj_align(zmk_widget_layer_status_obj(&layer_status_widget), LV_ALIGN_BOTTOM_LEFT, 0, 0);
#endif

    lv_timer_create(refresh_timer_cb, SOFLE_STATUS_REFRESH_MS, NULL);

    return screen;
}
