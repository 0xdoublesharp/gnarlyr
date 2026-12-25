#include "device/audio_resample.h"
#include "device/sample_clamp.h"

#include "audio_resample_table.h"

enum {
    FRACTION_BITS = 30,
    HISTORY_MASK = AUDIO_RESAMPLE_HISTORY - 1,
    TAPS = AUDIO_RESAMPLE_LEFT + AUDIO_RESAMPLE_RIGHT + 1,
    QUARTERS = 4,
    SAMPLE_SHIFT = 8
};

typedef struct Totals {
    int64_t sample[2];
} Totals;

static inline int32_t round_sample(int64_t value, int shift)
{
    return sample_clamp_24((int32_t)((value + (INT64_C(1) << (shift - 1))) >> shift));
}

__attribute__((noinline)) static int64_t fold_mono(const int32_t *first, const int32_t *last,
                                                   const int32_t *coefficients)
{
    int64_t total = 0;
    do {
        int32_t a = *first;
        int32_t b = *last;
        first += 2;
        last -= 2;
        total += (int64_t)*coefficients++ * (a + b);
    } while (first < last);
    return total;
}

/* Keep coefficient 32-bit and stop on first < last so M3 uses SMLAL with zero stack arguments. */
__attribute__((noinline)) static Totals fold_stereo(const int32_t *first, const int32_t *last,
                                                    const int32_t *coefficients)
{
    int64_t left = 0;
    int64_t right = 0;
    do {
        int32_t coefficient = *coefficients++;
        int32_t sum_left = first[0] + last[0];
        int32_t sum_right = first[1] + last[1];
        first += 2;
        last -= 2;
        left += (int64_t)coefficient * sum_left;
        right += (int64_t)coefficient * sum_right;
    } while (first < last);
    return (Totals){{left, right}};
}

/* Compute Q1/Q2/Q3 for one channel in a single 24-tap pass so 3 accumulators stay in registers. */
__attribute__((noinline)) static void quarters_and_half_channel(const int32_t *first,
                                                                const int32_t *last,
                                                                int32_t (*output)[2], int channel)
{
    const int32_t *half_coeff = RESAMPLE_HALF;
    const int32_t *sum_coeff = RESAMPLE_QUARTER_SUM;
    const int32_t *diff_coeff = RESAMPLE_QUARTER_DIFFERENCE;
    int64_t half_total = 0;
    int64_t sum_total = 0;
    int64_t diff_total = 0;
    do {
        int32_t a = *first;
        int32_t b = *last;
        first += 2;
        last -= 2;
        int32_t s = a + b;
        int32_t d = a - b;
        half_total += (int64_t)*half_coeff++ * s;
        sum_total += (int64_t)*sum_coeff++ * s;
        diff_total += (int64_t)*diff_coeff++ * d;
    } while (first < last);
    output[1][channel] = round_sample(sum_total + diff_total, FRACTION_BITS + 1);
    output[2][channel] = round_sample(half_total, FRACTION_BITS);
    output[3][channel] = round_sample(sum_total - diff_total, FRACTION_BITS + 1);
}

static void interpolate_mono(int32_t (*window)[2], uint32_t factor, int32_t (*output)[2])
{
    int64_t c = fold_mono(window[0], window[TAPS - 2], RESAMPLE_CENTRE);
    c += (int64_t)RESAMPLE_CENTRE[AUDIO_RESAMPLE_LEFT] * window[AUDIO_RESAMPLE_LEFT][0] +
         (int64_t)RESAMPLE_CENTRE[AUDIO_RESAMPLE_LEFT + 1] * window[TAPS - 1][0];
    int32_t c0 = round_sample(c, FRACTION_BITS);
    output[0][0] = c0;
    output[0][1] = c0;
    if (factor == QUARTERS) {
        quarters_and_half_channel(window[0], window[TAPS - 1], output, 0);
        output[1][1] = output[1][0];
        output[2][1] = output[2][0];
        output[3][1] = output[3][0];
        return;
    }
    int32_t h0 = round_sample(fold_mono(window[0], window[TAPS - 1], RESAMPLE_HALF), FRACTION_BITS);
    output[1][0] = h0;
    output[1][1] = h0;
}

