#include "device/equalizer.h"
#include "core/seam.h"
#include "device/sample_clamp.h"

#if !defined(ECHO_DEVICE_MODULE)
#include <string.h>
#endif

enum {
    SAMPLE_SHIFT = 8,
    INTERMEDIATE_SHIFT = 2,
    ERROR_SHIFT = 4,
    COEFFICIENT_ONE = INT32_C(1) << EQUALIZER_COEFFICIENT_BITS,
    Q30_LIMIT = COEFFICIENT_ONE * 2
};

_Static_assert(EQUALIZER_CHANNELS == 2, "equalizer unpack assumes stereo frames");

typedef struct EqualizerSpan {
    const int32_t *source;
    int32_t *dest;
    uint32_t frames;
} EqualizerSpan;

static const uint32_t ERROR_MASK = (UINT32_C(1) << EQUALIZER_COEFFICIENT_BITS) - 1;

static bool in_q30_range(int32_t value)
{
    return value > -Q30_LIMIT && value < Q30_LIMIT;
}

static bool is_q30_peaking(const EqualizerSection *section)
{
    return in_q30_range(section->a1) && in_q30_range(section->a2) &&
           section->b0 > -COEFFICIENT_ONE && section->b0 < 3 * COEFFICIENT_ONE &&
           section->b1 == -section->a1 &&
           (int64_t)section->b0 + section->b2 + section->a2 == COEFFICIENT_ONE;
}

static bool is_q30_general(const EqualizerSection *section)
{
    return in_q30_range(section->b0) && in_q30_range(section->b1) && in_q30_range(section->b2) &&
           in_q30_range(section->a1) && in_q30_range(section->a2);
}

static inline __attribute__((always_inline)) int32_t load_q2(const int32_t *sample, int index,
                                                             bool first)
{
    return first ? (int32_t)((uint32_t)(sample[index] >> SAMPLE_SHIFT) << INTERMEDIATE_SHIFT)
                 : sample[index];
}

static inline __attribute__((always_inline)) void
run_peaking_q30_body(const EqualizerSection *section, EqualizerHistory *history,
                     const EqualizerSpan *span, bool first, bool last)
{
    int32_t g = (int32_t)((uint32_t)(section->b0 - COEFFICIENT_ONE) << INTERMEDIATE_SHIFT);
    int32_t a1 = (int32_t)((uint32_t)section->a1 << INTERMEDIATE_SHIFT);
    int32_t a2 = (int32_t)((uint32_t)section->a2 << INTERMEDIATE_SHIFT);
    int32_t x1 = (int32_t)((uint32_t)history->x1 << INTERMEDIATE_SHIFT);
    int32_t x2 = (int32_t)((uint32_t)history->x2 << INTERMEDIATE_SHIFT);
    int32_t d1 = (int32_t)((uint32_t)(history->y1 - history->x1) << INTERMEDIATE_SHIFT);
    int32_t d2 = (int32_t)((uint32_t)(history->y2 - history->x2) << INTERMEDIATE_SHIFT);
    uint32_t error = history->error << ERROR_SHIFT;
    const int32_t *in = span->source;
    int32_t *out = span->dest;
    uint32_t frames = span->frames;
    for (uint32_t pairs = frames >> 1; pairs > 0; pairs--) {
        int32_t x0 = load_q2(in, 0, first);
        int64_t sum = (int64_t)error + (int64_t)g * (x0 - x2) + (int64_t)a1 * d1 + (int64_t)a2 * d2;
        error = (uint32_t)sum;
        x2 = x0;
        if (last) {
            int32_t y0 = sample_clamp_24((x0 >> INTERMEDIATE_SHIFT) + (int32_t)(sum >> 32));
            out[0] = (int32_t)((uint32_t)y0 << SAMPLE_SHIFT);
            d2 = (int32_t)((uint32_t)y0 << INTERMEDIATE_SHIFT) - x0;
        } else {
            d2 = (int32_t)((uint32_t)(int32_t)(sum >> 32) << INTERMEDIATE_SHIFT);
            out[0] = x0 + d2;
        }

        int32_t x_next = load_q2(in, EQUALIZER_CHANNELS, first);
        sum = (int64_t)error + (int64_t)g * (x_next - x1) + (int64_t)a1 * d2 + (int64_t)a2 * d1;
        error = (uint32_t)sum;
        x1 = x_next;
        if (last) {
            int32_t y_next = sample_clamp_24((x_next >> INTERMEDIATE_SHIFT) + (int32_t)(sum >> 32));
            out[EQUALIZER_CHANNELS] = (int32_t)((uint32_t)y_next << SAMPLE_SHIFT);
            d1 = (int32_t)((uint32_t)y_next << INTERMEDIATE_SHIFT) - x_next;
        } else {
            d1 = (int32_t)((uint32_t)(int32_t)(sum >> 32) << INTERMEDIATE_SHIFT);
            out[EQUALIZER_CHANNELS] = x_next + d1;
        }
        in += 2 * EQUALIZER_CHANNELS;
        out += 2 * EQUALIZER_CHANNELS;
    }
    if ((frames & 1u) != 0) {
        int32_t x0 = load_q2(in, 0, first);
        int64_t sum = (int64_t)error + (int64_t)g * (x0 - x2) + (int64_t)a1 * d1 + (int64_t)a2 * d2;
        error = (uint32_t)sum;
        x2 = x1;
        x1 = x0;
        d2 = d1;
        if (last) {
            int32_t y0 = sample_clamp_24((x0 >> INTERMEDIATE_SHIFT) + (int32_t)(sum >> 32));
            out[0] = (int32_t)((uint32_t)y0 << SAMPLE_SHIFT);
            d1 = (int32_t)((uint32_t)y0 << INTERMEDIATE_SHIFT) - x0;
        } else {
            d1 = (int32_t)((uint32_t)(int32_t)(sum >> 32) << INTERMEDIATE_SHIFT);
            out[0] = x0 + d1;
        }
    }
    *history = (EqualizerHistory){x1 >> INTERMEDIATE_SHIFT, x2 >> INTERMEDIATE_SHIFT,
                                  (x1 + d1) >> INTERMEDIATE_SHIFT, (x2 + d2) >> INTERMEDIATE_SHIFT,
                                  error >> ERROR_SHIFT};
}

