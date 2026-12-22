#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "device/audio_engine.h"

enum {
    AUDIO_VISUAL_WORDS_PER_FRAME = 2
};

typedef struct AudioPathState {
    uint32_t rate;
    uint32_t consumed;
    uint32_t last_position;
    uint32_t ring_words;
    uint32_t stopped_since_ms;
    bool dop;
    bool output_on;
    bool eq_pending;
    bool stopped_waiting;
    bool engine_ready;
    bool tone_active;
} AudioPathState;

typedef struct AudioVisualSource {
    const AudioEngine *engine;
    const AudioPathState *path;
    const bool *transferring;
    const uint32_t *ring;
} AudioVisualSource;

extern const AudioVisualSource AUDIO_VISUAL_SOURCE;
