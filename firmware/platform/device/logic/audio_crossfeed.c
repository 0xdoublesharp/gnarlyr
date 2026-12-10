#include "device/audio_effects.h"
#include "device/sample_clamp.h"

enum {
    SAMPLE_SHIFT = 8,
    SERIES_TERMS = 8,
    OMEGA_SHIFT = 14,
    STATE_ROUNDING = 1 << (AUDIO_CROSSFEED_FRACTION_BITS - 1),
    OUTPUT_ROUNDING = 1 << (AUDIO_CROSSFEED_STATE_BITS - 1)
};

typedef struct CrossfeedLevel {
    uint32_t cross_omega;
    uint32_t direct_omega;
    int32_t cross_gain;
    int32_t direct_cut;
} CrossfeedLevel;

static const CrossfeedLevel LEVELS[HAL_AUDIO_CROSSFEED_LEVELS - 1] = {
    {267653641, 368444788, 305538918, 161591248},
    {288242383, 401479045, 427464319, 220838376},
    {288242383, 409603915, 493628095, 245036994},
};

static const int64_t ONE = (int64_t)1 << AUDIO_CROSSFEED_FRACTION_BITS;

static int64_t product(int64_t first, int64_t second)
{
    return (first * second + STATE_ROUNDING) >> AUDIO_CROSSFEED_FRACTION_BITS;
}

static int64_t decay(uint32_t omega, uint32_t rate)
{
    int64_t angle = (int64_t)(((uint64_t)omega << OMEGA_SHIFT) / rate);
    int64_t term = ONE;
    int64_t sum = ONE;
    for (int index = 1; index <= SERIES_TERMS; index++) {
        term = -product(term, angle) / index;
        sum += term;
    }
    return sum;
}

void audio_crossfeed_design(AudioCrossfeed *crossfeed, uint8_t level, uint32_t rate)
{
    *crossfeed = (AudioCrossfeed){.level = level};
    if (level == 0 || level >= HAL_AUDIO_CROSSFEED_LEVELS || rate == 0) {
        return;
    }
    const CrossfeedLevel *chosen = &LEVELS[level - 1];
    int64_t low = decay(chosen->cross_omega, rate);
    int64_t high = decay(chosen->direct_omega, rate);
    int64_t cut = chosen->direct_cut;
    int64_t norm = ONE - cut + 2 * product(cut, high) + chosen->cross_gain;
    int64_t scale =
        (int64_t)(((uint64_t)1 << (2 * AUDIO_CROSSFEED_FRACTION_BITS)) / (uint64_t)norm);
    crossfeed->direct = (int32_t)product(ONE - product(cut, ONE - high), scale);
    crossfeed->direct_previous = (int32_t)product(-high, scale);
    crossfeed->direct_pole = (int32_t)high;
    crossfeed->cross = (int32_t)product(product(chosen->cross_gain, ONE - low), scale);
    crossfeed->cross_pole = (int32_t)low;
}

static inline uint32_t mixed(int32_t direct, int32_t cross)
{
    int32_t sum = (direct + cross + OUTPUT_ROUNDING) >> AUDIO_CROSSFEED_STATE_BITS;
    return (uint32_t)sample_clamp_24(sum) << SAMPLE_SHIFT;
}

void audio_crossfeed_run(AudioCrossfeed *crossfeed, uint32_t *words, uint32_t frames)
{
    int32_t in0 = 0;
    int32_t in1 = 0;
    int32_t high0 = 0;
    int32_t high1 = 0;
    int32_t low0 = 0;
    int32_t low1 = 0;
    if (crossfeed->running) {
        in0 = crossfeed->input[0];
        in1 = crossfeed->input[1];
        high0 = crossfeed->high[0];
        high1 = crossfeed->high[1];
        low0 = crossfeed->low[0];
        low1 = crossfeed->low[1];
    } else {
        crossfeed->running = true;
    }
    int32_t direct = crossfeed->direct;
    int32_t direct_prev = crossfeed->direct_previous;
    int32_t direct_pole = crossfeed->direct_pole;
    int32_t cross = crossfeed->cross;
    int32_t cross_pole = crossfeed->cross_pole;
    for (uint32_t index = 0; index < frames; index++, words += AUDIO_EFFECTS_CHANNELS) {
        int32_t x0 =
            (int32_t)((uint32_t)((int32_t)words[0] >> SAMPLE_SHIFT) << AUDIO_CROSSFEED_STATE_BITS);
        int32_t x1 =
            (int32_t)((uint32_t)((int32_t)words[1] >> SAMPLE_SHIFT) << AUDIO_CROSSFEED_STATE_BITS);
        int64_t d0 =
            (int64_t)direct * x0 + (int64_t)direct_prev * in0 + (int64_t)direct_pole * high0;
        int64_t c0 = (int64_t)cross * x0 + (int64_t)cross_pole * low0;
        in0 = x0;
        high0 = (int32_t)((d0 + STATE_ROUNDING) >> AUDIO_CROSSFEED_FRACTION_BITS);
        low0 = (int32_t)((c0 + STATE_ROUNDING) >> AUDIO_CROSSFEED_FRACTION_BITS);
        int64_t d1 =
            (int64_t)direct * x1 + (int64_t)direct_prev * in1 + (int64_t)direct_pole * high1;
        int64_t c1 = (int64_t)cross * x1 + (int64_t)cross_pole * low1;
        in1 = x1;
        high1 = (int32_t)((d1 + STATE_ROUNDING) >> AUDIO_CROSSFEED_FRACTION_BITS);
        low1 = (int32_t)((c1 + STATE_ROUNDING) >> AUDIO_CROSSFEED_FRACTION_BITS);
        words[0] = mixed(high0, low1);
        words[1] = mixed(high1, low0);
    }
    crossfeed->input[0] = in0;
    crossfeed->input[1] = in1;
    crossfeed->high[0] = high0;
    crossfeed->high[1] = high1;
    crossfeed->low[0] = low0;
    crossfeed->low[1] = low1;
}