static inline __attribute__((always_inline)) void
run_general_q30_body(const EqualizerSection *section, EqualizerHistory *history,
                     const EqualizerSpan *span, bool first, bool last)
{
    int32_t b0 = (int32_t)((uint32_t)section->b0 << INTERMEDIATE_SHIFT);
    int32_t b1 = (int32_t)((uint32_t)section->b1 << INTERMEDIATE_SHIFT);
    int32_t b2 = (int32_t)((uint32_t)section->b2 << INTERMEDIATE_SHIFT);
    int32_t a1 = (int32_t)((uint32_t)section->a1 << INTERMEDIATE_SHIFT);
    int32_t a2 = (int32_t)((uint32_t)section->a2 << INTERMEDIATE_SHIFT);
    int32_t x1 = (int32_t)((uint32_t)history->x1 << INTERMEDIATE_SHIFT);
    int32_t x2 = (int32_t)((uint32_t)history->x2 << INTERMEDIATE_SHIFT);
    int32_t y1 = (int32_t)((uint32_t)history->y1 << INTERMEDIATE_SHIFT);
    int32_t y2 = (int32_t)((uint32_t)history->y2 << INTERMEDIATE_SHIFT);
    uint32_t error = history->error << ERROR_SHIFT;
    const int32_t *in = span->source;
    int32_t *out = span->dest;
    uint32_t frames = span->frames;
    for (uint32_t pairs = frames >> 1; pairs > 0; pairs--) {
        int32_t x0 = load_q2(in, 0, first);
        int64_t sum = (int64_t)error + (int64_t)b0 * x0 + (int64_t)b1 * x1 + (int64_t)b2 * x2 +
                      (int64_t)a1 * y1 + (int64_t)a2 * y2;
        error = (uint32_t)sum;
        x2 = x0;
        if (last) {
            int32_t y0 = sample_clamp_24((int32_t)(sum >> 32));
            out[0] = (int32_t)((uint32_t)y0 << SAMPLE_SHIFT);
            y2 = (int32_t)((uint32_t)y0 << INTERMEDIATE_SHIFT);
        } else {
            y2 = (int32_t)((uint32_t)(int32_t)(sum >> 32) << INTERMEDIATE_SHIFT);
            out[0] = y2;
        }

        int32_t x_next = load_q2(in, EQUALIZER_CHANNELS, first);
        sum = (int64_t)error + (int64_t)b0 * x_next + (int64_t)b1 * x2 + (int64_t)b2 * x1 +
              (int64_t)a1 * y2 + (int64_t)a2 * y1;
        error = (uint32_t)sum;
        x1 = x_next;
        if (last) {
            int32_t y_next = sample_clamp_24((int32_t)(sum >> 32));
            out[EQUALIZER_CHANNELS] = (int32_t)((uint32_t)y_next << SAMPLE_SHIFT);
            y1 = (int32_t)((uint32_t)y_next << INTERMEDIATE_SHIFT);
        } else {
            y1 = (int32_t)((uint32_t)(int32_t)(sum >> 32) << INTERMEDIATE_SHIFT);
            out[EQUALIZER_CHANNELS] = y1;
        }
        in += 2 * EQUALIZER_CHANNELS;
        out += 2 * EQUALIZER_CHANNELS;
    }
    if ((frames & 1u) != 0) {
        int32_t x0 = load_q2(in, 0, first);
        int64_t sum = (int64_t)error + (int64_t)b0 * x0 + (int64_t)b1 * x1 + (int64_t)b2 * x2 +
                      (int64_t)a1 * y1 + (int64_t)a2 * y2;
        error = (uint32_t)sum;
        x2 = x1;
        x1 = x0;
        y2 = y1;
        if (last) {
            int32_t y0 = sample_clamp_24((int32_t)(sum >> 32));
            out[0] = (int32_t)((uint32_t)y0 << SAMPLE_SHIFT);
            y1 = (int32_t)((uint32_t)y0 << INTERMEDIATE_SHIFT);
        } else {
            y1 = (int32_t)((uint32_t)(int32_t)(sum >> 32) << INTERMEDIATE_SHIFT);
            out[0] = y1;
        }
    }
    *history = (EqualizerHistory){x1 >> INTERMEDIATE_SHIFT, x2 >> INTERMEDIATE_SHIFT,
                                  y1 >> INTERMEDIATE_SHIFT, y2 >> INTERMEDIATE_SHIFT,
                                  error >> ERROR_SHIFT};
}

