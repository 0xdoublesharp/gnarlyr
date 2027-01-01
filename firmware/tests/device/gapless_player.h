#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "device/audio_engine.h"

enum {
    GAPLESS_MAX_TRACKS = 8,
    GAPLESS_MAX_FRAMES = 1 << 20
};

typedef struct GaplessTrack {
    const char *path;
    uint32_t replay_gain;
} GaplessTrack;

typedef struct GaplessSession {
    GaplessTrack tracks[GAPLESS_MAX_TRACKS];
    uint32_t count;
    uint32_t offset_ms;
    uint32_t queue_after;
    uint32_t dma_step;
    uint16_t speed;
    const HalAudioEqualizer *curve;
} GaplessSession;

typedef struct GaplessResult {
    int32_t frames[GAPLESS_MAX_FRAMES][2];
    uint32_t count;
    uint32_t joins[GAPLESS_MAX_TRACKS];
    uint32_t join_count;
    uint32_t reclocks;
    uint32_t restarts;
    uint32_t underruns;
    bool failed;
} GaplessResult;

void gapless_play(const GaplessSession *session, GaplessResult *result);
