#include "device/usb_eq_filter.h"
#include "device/sample_clamp.h"

enum {
    HALF_CHANGE = USB_EQ_CHANGE_FRAMES / 2,
    LEVEL_BITS = 30,
    LEVEL_ONE = 1 << LEVEL_BITS,
    LEVEL_SLOPE = LEVEL_ONE / HALF_CHANGE,
    SAMPLE_SHIFT = 4,
    SAMPLE_HALF = 1 << (SAMPLE_SHIFT - 1),
    WORD_SHIFT = 8
};

static const uint32_t ERROR_HALF = UINT32_C(1) << 31;

typedef struct Fade {
    int32_t level;
    int32_t slope;
} Fade;

UsbEqBank *usb_eq_spare_bank(UsbEqFilter *filter)
{
    return &filter->banks[filter->current ^ 1u];
}

static void clear_slot(UsbEqFilter *filter, uint32_t slot)
{
    filter->states[slot][0] = (UsbEqState){.error = ERROR_HALF};
    filter->states[slot][1] = (UsbEqState){.error = ERROR_HALF};
}

void usb_eq_clear_states(UsbEqFilter *filter)
{
    for (uint32_t slot = 0; slot < USB_EQ_SLOTS; slot++) {
        clear_slot(filter, slot);
    }
}

void usb_eq_use_bank(UsbEqFilter *filter)
{
    filter->current ^= 1u;
    filter->gain = filter->banks[filter->current].gain;
    filter->passed = 0;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    filter->changing = false;
}

void usb_eq_change_bank(UsbEqFilter *filter)
{
    __atomic_thread_fence(__ATOMIC_RELEASE);
    filter->changing = true;
}

static __attribute__((noinline)) void load_block(UsbEqFilter *filter, const uint32_t *words,
                                                 uint32_t frames, int32_t slope)
{
    int32_t *left = filter->planes[0];
    int32_t *right = filter->planes[1];
    const uint32_t *end = words + USB_EQ_CHANNELS * frames;
    int32_t gain = filter->gain;
    while (words != end) {
        *left++ = (int32_t)(((int64_t)(int32_t)words[0] * gain) >> 32);
        *right++ = (int32_t)(((int64_t)(int32_t)words[1] * gain) >> 32);
        words += USB_EQ_CHANNELS;
        gain += slope;
    }
    filter->gain = gain;
}

static uint32_t output_word(int32_t value)
{
    return (uint32_t)sample_clamp_24((value + SAMPLE_HALF) >> SAMPLE_SHIFT) << WORD_SHIFT;
}

static __attribute__((noinline)) void store_block(const UsbEqFilter *filter, uint32_t *words,
                                                  uint32_t frames)
{
    const int32_t *left = filter->planes[0];
    const int32_t *right = filter->planes[1];
    const uint32_t *end = words + USB_EQ_CHANNELS * frames;
    while (words != end) {
        words[0] = output_word(*left++);
        words[1] = output_word(*right++);
        words += USB_EQ_CHANNELS;
    }
}

static void run_slot(UsbEqFilter *filter, uint32_t slot, const UsbEqSection *section,
                     uint32_t frames)
{
    usb_eq_kernel(section, &filter->states[slot][0], filter->planes[0], frames);
    usb_eq_kernel(section, &filter->states[slot][1], filter->planes[1], frames);
}

static void fade_plane(int32_t *wet, const int32_t *dry, uint32_t frames, Fade fade)
{
    int32_t level = fade.level;
    for (uint32_t index = 0; index < frames; index++) {
        int64_t change = (int64_t)(wet[index] - dry[index]) * level;
        wet[index] = dry[index] + (int32_t)(change >> LEVEL_BITS);
        level += fade.slope;
    }
}

static Fade fade_at(uint32_t passed)
{
    return passed < HALF_CHANGE
               ? (Fade){LEVEL_ONE - (int32_t)passed * LEVEL_SLOPE, -LEVEL_SLOPE}
               : (Fade){(int32_t)(passed - HALF_CHANGE) * LEVEL_SLOPE, LEVEL_SLOPE};
}

static void run_faded(UsbEqFilter *filter, uint32_t slot, const UsbEqSection *section,
                      uint32_t frames)
{
    for (uint32_t channel = 0; channel < USB_EQ_CHANNELS; channel++) {
        int32_t *plane = filter->planes[channel];
        for (uint32_t index = 0; index < frames; index++) {
            filter->dry[index] = plane[index];
        }
        usb_eq_kernel(section, &filter->states[slot][channel], plane, frames);
        fade_plane(plane, filter->dry, frames, fade_at(filter->passed));
    }
}

static int32_t between(int32_t from, int32_t to, uint32_t passed)
{
    return (int32_t)(from + ((int64_t)to - from) * (int32_t)passed / USB_EQ_CHANGE_FRAMES);
}

static UsbEqSection gliding(const UsbEqSection *from, const UsbEqSection *to, uint32_t passed)
{
    return (UsbEqSection){.newest = between(from->newest, to->newest, passed),
                          .oldest = between(from->oldest, to->oldest, passed),
                          .a1 = between(from->a1, to->a1, passed),
                          .a2 = between(from->a2, to->a2, passed),
                          .kind = to->kind};
}

static void change_slot(UsbEqFilter *filter, uint32_t slot, uint32_t frames)
{
    const UsbEqSection *from = &filter->banks[filter->current].sections[slot];
    const UsbEqSection *to = &filter->banks[filter->current ^ 1u].sections[slot];
    if (from->kind == to->kind) {
        UsbEqSection section = gliding(from, to, filter->passed);
        run_slot(filter, slot, &section, frames);
        return;
    }
    if (filter->passed == HALF_CHANGE) {
        clear_slot(filter, slot);
    }
    run_faded(filter, slot, filter->passed < HALF_CHANGE ? from : to, frames);
}

static uint32_t change_block(UsbEqFilter *filter, uint32_t *words, uint32_t frames)
{
    uint32_t limit = USB_EQ_RAMP_FRAMES - filter->passed % USB_EQ_RAMP_FRAMES;
    uint32_t count = frames < limit ? frames : limit;
    int32_t left = (int32_t)(USB_EQ_CHANGE_FRAMES - filter->passed);
    load_block(filter, words, count, (usb_eq_spare_bank(filter)->gain - filter->gain) / left);
    for (uint32_t slot = 0; slot < USB_EQ_SLOTS; slot++) {
        change_slot(filter, slot, count);
    }
    store_block(filter, words, count);
    filter->passed += count;
    if (filter->passed == USB_EQ_CHANGE_FRAMES) {
        usb_eq_use_bank(filter);
    }
    return count;
}

static uint32_t steady_block(UsbEqFilter *filter, uint32_t *words, uint32_t frames)
{
    uint32_t count = frames < USB_EQ_BLOCK_FRAMES ? frames : USB_EQ_BLOCK_FRAMES;
    load_block(filter, words, count, 0);
    for (uint32_t slot = 0; slot < USB_EQ_SLOTS; slot++) {
        run_slot(filter, slot, &filter->banks[filter->current].sections[slot], count);
    }
    store_block(filter, words, count);
    return count;
}

void usb_eq_filter_block(UsbEqFilter *filter, uint32_t *words, uint32_t frames)
{
    while (frames != 0) {
        uint32_t count = filter->changing ? change_block(filter, words, frames)
                                          : steady_block(filter, words, frames);
        words += USB_EQ_CHANNELS * count;
        frames -= count;
    }
}