static inline __attribute__((always_inline)) void
run_general_q28_body(const EqualizerSection *section, EqualizerHistory *history,
                     const EqualizerSpan *span, bool first, bool last)
{
    int32_t b0 = section->b0;
    int32_t b1 = section->b1;
    int32_t b2 = section->b2;
    int32_t a1 = section->a1;
    int32_t a2 = section->a2;
    int32_t x1 = history->x1;
    int32_t x2 = history->x2;
    int32_t y1 = history->y1;
    int32_t y2 = history->y2;
    uint32_t error = history->error;
    int in_shift = first ? SAMPLE_SHIFT : INTERMEDIATE_SHIFT;
    int out_shift = last ? SAMPLE_SHIFT : INTERMEDIATE_SHIFT;
    const int32_t *in = span->source;
    int32_t *out = span->dest;
    for (uint32_t remaining = span->frames; remaining > 0; remaining--) {
        int32_t x0 = in[0] >> in_shift;
        int64_t sum = (int64_t)error + (int64_t)b0 * x0 + (int64_t)b1 * x1 + (int64_t)b2 * x2 +
                      (int64_t)a1 * y1 + (int64_t)a2 * y2;
        error = (uint32_t)sum & ERROR_MASK;
        int32_t y0 = sample_clamp_24((int32_t)(sum >> EQUALIZER_COEFFICIENT_BITS));
        out[0] = (int32_t)((uint32_t)y0 << out_shift);
        x2 = x1;
        x1 = x0;
        y2 = y1;
        y1 = y0;
        in += EQUALIZER_CHANNELS;
        out += EQUALIZER_CHANNELS;
    }
    *history = (EqualizerHistory){x1, x2, y1, y2, error};
}

static __attribute__((noinline)) void run_peaking_plain(const EqualizerSection *section,
                                                        EqualizerHistory *history, int32_t *samples,
                                                        uint32_t frames)
{
    EqualizerSpan span = {samples, samples, frames};
    run_peaking_q30_body(section, history, &span, false, false);
}

static __attribute__((noinline)) void run_peaking_out(const EqualizerSection *section,
                                                      EqualizerHistory *history, int32_t *samples,
                                                      uint32_t frames)
{
    EqualizerSpan span = {samples, samples, frames};
    run_peaking_q30_body(section, history, &span, false, true);
}

static __attribute__((noinline)) void run_general_plain(const EqualizerSection *section,
                                                        EqualizerHistory *history, int32_t *samples,
                                                        uint32_t frames)
{
    EqualizerSpan span = {samples, samples, frames};
    run_general_q30_body(section, history, &span, false, false);
}

static __attribute__((noinline)) void run_general_out(const EqualizerSection *section,
                                                      EqualizerHistory *history, int32_t *samples,
                                                      uint32_t frames)
{
    EqualizerSpan span = {samples, samples, frames};
    run_general_q30_body(section, history, &span, false, true);
}

static __attribute__((noinline)) void run_general_q28(const EqualizerSection *section,
                                                      EqualizerHistory *history, int32_t *samples,
                                                      uint32_t frames, bool last)
{
    EqualizerSpan span = {samples, samples, frames};
    run_general_q28_body(section, history, &span, false, last);
}

