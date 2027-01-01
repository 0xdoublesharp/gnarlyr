#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "core/parametric.h"
#include "hal/audio.h"

enum {
    USB_LIVE_EQ_REPORT_ID = 2,
    USB_LIVE_EQ_REPORT_BYTES = 64,
    USB_LIVE_EQ_VERSION = 1,
    USB_LIVE_EQ_TIMEOUT_MS = 5000,
    USB_LIVE_EQ_LARGEST_GAIN = 20
};

typedef enum UsbLiveEqCommand {
    USB_LIVE_EQ_SET = 1,
    USB_LIVE_EQ_KEEP = 2,
    USB_LIVE_EQ_END = 3,
    USB_LIVE_EQ_DRIVE = 4
} UsbLiveEqCommand;

typedef enum UsbLiveEqFlag {
    USB_LIVE_EQ_STREAMING = 1,
    USB_LIVE_EQ_DOP = 2,
    USB_LIVE_EQ_HEARD = 4
} UsbLiveEqFlag;

typedef struct UsbLiveEqReply {
    uint8_t id;
    uint8_t version;
    uint8_t board;
    uint8_t token;
    uint16_t sequence;
    uint8_t flags;
    uint8_t filters;
    uint32_t rate;
    uint8_t left_out;
    uint8_t unused[USB_LIVE_EQ_REPORT_BYTES - 13];
} UsbLiveEqReply;

_Static_assert(sizeof(UsbLiveEqReply) == USB_LIVE_EQ_REPORT_BYTES, "the reply is one report");

typedef struct UsbLiveEq {
    UsbLiveEqReply reply;
    bool refreshed;
    bool changed;
    bool drive;
    bool is_parametric;
    int8_t gains[HAL_AUDIO_EQUALIZER_BANDS];
    ParametricEq parametric;
} UsbLiveEq;

void usb_live_eq_init(UsbLiveEq *live);
bool usb_live_eq_receive(UsbLiveEq *live, const uint8_t *report);

static inline void usb_live_eq_end(UsbLiveEq *live)
{
    live->changed |= live->reply.token != 0;
    live->reply.token = 0;
    live->reply.sequence = 0;
}
