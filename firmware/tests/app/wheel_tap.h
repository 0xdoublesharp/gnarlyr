#pragma once

#include "app/app.h"
#include "app_state.h"
#include "fake_hal.h"
#include "settings/settings.h"
#include "settings_store.h"
#include "ui/theme.h"
#include "wheel_control.h"

enum {
    WHEEL_TAP_MS = 150,
    CENTER_TAP_MS = 40,
    CENTER_SLIDE_MS = 200
};

static bool plain_center;

#if BOARD_INPUT_HAS_WHEEL
enum {
    CENTER_SETTLE_MS = CENTER_DOUBLE_MS + 10
};

static inline void center_step(uint32_t *now_ms, uint32_t duration)
{
    *now_ms += duration;
    fake_hal_set_milliseconds(*now_ms);
    app_step();
}

static inline void center_tap(uint32_t *now_ms)
{
    fake_hal_queue_transition(KEY_PLAY, true, *now_ms);
    fake_hal_queue_transition(KEY_PLAY, false, *now_ms + CENTER_TAP_MS - 10);
    center_step(now_ms, CENTER_TAP_MS);
    if (!plain_center) {
        center_step(now_ms, CENTER_SETTLE_MS);
        center_step(now_ms, CENTER_SLIDE_MS);
    }
}
#endif

static inline Settings plain_buttons(Settings settings)
{
#if BOARD_INPUT_HAS_WHEEL
    settings.wheel_buttons[WHEEL_BUTTON_TURN] = BUTTON_CHORD_VOLUME;
    settings.wheel_buttons[WHEEL_BUTTON_DOUBLE_CENTER] = BUTTON_ACTION_NONE;
    for (int side = 0; side < 2; side++) {
        uint8_t *hold = &settings.button_actions[2 * side + 1];
        if (*hold == BUTTON_ACTION_DEFAULT) {
            *hold = (uint8_t)(BUTTON_ACTION_VOLUME_UP + side);
        }
    }
#endif
    settings.buttons_wake = false;
    return settings;
}

static inline void use_plain_buttons(void)
{
    if (BOARD_INPUT_HAS_WHEEL) {
        Settings settings = plain_buttons(settings_defaults());
        uint8_t bytes[SETTINGS_BUTTONS_FILE_SIZE];
        settings_buttons_encode(&settings, bytes);
        plain_center = hal_internal_file_write(SETTINGS_BUTTONS_PATH, bytes, sizeof bytes);
    }
}

static inline bool wheel_tap(Key key, uint32_t *now_ms)
{
#if BOARD_INPUT_HAS_WHEEL
    if (!fake_hal_display_on()) {
        app_step();
    }
    if (key == KEY_PLAY && fake_hal_display_on()) {
        center_tap(now_ms);
        return true;
    }
    if (key > KEY_VOLUME_DOWN || !fake_hal_display_on() ||
        app_top_screen() == &app.screens.now_playing.screen) {
        return false;
    }
    int8_t direction = key == KEY_VOLUME_UP ? 1 : -1;
    int clicks = 0;
    do {
        fake_hal_queue_wheel(direction, WHEEL_TAP_MS, *now_ms);
        *now_ms += WHEEL_TAP_MS;
        fake_hal_set_milliseconds(*now_ms);
        app_step();
    } while (app_theme()->back_selected && ++clicks < 2);
    return true;
#else
    (void)key;
    (void)now_ms;
    return false;
#endif
}