static void unpack_q2(int32_t *samples, uint32_t frames)
{
    for (uint32_t remaining = frames; remaining > 0; remaining--, samples += EQUALIZER_CHANNELS) {
        samples[0] = (int32_t)((uint32_t)(samples[0] >> SAMPLE_SHIFT) << INTERMEDIATE_SHIFT);
        samples[1] = (int32_t)((uint32_t)(samples[1] >> SAMPLE_SHIFT) << INTERMEDIATE_SHIFT);
    }
}

static void run_section(const EqualizerSection *section, EqualizerHistory *history,
                        int32_t *samples, uint32_t frames, bool last)
{
    if (is_q30_peaking(section)) {
        if (last) {
            run_peaking_out(section, history, samples, frames);
        } else {
            run_peaking_plain(section, history, samples, frames);
        }
        return;
    }
    if (is_q30_general(section)) {
        if (last) {
            run_general_out(section, history, samples, frames);
        } else {
            run_general_plain(section, history, samples, frames);
        }
        return;
    }
    run_general_q28(section, history, samples, frames, last);
}

CORE_SEAM void equalizer_run(Equalizer *equalizer, uint32_t *words, uint32_t frames)
{
    int count = equalizer->section_count;
    if (count <= 0 || frames == 0) {
        return;
    }
    int32_t *samples = (int32_t *)words;
    unpack_q2(samples, frames);
    for (int section = 0; section < count; section++) {
        bool last = section == count - 1;
        for (int channel = 0; channel < EQUALIZER_CHANNELS; channel++) {
            run_section(&equalizer->sections[section], &equalizer->history[channel][section],
                        samples + channel, frames, last);
        }
    }
}

#if !defined(ECHO_DEVICE_MODULE)
static __attribute__((noinline)) void run_peaking_copy_plain(const EqualizerSection *section,
                                                             EqualizerHistory *history,
                                                             const EqualizerSpan *span)
{
    run_peaking_q30_body(section, history, span, true, false);
}

static __attribute__((noinline)) void run_peaking_copy_out(const EqualizerSection *section,
                                                           EqualizerHistory *history,
                                                           const EqualizerSpan *span)
{
    run_peaking_q30_body(section, history, span, true, true);
}

static __attribute__((noinline)) void run_general_copy_plain(const EqualizerSection *section,
                                                             EqualizerHistory *history,
                                                             const EqualizerSpan *span)
{
    run_general_q30_body(section, history, span, true, false);
}

static __attribute__((noinline)) void run_general_copy_out(const EqualizerSection *section,
                                                           EqualizerHistory *history,
                                                           const EqualizerSpan *span)
{
    run_general_q30_body(section, history, span, true, true);
}

static __attribute__((noinline)) void run_general_q28_copy(const EqualizerSection *section,
                                                           EqualizerHistory *history,
                                                           const EqualizerSpan *span, bool last)
{
    run_general_q28_body(section, history, span, true, last);
}

static void run_first_copy(const EqualizerSection *section, EqualizerHistory *history,
                           const EqualizerSpan *span, bool last)
{
    if (is_q30_peaking(section)) {
        if (last) {
            run_peaking_copy_out(section, history, span);
        } else {
            run_peaking_copy_plain(section, history, span);
        }
        return;
    }
    if (is_q30_general(section)) {
        if (last) {
            run_general_copy_out(section, history, span);
        } else {
            run_general_copy_plain(section, history, span);
        }
        return;
    }
    run_general_q28_copy(section, history, span, last);
}

void equalizer_run_copy(Equalizer *equalizer, const uint32_t *given, uint32_t *made,
                        uint32_t frames)
{
    if (frames == 0) {
        return;
    }
    int count = equalizer->section_count;
    if (count <= 0) {
        if (made != given) {
            memcpy(made, given, (size_t)frames * EQUALIZER_CHANNELS * sizeof *made);
        }
        return;
    }
    const int32_t *source = (const int32_t *)given;
    int32_t *dest = (int32_t *)made;
    for (int channel = 0; channel < EQUALIZER_CHANNELS; channel++) {
        EqualizerSpan span = {source + channel, dest + channel, frames};
        run_first_copy(&equalizer->sections[0], &equalizer->history[channel][0], &span, count == 1);
    }
    for (int section = 1; section < count; section++) {
        bool last = section == count - 1;
        for (int channel = 0; channel < EQUALIZER_CHANNELS; channel++) {
            run_section(&equalizer->sections[section], &equalizer->history[channel][section],
                        dest + channel, frames, last);
        }
    }
}
#endif
