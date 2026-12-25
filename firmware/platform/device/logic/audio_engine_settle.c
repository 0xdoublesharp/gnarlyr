#include "device/audio_engine_stage.h"

#include "core/seam.h"

CORE_SEAM void audio_engine_keep_repeat(AudioEngine *engine, bool was_dop, uint32_t sample)
{
    bool dop = engine->output_dop;
    if (was_dop != dop) {
        sample = dop ? sample * 2 : sample / 2;
        engine->repeat_a = dop ? engine->repeat_a * 2 : engine->repeat_a / 2;
        engine->repeat_b = dop ? engine->repeat_b * 2 : (engine->repeat_b + 1) / 2;
    }
    if (engine->repeat_state == 2) {
        engine->skip_frames = sample;
        engine->decode_limit = engine->repeat_b;
        engine->segments[0].base_sample = sample;
    }
}

CORE_SEAM void audio_engine_settle(AudioEngine *engine, uint32_t previous)
{
    audio_skip_settle(&engine->effects.skip, engine->segments, engine->segment_count,
                      engine->consumed);
    uint32_t frames = audio_engine_ring_frames(engine);
    uint32_t played = engine->consumed - previous;
    if ((int32_t)played <= 0 || frames == 0) {
        return;
    }
    played = played < frames ? played : frames;
    uint32_t start = previous % frames;
    uint32_t piece = frames - start < played ? frames - start : played;
    audio_engine_clear_words(&engine->config.ring[AUDIO_ENGINE_WORDS_PER_FRAME * start], piece,
                             start, engine->output_dop);
    audio_engine_clear_words(engine->config.ring, played - piece, 0, engine->output_dop);
}
