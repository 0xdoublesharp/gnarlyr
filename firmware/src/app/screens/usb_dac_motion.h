#pragma once

#include "playing_work.h"
#include "usb_dac_plan.h"

enum {
    USB_DAC_FACE_ROWS = 256,
    USB_DAC_NEEDLE_ROWS = 4
};

typedef struct UsbDacSpan {
    uint8_t first;
    uint8_t last;
} UsbDacSpan;

typedef struct UsbDacMotion {
    MeterState meter;
    Rect face;
    int16_t needles[USB_SCENE_CHANNELS];
    uint8_t look;
    uint8_t levels[USB_SCENE_CHANNELS];
    UsbDacSpan spans[2][USB_DAC_FACE_ROWS];
    union {
        AudioVisualWork audio;
        ScopeTrails scope;
    } work;
} UsbDacMotion;

typedef struct UsbDacTick {
    const UsbDacPlan *plan;
    const Theme *theme;
    const uint8_t *levels;
    AudioVisualBuffer audio;
    uint32_t elapsed_ms;
    uint32_t now_ms;
    void (*show)(const void *context, Rect face, Rect area);
    const void *context;
    uint8_t look;
} UsbDacTick;

void usb_dac_motion_take(UsbDacMotion *motion, uint8_t look);
void usb_dac_motion_step(UsbDacMotion *motion, const UsbDacTick *tick);
