#pragma once

#include <stddef.h>

#include "device/audio_engine.h"

enum {
    AUDIO_ENGINE_WORDS_PER_FRAME = 2,
    AUDIO_ENGINE_MILLISECONDS_PER_SECOND = 1000
};

void audio_engine_stage_shape(AudioEngine *engine, uint32_t first, bool tail);
uint32_t audio_engine_stage_stretch(AudioEngine *engine, const int32_t *stage, uint32_t frames);
void audio_engine_render_resampled(AudioEngine *engine);
/* Before the equalizer is designed for a song that starts. */
void audio_engine_begin_effects(AudioEngine *engine);
void audio_engine_settle(AudioEngine *engine, uint32_t previous);
void audio_engine_keep_repeat(AudioEngine *engine, bool was_dop, uint32_t sample);

/* The songs in the ring have more sound to come, so an empty ring is a dropout. */
static inline bool audio_engine_unfinished(const AudioEngine *engine)
{
    return !engine->rate_pending && (engine->decoding || (engine->draining && !engine->ended));
}

static inline uint32_t audio_engine_frame_limit(uint32_t end_ms, uint32_t rate)
{
    return (uint32_t)((uint64_t)end_ms * rate / AUDIO_ENGINE_MILLISECONDS_PER_SECOND);
}

static inline uint32_t audio_engine_ring_frames(const AudioEngine *engine)
{
    return engine->config.ring_words / AUDIO_ENGINE_WORDS_PER_FRAME;
}

static inline uint32_t audio_engine_free_space(const AudioEngine *engine)
{
    return audio_engine_ring_frames(engine) - (engine->produced - engine->consumed);
}

static inline uint32_t audio_engine_input_space(const AudioEngine *engine)
{
    return audio_engine_free_space(engine) - engine->piped;
}

static inline uint32_t audio_engine_ring_span(const AudioEngine *engine, uint32_t **words)
{
    uint32_t start = engine->produced % audio_engine_ring_frames(engine);
    uint32_t contiguous = audio_engine_ring_frames(engine) - start;
    uint32_t space = audio_engine_free_space(engine);
    *words = &engine->config.ring[AUDIO_ENGINE_WORDS_PER_FRAME * start];
    return contiguous < space ? contiguous : space;
}

enum {
    AUDIO_ENGINE_REBASE_AT = 0x70000000u
};

void audio_engine_rebase_ring(AudioEngine *engine, uint32_t *consumed);

static inline bool audio_engine_same_text(const char *left, const char *right)
{
    size_t index = 0;
    while (left[index] != '\0' && left[index] == right[index]) {
        index++;
    }
    return left[index] == right[index];
}

static inline AudioFadeRamp audio_engine_fade_ramp(const AudioEngine *engine, uint32_t fade_ms,
                                                   uint32_t start)
{
    uint32_t length = audio_engine_frame_limit(fade_ms, engine->output_rate);
    return (AudioFadeRamp){.start = start,
                           .length = length,
                           .reciprocal = length == 0 ? 0 : UINT32_MAX / length,
                           .active = length > 0};
}

static inline AudioFadeRamp audio_engine_segment_ramp(const AudioEngine *engine, uint32_t start)
{
    /* Only the first segment of a fresh PCM output needs the route's ramp.
       Gapless joins keep running and a queued fade takes precedence. */
    uint32_t ms = engine->decode_fade_ms;
    if (ms == 0 && engine->segment_count == 0 && !engine->output_dop) {
        ms = engine->restart_fade_ms;
    }
    return audio_engine_fade_ramp(engine, ms, start);
}

static inline uint32_t audio_engine_output_factor(const AudioEngine *engine)
{
    return engine->resample.factor > 1 ? engine->resample.factor : 1;
}

static inline int64_t audio_engine_pending_output(const AudioEngine *engine)
{
    uint32_t staged = engine->stretching ? audio_tempo_stage_pending(0) : 0;
    return (int64_t)staged * audio_engine_output_factor(engine) +
           (audio_resample_pending(&engine->resample) + engine->piped);
}
