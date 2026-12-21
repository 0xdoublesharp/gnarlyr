#pragma once

#include <string.h>

#include "app/app.h"
#include "core/i18n.h"
#include "fake_hal.h"
#include "ui/theme.h"

enum {
    WHEEL_TAP_MS = 150
};

static inline bool wheel_tap(Key key, uint32_t *now_ms)
{
#if BOARD_INPUT_HAS_WHEEL
    if (!fake_hal_display_on()) {
        app_step();
    }
    if (key > KEY_VOLUME_DOWN || !fake_hal_display_on() ||
        strcmp(app_screen_title(), i18n_text(STR_NOW_PLAYING)) == 0) {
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
