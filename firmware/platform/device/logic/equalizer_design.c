#include "core/seam.h"
#include "device/audio_math.h"
#include "device/equalizer.h"

enum {
    BAND_LIMIT_NUMERATOR = 2,
    BAND_LIMIT_DENOMINATOR = 5
};

static const int64_t SQRT_HALF = 759250125;
static const int64_t PARAMETRIC_PI = INT64_C(843314857);

typedef struct Peaking {
    int64_t b0;
    int64_t b1;
    int64_t b2;
    int64_t a0;
    int64_t a1;
    int64_t a2;
} Peaking;

static int64_t one(void)
{
    return INT64_C(1) << AUDIO_MATH_FRACTION_BITS;
}

static int64_t multiply(int64_t first, int64_t second)
{
    return first * second / one();
}

static __attribute__((noinline)) int64_t half_db_amplitude(int gain_half_db)
{
    int64_t value = one();
    int64_t step = gain_half_db < 0 ? INT64_C(1043277569) : INT64_C(1105095651);
    int count = gain_half_db < 0 ? -gain_half_db : gain_half_db;
    for (int index = 0; index < count; index++) {
        value = (value * step + one() / 2) >> AUDIO_MATH_FRACTION_BITS;
    }
    return value;
}

static Peaking peaking(uint32_t hz, int gain_half_db, uint32_t rate)
{
    int64_t angle = 2 * PARAMETRIC_PI * hz / rate;
    int64_t sine = parametric_cosine(PARAMETRIC_PI / 2 - angle) * 4;
    int64_t cosine = parametric_cosine(angle) * 4;
    int64_t alpha = multiply(sine, SQRT_HALF);
    int64_t boost = multiply(alpha, half_db_amplitude(gain_half_db));
    int64_t cut = multiply(alpha, half_db_amplitude(-gain_half_db));
    int64_t twice_cosine = 2 * cosine;
    return (Peaking){.b0 = one() + boost,
                     .b1 = -twice_cosine,
                     .b2 = one() - boost,
                     .a0 = one() + cut,
                     .a1 = -twice_cosine,
                     .a2 = one() - cut};
}

static int32_t normalized(int64_t value, int64_t scale, int64_t a0)
{
    int64_t scaled =
        value * scale / HAL_AUDIO_UNITY_PRE_GAIN * (INT64_C(1) << EQUALIZER_COEFFICIENT_BITS);
    int64_t half = a0 / 2;
    return (int32_t)(scaled >= 0 ? (scaled + half) / a0 : -((-scaled + half) / a0));
}

static EqualizerSection section_of(Peaking filter, int64_t pre_gain)
{
    int32_t b0 = normalized(filter.b0, pre_gain, filter.a0);
    int32_t a1 = normalized(-filter.a1, HAL_AUDIO_UNITY_PRE_GAIN, filter.a0);
    int32_t a2 = normalized(-filter.a2, HAL_AUDIO_UNITY_PRE_GAIN, filter.a0);
    if (pre_gain == HAL_AUDIO_UNITY_PRE_GAIN) {
        return (EqualizerSection){.b0 = b0,
                                  .b1 = -a1,
                                  .b2 = (INT32_C(1) << EQUALIZER_COEFFICIENT_BITS) - b0 - a2,
                                  .a1 = a1,
                                  .a2 = a2};
    }
    return (EqualizerSection){.b0 = b0,
                              .b1 = normalized(filter.b1, pre_gain, filter.a0),
                              .b2 = normalized(filter.b2, pre_gain, filter.a0),
                              .a1 = a1,
                              .a2 = a2};
}

static bool band_usable(const HalAudioEqualizer *curve, int band, uint32_t rate)
{
    int gain = curve->gain_half_db[band];
    uint32_t hz = curve->band_hz[band];
    return gain != 0 && gain >= -EQUALIZER_GAIN_MAX_HALF_DB && gain <= EQUALIZER_GAIN_MAX_HALF_DB &&
           hz > 0 && hz * BAND_LIMIT_DENOMINATOR < rate * BAND_LIMIT_NUMERATOR;
}

static void add_section(Equalizer *equalizer, const HalAudioEqualizer *curve, int band,
                        uint32_t rate)
{
    int64_t pre_gain = equalizer->section_count == 0 ? curve->pre_gain : HAL_AUDIO_UNITY_PRE_GAIN;
    Peaking filter = peaking(curve->band_hz[band], curve->gain_half_db[band], rate);
    equalizer->sections[equalizer->section_count++] = section_of(filter, pre_gain);
}

static void clear_history(Equalizer *equalizer)
{
    for (int channel = 0; channel < EQUALIZER_CHANNELS; channel++) {
        for (int section = 0; section < EQUALIZER_SECTIONS; section++) {
            equalizer->history[channel][section] = (EqualizerHistory){0};
        }
    }
}

static __attribute__((noinline)) int32_t scale_q15(int32_t value, int scale)
{
    if (scale == HAL_AUDIO_UNITY_PRE_GAIN) {
        return value;
    }
    int64_t scaled = (int64_t)value * scale;
    int64_t half = HAL_AUDIO_UNITY_PRE_GAIN / 2;
    return (int32_t)((scaled + (scaled < 0 ? -half : half)) / HAL_AUDIO_UNITY_PRE_GAIN);
}

