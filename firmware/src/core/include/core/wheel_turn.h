#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
    WHEEL_FAST_MS = 55,
    WHEEL_BRISK_MS = 95,
    WHEEL_BRISK_GAIN = 2,
    WHEEL_FAST_GAIN = 4,
    WHEEL_RAMP_START = 16,
    WHEEL_RAMP_DETENTS = 8,
    WHEEL_REGRIP_MS = 300,
    WHEEL_PAGE_DETENTS = 2,
    WHEEL_PAGE_WINDOW_MS = 1500,
    WHEEL_STALE_MS = 300
};

typedef struct WheelTurn {
    int8_t direction;
    uint8_t run;
} WheelTurn;

int wheel_turn_rows(WheelTurn *turn, int detents, uint32_t dt_ms);
bool wheel_turn_page(WheelTurn *turn, int detents, uint32_t dt_ms);
