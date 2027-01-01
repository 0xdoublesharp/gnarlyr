#include "core/parametric.h"

#include <string.h>

enum {
    UNITY_PRE_GAIN = 32768,
    IMPULSE_BITS = 28,
    IMPULSE_MIN_BITS = 8,
    IMPULSE_STEP_BITS = 4,
    IMPULSE_RATE = 48000,
    IMPULSE_BLOCK = 256,
    IMPULSE_CHUNK = 32,
    IMPULSE_BLOCKS = 16,
    WINDOW_BLOCKS = 4,
    QUICK_BLOCKS = 4,
    QUICK_WINDOW_BLOCKS = 2,
    SETTLED_SHARE = 1024,
    ROUNDING_SHARE = 128,
    TAIL_SHIFT = 12
};

static const int64_t IMPULSE_LIMIT = INT64_C(1) << 30;
static const int64_t COEFF_UNIT = INT64_C(1) << PARAMETRIC_BITS;

typedef struct ImpulseHistory {
    int32_t x1;
    int32_t x2;
    int32_t y1;
    int32_t y2;
    uint32_t error;
    uint64_t sum;
    uint64_t mark;
} ImpulseHistory;

static bool step_chunk(const ParametricSection *sections, ImpulseHistory *histories, int count,
                       int32_t *values)
{
    for (int index = 0; index < count; index++) {
        int32_t b0 = sections[index].b0;
        int32_t b1 = sections[index].b1;
        int32_t b2 = sections[index].b2;
        int32_t a1 = sections[index].a1;
        int32_t a2 = sections[index].a2;
        ImpulseHistory *h = &histories[index];
        int32_t x1 = h->x1;
        int32_t x2 = h->x2;
        int32_t y1 = h->y1;
        int32_t y2 = h->y2;
        uint32_t error = h->error;
        uint64_t sum = h->sum;
        for (int sample = 0; sample < IMPULSE_CHUNK; sample++) {
            int32_t x = values[sample];
            int64_t acc = (int64_t)b0 * x + (int64_t)b1 * x1 + (int64_t)b2 * x2 + (int64_t)a1 * y1 +
                          (int64_t)a2 * y2 + (int64_t)error;
            int64_t y = acc >> PARAMETRIC_BITS;
            if (((uint64_t)(y + IMPULSE_LIMIT) >> 31) != 0) {
                return false;
            }
            int32_t out = (int32_t)y;
            error = (uint32_t)acc & ((1u << PARAMETRIC_BITS) - 1);
            x2 = x1;
            x1 = x;
            y2 = y1;
            y1 = out;
            sum += (uint64_t)(out < 0 ? -out : out);
            values[sample] = out;
        }
        h->x1 = x1;
        h->x2 = x2;
        h->y1 = y1;
        h->y2 = y2;
        h->error = error;
        h->sum = sum;
    }
    return true;
}

static __attribute__((noinline)) int32_t smallest_pole_gap(const ParametricSection *sections,
                                                           int count)
{
    int32_t smallest = (int32_t)COEFF_UNIT;
    for (int index = 0; index < count; index++) {
        int32_t a1 = sections[index].a1;
        int32_t a2 = sections[index].a2;
        int32_t mag_a1 = a1 < 0 ? -a1 : a1;
        int64_t num = COEFF_UNIT - mag_a1 - a2;
        int64_t den = 2 * COEFF_UNIT - mag_a1;
        int32_t gap = (int64_t)a1 * a1 + 4 * (int64_t)a2 * COEFF_UNIT < 0
                          ? ((int32_t)COEFF_UNIT + a2) / 2
                          : (num > 0 && den > 0 ? (int32_t)(num * COEFF_UNIT / den) : 1);
        if (gap < smallest) {
            smallest = gap;
        }
    }
    return smallest > 0 ? smallest : 1;
}

static __attribute__((noinline)) uint32_t tail_ratio(int32_t smallest, uint32_t window)
{
    uint32_t base = (uint32_t)((int32_t)COEFF_UNIT - smallest);
    uint32_t power = (uint32_t)COEFF_UNIT;
    for (uint32_t exp = window; exp > 0; exp >>= 1) {
        if ((exp & 1u) != 0) {
            power = (uint32_t)(((uint64_t)power * base + (uint32_t)(COEFF_UNIT - 1)) >>
                               PARAMETRIC_BITS);
        }
        base = (uint32_t)(((uint64_t)base * base + (uint32_t)(COEFF_UNIT - 1)) >> PARAMETRIC_BITS);
    }
    uint32_t denom = power < (uint32_t)COEFF_UNIT ? (uint32_t)COEFF_UNIT - power : 1;
    uint64_t ratio = (((uint64_t)3 * power) << (TAIL_SHIFT - 1)) / denom;
    uint64_t cap = UINT64_C(1024) << TAIL_SHIFT;
    return (uint32_t)(ratio > cap ? cap : ratio);
}

uint16_t parametric_cascade_pre_gain(const ParametricSection *sections, int count, uint32_t rate,
                                     bool quick)
{
    if (count == 0) {
        return UNITY_PRE_GAIN;
    }
    uint32_t block = IMPULSE_BLOCK * ((rate + IMPULSE_RATE - 1) / IMPULSE_RATE);
    int32_t smallest = smallest_pole_gap(sections, count);
    uint32_t blocks = quick ? QUICK_BLOCKS : IMPULSE_BLOCKS;
    uint32_t window = quick ? QUICK_WINDOW_BLOCKS : WINDOW_BLOCKS;
    uint32_t need_quiet = (uint64_t)block * (uint64_t)smallest >= (uint64_t)COEFF_UNIT ? 1 : window;
    for (int bits = IMPULSE_BITS; bits >= IMPULSE_MIN_BITS; bits -= IMPULSE_STEP_BITS) {
        ImpulseHistory histories[PARAMETRIC_FILTERS];
        memset(histories, 0, (size_t)count * sizeof histories[0]);
        uint64_t total = 0;
        uint32_t quiet = 0;
        bool settled = false;
        bool ok = true;
        for (uint32_t step = 1; step <= blocks && ok; step++) {
            for (uint32_t frame = 0; frame < block; frame += IMPULSE_CHUNK) {
                int32_t chunk[IMPULSE_CHUNK];
                memset(chunk, 0, sizeof chunk);
                if (step == 1 && frame == 0) {
                    chunk[0] = INT32_C(1) << bits;
                }
                if (!step_chunk(sections, histories, count, chunk)) {
                    ok = false;
                    break;
                }
            }
            if (!ok) {
                break;
            }
            uint64_t before = total;
            total = 0;
            for (int index = 0; index < count; index++) {
                total += histories[index].sum;
                if (step == blocks - window) {
                    histories[index].mark = histories[index].sum;
                }
            }
            if (total - before < total / SETTLED_SHARE) {
                if (++quiet >= need_quiet) {
                    settled = true;
                    break;
                }
            } else {
                quiet = 0;
            }
        }
        if (!ok) {
            continue;
        }
        uint64_t unit = UINT64_C(1) << bits;
        uint64_t largest = unit;
        uint32_t ratio = settled ? 0 : tail_ratio(smallest, window * block) >> quick;
        for (int index = 0; index < count; index++) {
            uint64_t delta = histories[index].sum - histories[index].mark;
            uint64_t sum = ratio == 0 ? histories[index].sum
                                      : histories[index].sum + ((delta >> TAIL_SHIFT) + 1) * ratio;
            largest = sum > largest ? sum : largest;
        }
        return (uint16_t)((uint64_t)UNITY_PRE_GAIN * unit / (largest + largest / ROUNDING_SHARE));
    }
    return 0;
}
