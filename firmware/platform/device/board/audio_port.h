#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "device/audio_engine.h"
#include "device/workspace_loan.h"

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
    bool prefilling;
} AudioPathState;

typedef struct AudioPort {
    AudioEngine *engine;
    AudioPathState *path;
    const bool *transferring;
    const bool *path_up;
    const bool *using_core1;
    const uint32_t *ring;
    void (*const *stream_service)(void);
    WorkspaceLoan *loan;
    struct CardFormat *format;
} AudioPort;

extern const AudioPort AUDIO_PORT;

void board_audio_stop_transfer(void);
void board_audio_clear_ring(void);
void board_audio_apply_volume(void);
bool board_audio_start_output(bool audible);
HeadphoneAudio board_audio_engine_headphones(void);
