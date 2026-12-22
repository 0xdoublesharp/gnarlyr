#include "meter_ballistics.h"

#include "core/deadline.h"

enum {
    METER_PEAK_LEVEL = 30000,
    METER_PEAK_HOLD_MS = 500,
    METER_CAP_HOLD_MS = 400
};

static uint8_t falling(uint8_t value, unsigned fall)
{
    return value > fall ? (uint8_t)(value - fall) : 0;
}

void meter_ballistics_bars(MeterState *state, const AudioVisualLevels *levels, uint32_t elapsed,
                           uint32_t now)
{
    for (int band = 0; band < AUDIO_VISUAL_BANDS; band++) {
        uint8_t next = levels->band[band];
        uint8_t lower = falling(state->bars[band], elapsed / 4);
        state->bars[band] = next > lower ? next : lower;
        if (next >= state->caps[band] && next > 0) {
            state->caps[band] = next;
            state->cap_until[band] = now + METER_CAP_HOLD_MS;
        } else if (deadline_reached(now, state->cap_until[band])) {
            state->caps[band] = falling(state->caps[band], elapsed / 12);
        }
    }
}

void meter_ballistics_needles(MeterState *state, const AudioVisualLevels *levels, uint32_t elapsed,
                              uint32_t now)
{
    for (int channel = 0; channel < 2; channel++) {
        audio_visual_needle(&state->needles[channel], levels->mean[channel], elapsed);
        state->shown[channel] = audio_visual_db((uint32_t)state->needles[channel].position / 256);
        if (levels->peak[channel] >= METER_PEAK_LEVEL) {
            state->peak_until[channel] = now + METER_PEAK_HOLD_MS;
        }
        if (state->shown[channel] >= state->caps[channel]) {
            state->caps[channel] = state->shown[channel];
            state->cap_until[channel] = now + METER_CAP_HOLD_MS;
        } else if (deadline_reached(now, state->cap_until[channel])) {
            state->caps[channel] = falling(state->caps[channel], elapsed / 12);
        }
    }
}
