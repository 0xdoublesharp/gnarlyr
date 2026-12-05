#include "core/parametric.h"

enum {
    UNITY_PRE_GAIN = 32768,
    IMPULSE_UNIT = 1 << 24,
    IMPULSE_LIMIT = 1 << 29,
    IMPULSE_RATE = 48000,
    IMPULSE_BLOCK = 256,
    IMPULSE_BLOCKS = 16,
    SETTLED_SHARE = 4096,
    ROUNDING_SHARE = 128
};

typedef struct ImpulseHistory {
    int32_t x1;
    int32_t x2;
    int32_t y1;
    int32_t y2;
    uint32_t error;
    uint64_t sum;
} ImpulseHistory;

static int32_t step_section(const ParametricSection *k, ImpulseHistory *h, int32_t x)
{
    int64_t sum = (int64_t)k->b0 * x + (int64_t)k->b1 * h->x1 + (int64_t)k->b2 * h->x2 +
                  (int64_t)k->a1 * h->y1 + (int64_t)k->a2 * h->y2 + h->error;
    int64_t y = sum >> PARAMETRIC_BITS;
    y = y > IMPULSE_LIMIT ? IMPULSE_LIMIT : y;
    y = y < -IMPULSE_LIMIT ? -IMPULSE_LIMIT : y;
    h->error = (uint32_t)sum & ((1u << PARAMETRIC_BITS) - 1);
    h->x2 = h->x1;
    h->x1 = x;
    h->y2 = h->y1;
    h->y1 = (int32_t)y;
    h->sum += (uint64_t)(y < 0 ? -y : y);
    return (int32_t)y;
}

static void step_cascade(const ParametricSection *sections, ImpulseHistory *histories, int count,
                         int32_t value)
{
    for (int index = 0; index < count; index++) {
        value = step_section(&sections[index], &histories[index], value);
    }
}

static uint64_t total_of(const ImpulseHistory *histories, int count, uint64_t *largest)
{
    uint64_t total = 0;
    for (int index = 0; index < count; index++) {
        uint64_t sum = histories[index].sum;
        total += sum;
        *largest = sum > *largest ? sum : *largest;
    }
    return total;
}

uint16_t parametric_cascade_pre_gain(const ParametricSection *sections, int count, uint32_t rate)
{
    if (count == 0) {
        return UNITY_PRE_GAIN;
    }
    ImpulseHistory histories[PARAMETRIC_FILTERS] = {0};
    uint32_t block = IMPULSE_BLOCK * ((rate + IMPULSE_RATE - 1) / IMPULSE_RATE);
    uint64_t largest = IMPULSE_UNIT;
    uint64_t total = 0;
    step_cascade(sections, histories, count, IMPULSE_UNIT);
    for (uint32_t frame = 1; frame <= IMPULSE_BLOCKS * block; frame++) {
        step_cascade(sections, histories, count, 0);
        if (frame % block == 0) {
            uint64_t before = total;
            total = total_of(histories, count, &largest);
            if (total - before < total / SETTLED_SHARE) {
                break;
            }
        }
    }
    return (uint16_t)((uint64_t)UNITY_PRE_GAIN * IMPULSE_UNIT /
                      (largest + largest / ROUNDING_SHARE));
}
