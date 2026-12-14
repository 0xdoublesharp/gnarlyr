#include "device/audio_effects.h"

#include "core/seam.h"

CORE_SEAM void audio_effects_design(AudioEffects *effects, uint32_t rate)
{
    effects->rate = rate;
    audio_crossfeed_design(&effects->crossfeed, effects->settings.crossfeed, rate);
    audio_skip_design(&effects->skip, rate);
    audio_boost_design(&effects->boost, rate);
}

static void widen_stereo(uint32_t *words, uint32_t frames, int32_t width)
{
    enum {
        SAMPLE_SHIFT = 8,
        MID_SHIFT = 4,
        ROUNDING = 1 << (MID_SHIFT - 1)
    };
    for (uint32_t index = 0; index < frames; index++, words += AUDIO_EFFECTS_CHANNELS) {
        int32_t left = (int32_t)words[0] >> SAMPLE_SHIFT;
        int32_t right = (int32_t)words[1] >> SAMPLE_SHIFT;
        int32_t mid_cut = ((left + right) * width + ROUNDING) >> MID_SHIFT;
        words[0] = (uint32_t)(left - mid_cut) << SAMPLE_SHIFT;
        words[1] = (uint32_t)(right - mid_cut) << SAMPLE_SHIFT;
    }
}

static void reverse_stereo(uint32_t *words, uint32_t frames)
{
    for (uint32_t index = 0; index < frames; index++, words += AUDIO_EFFECTS_CHANNELS) {
        uint32_t swapped = words[0];
        words[0] = words[1];
        words[1] = swapped;
    }
}

static void run_piece(AudioEffects *effects, bool stereo, uint32_t *words, uint32_t frames)
{
    if (!stereo) {
        audio_boost_run(&effects->boost, words, frames);
        return;
    }
    if (effects->crossfeed.direct != 0) {
        audio_crossfeed_run(&effects->crossfeed, words, frames);
    }
    if (effects->settings.stereo_width != 0) {
        widen_stereo(words, frames, effects->settings.stereo_width);
    }
    if (effects->settings.reverse_stereo != 0) {
        reverse_stereo(words, frames);
    }
}

static void run_pieces(AudioEffects *effects, bool stereo, const AudioEffectsBlock *block,
                       uint32_t frames)
{
    uint32_t start = block->first % block->ring_frames;
    uint32_t piece = block->ring_frames - start;
    piece = piece < frames ? piece : frames;
    run_piece(effects, stereo, &block->ring[AUDIO_EFFECTS_CHANNELS * start], piece);
    if (piece < frames) {
        run_piece(effects, stereo, block->ring, frames - piece);
    }
}

static void stereo_block(AudioEffects *effects, const AudioEffectsBlock *block)
{
    uint8_t level = effects->settings.crossfeed;
    if (level != effects->crossfeed.level) {
        audio_crossfeed_design(&effects->crossfeed, level, effects->rate);
    }
    if (block->stereo && (effects->crossfeed.direct != 0 || effects->settings.stereo_width != 0 ||
                          effects->settings.reverse_stereo != 0)) {
        run_pieces(effects, true, block, block->frames);
    } else {
        effects->crossfeed.running = false;
    }
}

CORE_SEAM uint32_t audio_effects_run(AudioEffects *effects, const AudioEffectsBlock *block)
{
    if (block->frames == 0 || block->ring_frames == 0) {
        return block->frames;
    }
    stereo_block(effects, block);
    uint32_t frames = block->frames;
    if (effects->settings.skip_silence) {
        frames = audio_skip_run(&effects->skip, block);
    } else {
        effects->skip.run = 0;
        effects->skip.gain = AUDIO_SKIP_UNITY;
    }
    if (effects->settings.speech_boost) {
        run_pieces(effects, false, block, frames);
    } else {
        effects->boost.level = 0;
        effects->boost.gain = AUDIO_BOOST_UNITY;
    }
    return frames;
}