static void interpolate_stereo(int32_t (*window)[2], uint32_t factor, int32_t (*output)[2])
{
    Totals centre = fold_stereo(window[0], window[TAPS - 2], RESAMPLE_CENTRE);
    for (int channel = 0; channel < 2; channel++) {
        int64_t total =
            centre.sample[channel] +
            (int64_t)RESAMPLE_CENTRE[AUDIO_RESAMPLE_LEFT] * window[AUDIO_RESAMPLE_LEFT][channel] +
            (int64_t)RESAMPLE_CENTRE[AUDIO_RESAMPLE_LEFT + 1] * window[TAPS - 1][channel];
        output[0][channel] = round_sample(total, FRACTION_BITS);
    }
    if (factor == QUARTERS) {
        quarters_and_half_channel(window[0], window[TAPS - 1], output, 0);
        quarters_and_half_channel(window[0] + 1, window[TAPS - 1] + 1, output, 1);
        return;
    }
    Totals half = fold_stereo(window[0], window[TAPS - 1], RESAMPLE_HALF);
    output[1][0] = round_sample(half.sample[0], FRACTION_BITS);
    output[1][1] = round_sample(half.sample[1], FRACTION_BITS);
}

static void interpolate_window(int32_t (*window)[2], uint32_t factor, bool stereo,
                               int32_t (*output)[2])
{
    if (!stereo) {
        interpolate_mono(window, factor, output);
    } else {
        interpolate_stereo(window, factor, output);
    }
}

__attribute__((noinline)) static void interpolate_tail(AudioResample *resample, uint32_t start,
                                                       uint64_t available)
{
    int32_t window[TAPS][2];
    for (uint32_t tap = 0; tap < TAPS; tap++) {
        bool present = tap < AUDIO_RESAMPLE_LEFT + available;
        window[tap][0] = present ? resample->history[start + tap][0] : 0;
        window[tap][1] = present ? resample->history[start + tap][1] : 0;
    }
    interpolate_window(window, resample->factor, resample->stereo, resample->output);
}

static void interpolate(AudioResample *resample)
{
    uint32_t start = ((uint32_t)resample->cursor - AUDIO_RESAMPLE_LEFT) & HISTORY_MASK;
    uint64_t available = resample->frames - resample->cursor;
    if (available > AUDIO_RESAMPLE_RIGHT) {
        interpolate_window(resample->history + start, resample->factor, resample->stereo,
                           resample->output);
        return;
    }
    interpolate_tail(resample, start, available);
}

static bool ready(const AudioResample *resample)
{
    return resample->factor != 0 && resample->cursor != resample->frames &&
           (resample->ended || resample->factor == 1 ||
            resample->frames - resample->cursor > AUDIO_RESAMPLE_RIGHT);
}

uint32_t audio_resample_render(AudioResample *resample, uint32_t *words, uint32_t frames)
{
    uint32_t *start = words;
    uint32_t *end = words + 2 * frames;
    while (words != end && ready(resample)) {
        int32_t (*phases)[2] = &resample->history[(uint32_t)resample->cursor & HISTORY_MASK];
        if (resample->factor > 1) {
            if (resample->phase == 0) {
                interpolate(resample);
            }
            phases = resample->output;
        }
        uint32_t phase = resample->phase;
        uint32_t last = resample->factor;
        for (; phase < last && words != end; phase++, words += 2) {
            words[0] = (uint32_t)phases[phase][0] << SAMPLE_SHIFT;
            words[1] = (uint32_t)phases[phase][1] << SAMPLE_SHIFT;
        }
        resample->phase = (uint8_t)(phase == last ? 0 : phase);
        resample->cursor += phase == last;
    }
    return (uint32_t)(words - start) / 2;
}
