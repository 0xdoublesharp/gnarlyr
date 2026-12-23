#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "device/usb_eq_filter.h"

#define USB_EQ_RING_FRAMES 4096u

typedef enum UsbEqReply {
    USB_EQ_WORKING,
    USB_EQ_RUNNING,
    USB_EQ_FLAT
} UsbEqReply;

typedef struct UsbEqControl {
    uint32_t rate;
    uint32_t epoch;
    uint32_t first;
    uint32_t written;
    uint32_t sequence;
    uint32_t reply;
    uint32_t planned;
    uint32_t adopted;
    uint32_t done;
    HalAudioEqualizer curves[2];
    uint32_t left_out;
} UsbEqControl;

typedef struct UsbEqEngine {
    volatile UsbEqControl *control;
    uint32_t *ring;
    UsbEqFilter filter;
    uint32_t done;
    bool ready;
} UsbEqEngine;

typedef struct UsbEqLink {
    volatile UsbEqControl *control;
    const uint32_t *ring;
    uint32_t *output;
    uint32_t copied;
} UsbEqLink;

typedef struct UsbEqStream {
    uint32_t epoch;
    uint32_t first;
    uint32_t written;
} UsbEqStream;

bool usb_eq_engine_plan(UsbEqEngine *engine);
void usb_eq_engine_tick(UsbEqEngine *engine);
uint32_t usb_eq_engine_divider(const UsbEqEngine *engine);

void usb_eq_link_set_curve(volatile UsbEqControl *control, const HalAudioEqualizer *curve);
void usb_eq_link_publish(UsbEqLink *link, UsbEqStream stream);
void usb_eq_link_copy(UsbEqLink *link, uint32_t limit);
