#include "core/wheel_turn.h"

static int follow(WheelTurn *turn, int detents, bool together)
{
    int8_t direction = detents < 0 ? -1 : 1;
    if (!together || direction != turn->direction) {
        *turn = (WheelTurn){.direction = direction};
    }
    return detents * direction;
}

static int spin_gain(const WheelTurn *turn)
{
    int past = turn->run - WHEEL_RAMP_START;
    return past < 0 ? 1 : 2 + past / WHEEL_RAMP_DETENTS;
}

int wheel_turn_rows(WheelTurn *turn, int detents, uint32_t dt_ms)
{
    int count = follow(turn, detents, dt_ms - 1u < WHEEL_REGRIP_MS - 1u);
    if (dt_ms - 1u >= WHEEL_BRISK_MS - 1u) {
        turn->run /= 2;
        return count;
    }
    int most = dt_ms < WHEEL_FAST_MS ? WHEEL_FAST_GAIN : WHEEL_BRISK_GAIN;
    int rows = 0;
    for (; count > 0; count--) {
        int gain = spin_gain(turn);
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