static bool build_parametric(Equalizer *equalizer, const ParametricEq *eq, uint32_t rate)
{
    ParametricSection designed[PARAMETRIC_FILTERS];
    int count = 0;
    for (int index = 0; index < eq->count && index < PARAMETRIC_FILTERS; index++) {
        if (eq->filters[index].gain != 0 &&
            parametric_design(&designed[count], &eq->filters[index], rate)) {
            count++;
        }
    }
    uint16_t pre_gain = parametric_sections_pre_gain(eq, designed, count, rate);
    equalizer->pre_gain = pre_gain;
    for (int index = 0; index < count; index++) {
        equalizer->sections[index] = (EqualizerSection){.b0 = designed[index].b0,
                                                        .b1 = designed[index].b1,
                                                        .b2 = designed[index].b2,
                                                        .a1 = designed[index].a1,
                                                        .a2 = designed[index].a2};
    }
    if (count > 0) {
        equalizer->sections[0].b0 = scale_q15(equalizer->sections[0].b0, pre_gain);
        equalizer->sections[0].b1 = scale_q15(equalizer->sections[0].b1, pre_gain);
        equalizer->sections[0].b2 = scale_q15(equalizer->sections[0].b2, pre_gain);
    }
    equalizer->section_count = count;
    if (equalizer->section_count == 0 && pre_gain != HAL_AUDIO_UNITY_PRE_GAIN) {
        equalizer->sections[equalizer->section_count++] =
            (EqualizerSection){.b0 = (int32_t)pre_gain << 13};
    }
    return equalizer->section_count > 0;
}

static bool build_sections(Equalizer *equalizer, const HalAudioEqualizer *curve, uint32_t rate)
{
    equalizer->section_count = 0;
    equalizer->pre_gain = HAL_AUDIO_UNITY_PRE_GAIN;
    if (rate == 0 || rate > EQUALIZER_HIGHEST_RATE) {
        return false;
    }
    if (curve->is_parametric) {
        return build_parametric(equalizer, &curve->parametric, rate);
    }
    equalizer->pre_gain = curve->pre_gain;
    int bands = curve->band_count < EQUALIZER_SECTIONS ? curve->band_count : EQUALIZER_SECTIONS;
    for (int band = 0; band < bands; band++) {
        if (band_usable(curve, band, rate)) {
            add_section(equalizer, curve, band, rate);
        }
    }
    return equalizer->section_count > 0;
}

CORE_SEAM bool equalizer_design(Equalizer *equalizer, const HalAudioEqualizer *curve, uint32_t rate)
{
    bool designed = build_sections(equalizer, curve, rate);
    clear_history(equalizer);
    return designed;
}

static int section_keys(const HalAudioEqualizer *curve, uint32_t rate, uint32_t *keys)
{
    int limit = curve->is_parametric ? curve->parametric.count : curve->band_count;
    limit = limit < EQUALIZER_SECTIONS ? limit : EQUALIZER_SECTIONS;
    int count = 0;
    for (int index = 0; index < limit; index++) {
        uint32_t key = 0;
        if (curve->is_parametric) {
            const ParametricFilter *filter = &curve->parametric.filters[index];
            if (parametric_filter_valid(filter) && filter->enabled && filter->gain != 0 &&
                2u * filter->hz < rate) {
                key = ((uint32_t)index << 24) | ((uint32_t)filter->type << 16) | filter->hz;
            }
        } else if (band_usable(curve, index, rate)) {
            key = curve->band_hz[index];
        }
        if (key != 0) {
            keys[count++] = key;
        }
    }
    return count;
}

bool equalizer_retune(Equalizer *equalizer, EqualizerChange change, uint32_t rate)
{
    Equalizer old = *equalizer;
    bool designed = equalizer_design(equalizer, change.after, rate);
    if (!designed || old.section_count <= 0 ||
        change.before->is_parametric != change.after->is_parametric) {
        return designed;
    }
    uint32_t before_keys[EQUALIZER_SECTIONS];
    uint32_t after_keys[EQUALIZER_SECTIONS];
    int before_count = section_keys(change.before, rate, before_keys);
    int after_count = section_keys(change.after, rate, after_keys);
    bool same_layout = change.before->is_parametric &&
                       change.before->parametric.count == change.after->parametric.count;
    int8_t matched[EQUALIZER_SECTIONS];
    uint16_t used = 0;
    bool any = false;
    for (int to = 0; to < after_count; to++) {
        int found = -1;
        for (int pass = 0; pass < (same_layout ? 2 : 1) && found < 0; pass++) {
            uint32_t mask = pass == 0 ? 0x00FFFFFFu : 0xFFFF0000u;
            for (int from = 0; from < before_count; from++) {
                if ((used & (1u << from)) == 0 &&
                    (before_keys[from] & mask) == (after_keys[to] & mask)) {
                    found = from;
                    used |= (uint16_t)(1u << from);
                    any = true;
                    break;
                }
            }
        }
        matched[to] = (int8_t)found;
    }
    if (!any) {
        return designed;
    }
    for (int to = 0; to < after_count; to++) {
        int from = matched[to];
        for (int channel = 0; channel < EQUALIZER_CHANNELS; channel++) {
            EqualizerHistory next = {0};
            if (from >= 0) {
                next = old.history[channel][from];
                if (from == 0 && to > 0) {
                    next.x1 = scale_q15(next.x1, old.pre_gain);
                    next.x2 = scale_q15(next.x2, old.pre_gain);
                } else if (from > 0 && to == 0) {
                    next.x1 = old.history[channel][0].x1;
                    next.x2 = old.history[channel][0].x2;
                }
            } else {
                EqualizerHistory src =
                    to == 0 ? old.history[channel][0] : equalizer->history[channel][to - 1];
                next.x1 = to == 0 ? src.x1 : src.y1;
                next.x2 = to == 0 ? src.x2 : src.y2;
                next.y1 = to == 0 ? scale_q15(next.x1, equalizer->pre_gain) : next.x1;
                next.y2 = to == 0 ? scale_q15(next.x2, equalizer->pre_gain) : next.x2;
            }
            equalizer->history[channel][to] = next;
        }
    }
    return designed;
}
