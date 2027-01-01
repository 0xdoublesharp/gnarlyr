#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "hal/audio.h"

enum {
    USB_EQ_SLOTS = HAL_AUDIO_EQUALIZER_BANDS,
    USB_EQ_CHANNELS = 2,
    USB_EQ_UNROLL = 4,
    USB_EQ_BLOCK_FRAMES = 96,
    USB_EQ_RAMP_FRAMES = 32,
    USB_EQ_CHANGE_FRAMES = 2048,
    USB_EQ_CYCLES_PER_SECOND = 140000000
};

typedef enum UsbEqKind {
    USB_EQ_NONE,
    USB_EQ_PEAK,
    USB_EQ_LOW_SHELF,
    USB_EQ_HIGH_SHELF
} UsbEqKind;

typedef struct UsbEqSection {
    int32_t newest;
    int32_t oldest;
    int32_t a1;
    int32_t a2;
    uint32_t kind;
} UsbEqSection;

typedef struct UsbEqState {
    int32_t x1;
    int32_t x2;
    int32_t d1;
    int32_t d2;
    uint32_t error;
} UsbEqState;

typedef struct UsbEqBank {
    UsbEqSection sections[USB_EQ_SLOTS];
    int32_t gain;
} UsbEqBank;

typedef struct UsbEqFilter {
    UsbEqBank banks[2];
    UsbEqState states[USB_EQ_SLOTS][USB_EQ_CHANNELS];
    int32_t planes[USB_EQ_CHANNELS][USB_EQ_BLOCK_FRAMES];
    int32_t dry[USB_EQ_RAMP_FRAMES];
    int32_t gain;
    uint32_t current;
    uint32_t passed;
    volatile bool changing;
} UsbEqFilter;

bool usb_eq_design(UsbEqBank *bank, const HalAudioEqualizer *curve, uint32_t rate);
uint32_t usb_eq_frame_cycles(const UsbEqBank *bank);
UsbEqBank *usb_eq_spare_bank(UsbEqFilter *filter);
void usb_eq_use_bank(UsbEqFilter *filter);
void usb_eq_change_bank(UsbEqFilter *filter);
void usb_eq_clear_states(UsbEqFilter *filter);
void usb_eq_filter_block(UsbEqFilter *filter, uint32_t *words, uint32_t frames);

void usb_eq_kernel(const UsbEqSection *section, UsbEqState *state, int32_t *samples,
                   uint32_t frames);
