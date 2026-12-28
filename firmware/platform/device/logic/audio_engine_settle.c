#include "device/audio_engine_stage.h"

#include "core/seam.h"

enum {
    SHARED_ABOVE_RATE = 96000,
    FILTER_BUDGET = 8,
    CROSSFEED_FILTER_BUDGET = 6
};

/* Above 96 kHz a compressed song keeps core 1 busy, and core 0 has no time for every filter. */
static __attribute__((noinline)) uint8_t filter_budget(const AudioEngine *engine)
{
    AudioCodec codec = engine->decode_track.codec;
    if (engine->pipe == NULL || engine->output_rate <= SHARED_ABOVE_RATE ||
        codec == AUDIO_CODEC_WAV || codec == AUDIO_CODEC_AIFF) {
        return 0;
    }
    return engine->effects.settings.crossfeed ? CROSSFEED_FILTER_BUDGET : FILTER_BUDGET;
}

/* The silence of a dropout belongs to no song: the one that sounds stands still, and those that
   begin after it begin later. */
static void leave_out_silence(AudioEngine *engine)
{
    uint32_t silence = engine->consumed - engine->produced;
    if ((int32_t)silence <= 0 || !audio_engine_unfinished(engine)) {
        return;
    }
    int index = engine->segment_count - 1;
    while (index >= 0 && (int32_t)(engine->segments[index].start - engine->produced) > 0) {
        engine->segments[index--].start += silence;
    }
    if (index >= 0) {
        engine->segments[index].skipped -= silence;
    }
}

CORE_SEAM void audio_engine_begin_effects(AudioEngine *engine)
{
    audio_effects_design(&engine->effects, engine->output_rate);
    if (engine->config.equalizer != NULL) {
        engine->config.equalizer->budget = filter_budget(engine);
    }
}

static void fit_equalizer(AudioEngine *engine)
{
    Equalizer *equalizer = engine->config.equalizer;
    uint8_t budget = filter_budget(engine);
    if (engine->state != AUDIO_ENGINE_PLAYING || !engine->equalizing ||
        equalizer->budget == budget) {
        return;
    }
    int sections = equalizer->section_count;
    bool waiting = (int32_t)(engine->produced - engine->consumed) > 0;
    equalizer->budget = budget;
    equalizer->quick = waiting;
    const HalAudioEqualizer *curve = &engine->equalizer_curve;
    engine->equalizing = equalizer_retune(
        equalizer, (EqualizerChange){.before = curve, .after = curve}, engine->output_rate);
    equalizer->quick = false;
    if (equalizer->section_count != sections && waiting) {
        engine->curve_switched = true;
    }
}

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

CORE_SEAM void audio_engine_rebase_ring(AudioEngine *engine, uint32_t *consumed)
{
    uint32_t frames = audio_engine_ring_frames(engine);
    uint32_t shift = AUDIO_ENGINE_REBASE_AT - AUDIO_ENGINE_REBASE_AT % (2 * frames);
    *consumed -= shift;
    engine->consumed -= shift;
    engine->produced -= shift;
    engine->end_at -= shift;
    engine->pregap_start -= shift;
    engine->pregap_end -= shift;
    engine->sleep_end_at -= shift;
    engine->fade_in.start -= shift;
    for (int index = 0; index < engine->segment_count; index++) {
        engine->segments[index].start -= shift;
    }
    AudioSkip *skip = &engine->effects.skip;
    for (uint32_t index = 0; index < skip->marks; index++) {
        skip->mark[index].at -= shift;
    }
}

CORE_SEAM void audio_engine_settle(AudioEngine *engine, uint32_t previous)
{
    leave_out_silence(engine);
    fit_equalizer(engine);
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
