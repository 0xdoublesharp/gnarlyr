#pragma once

#include "app_state.h"

#if BOARD_INPUT_HAS_WHEEL
enum {
    WHEEL_SETTLE_MS = 120,
    WHEEL_UNLOCK_MS = 5000,
    CENTER_DOUBLE_MS = 250
};

bool wheel_control_event(AppState *state, HalWheelEvent wheel, KeyEvent *event);
bool wheel_control_before(AppState *state, KeyEvent *event, uint32_t now_ms);
bool wheel_control_after(AppState *state, KeyEvent event);
void wheel_control_header(AppState *state, StatusBarState *bar);
#endif
