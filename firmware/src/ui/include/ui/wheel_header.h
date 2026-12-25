#pragma once

#include "gfx/canvas.h"
#include "ui/status_bar.h"
#include "ui/theme.h"

#if BOARD_INPUT_HAS_WHEEL
enum {
    WHEEL_HEADER_TEXT_X = 18,
    WHEEL_HEADER_ARROW_END = 14,
    WHEEL_HEADER_TAIL = 5
};

void wheel_header_draw(Canvas *canvas, const Theme *theme, const StatusBarState *state, Rect logo);
#endif
