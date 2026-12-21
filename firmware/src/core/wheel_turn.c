#include "core/wheel_turn.h"

static int follow(WheelTurn *turn, int detents, bool together)
{
    int8_t direction = detents < 0 ? -1 : 1;
    if (!together || direction != turn->direction) {
        *turn = (WheelTurn){.direction = direction};
    }
    return detents * direction;
}

int wheel_turn_rows(WheelTurn *turn, int detents, uint32_t dt_ms)
{
    bool quick = dt_ms - 1u < WHEEL_BRISK_MS - 1u;
    int count = follow(turn, detents, quick);
    if (!quick) {
        return count;
    }
    int most = dt_ms < WHEEL_FAST_MS ? WHEEL_FAST_GAIN : WHEEL_BRISK_GAIN;
    int rows = 0;
    for (; count > 0; count--) {
        int gain = 1 + turn->run / WHEEL_RAMP_DETENTS;
        rows += gain < most ? gain : most;
        turn->run = (uint8_t)(turn->run + (gain < WHEEL_FAST_GAIN));
    }
    return rows;
}

bool wheel_turn_page(WheelTurn *turn, int detents, uint32_t dt_ms)
{
    bool together = dt_ms - 1u < WHEEL_PAGE_WINDOW_MS - 1u;
    int count = follow(turn, detents, together);
    turn->run = (uint8_t)(turn->run + (together ? count : 1));
    if (turn->run < WHEEL_PAGE_DETENTS) {
        return false;
    }
    turn->run = 0;
    return true;
}
