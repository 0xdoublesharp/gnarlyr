#include "device/usb_eq_filter.h"

#define ALWAYS_INLINE static inline __attribute__((always_inline))

typedef struct Poles {
    int32_t a1;
    int32_t a2;
    int32_t d1;
    int32_t d2;
    uint32_t error;
} Poles;

ALWAYS_INLINE int32_t twice(int32_t value)
{
    return (int32_t)((uint32_t)value << 1);
}

ALWAYS_INLINE Poles load_poles(const UsbEqSection *section, const UsbEqState *state)
{
    return (Poles){section->a1, section->a2, state->d1, state->d2, state->error};
}

ALWAYS_INLINE int32_t recurse(Poles *poles, int64_t sum)
{
    sum += (int64_t)poles->a1 * poles->d1;
    sum += (int64_t)poles->a2 * poles->d2;
    poles->error = (uint32_t)sum;
    poles->d2 = poles->d1;
    poles->d1 = (int32_t)((uint32_t)(int32_t)(sum >> 32) << 2);
    return poles->d1;
}

ALWAYS_INLINE int64_t begin(uint32_t error, int32_t gain, int32_t value)
{
#if defined(__ARM_ARCH_7M__)
    uint32_t low;
    int32_t high;
    __asm__("smull %0, %1, %2, %3" : "=&r"(low), "=&r"(high) : "r"(gain), "r"(value));
    __asm__("adds %0, %0, %2\n\tadc %1, %1, #0" : "+r"(low), "+r"(high) : "r"(error) : "cc");
    return (int64_t)((uint64_t)(uint32_t)high << 32 | low);
#else
    return (int64_t)error + (int64_t)gain * value;
#endif
}

ALWAYS_INLINE void step_peaks(Poles *poles, int32_t gain, int32_t *samples, int32_t *past)
{
    int32_t x0 = samples[0];
    int32_t x1 = samples[1];
    int32_t first = recurse(poles, begin(poles->error, gain, x0 - past[1]));
    int32_t second = recurse(poles, begin(poles->error, gain, x1 - past[0]));
    samples[0] = x0 + first;
    samples[1] = x1 + second;
    past[1] = x0;
    past[0] = x1;
}

ALWAYS_INLINE void step_shelf(Poles *poles, const int32_t *zeros, int32_t *sample, int32_t *past)
{
    int32_t x0 = *sample;
    int32_t change = twice(zeros[2] != 0 ? x0 + past[0] : x0 - past[0]);
    int64_t sum = begin(poles->error, zeros[0], change);
    sum += (int64_t)zeros[1] * past[1];
    past[0] = x0;
    past[1] = change;
    *sample = x0 + recurse(poles, sum);
}

ALWAYS_INLINE void store(UsbEqState *state, const Poles *poles, const int32_t *past)
{
    *state = (UsbEqState){past[0], past[1], poles->d1, poles->d2, poles->error};
}

static __attribute__((noinline)) void run_peak(const UsbEqSection *section, UsbEqState *state,
                                               int32_t *samples, const int32_t *end)
{
    Poles poles = load_poles(section, state);
    int32_t gain = twice(section->newest);
    int32_t past[2] = {state->x1, state->x2};
    do {
        step_peaks(&poles, gain, samples, past);
        step_peaks(&poles, gain, samples + 2, past);
        samples += USB_EQ_UNROLL;
    } while (samples != end);
    store(state, &poles, past);
}

ALWAYS_INLINE void run_shelf(const UsbEqSection *section, UsbEqState *state, int32_t *samples,
                             const int32_t *end, bool low)
{
    Poles poles = load_poles(section, state);
    const int32_t zeros[3] = {section->newest, low ? section->oldest : -section->oldest, low};
    int32_t older = low ? state->x1 + state->x2 : state->x1 - state->x2;
    int32_t past[2] = {state->x1, twice(older)};
    do {
        step_shelf(&poles, zeros, samples, past);
        step_shelf(&poles, zeros, samples + 1, past);
        step_shelf(&poles, zeros, samples + 2, past);
        step_shelf(&poles, zeros, samples + 3, past);
        samples += USB_EQ_UNROLL;
    } while (samples != end);
    int32_t change = past[1] / 2;
    past[1] = low ? change - past[0] : past[0] - change;
    store(state, &poles, past);
}

static __attribute__((noinline)) void run_low_shelf(const UsbEqSection *section, UsbEqState *state,
                                                    int32_t *samples, const int32_t *end)
{
    run_shelf(section, state, samples, end, true);
}

static __attribute__((noinline)) void run_high_shelf(const UsbEqSection *section, UsbEqState *state,
                                                     int32_t *samples, const int32_t *end)
{
    run_shelf(section, state, samples, end, false);
}

void usb_eq_kernel(const UsbEqSection *section, UsbEqState *state, int32_t *samples,
                   uint32_t frames)
{
    const int32_t *end = samples + frames;
    if (section->kind == USB_EQ_PEAK) {
        run_peak(section, state, samples, end);
    } else if (section->kind == USB_EQ_LOW_SHELF) {
        run_low_shelf(section, state, samples, end);
    } else if (section->kind == USB_EQ_HIGH_SHELF) {
        run_high_shelf(section, state, samples, end);
    }
}
