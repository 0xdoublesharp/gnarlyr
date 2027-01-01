#pragma once

#include "playing_work.h"

enum {
    METER_LONGEST_STEP_MS = 240
};

void meter_ballistics_bars(MeterState *state, const AudioVisualLevels *levels, uint32_t elapsed,
                           uint32_t now);
void meter_ballistics_needles(MeterState *state, const AudioVisualLevels *levels, uint32_t elapsed,
                              uint32_t now);
