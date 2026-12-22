#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
    USB_STALL_MS = 5000
};

typedef struct UsbStallSigns {
    bool owed;
    bool configured;
    bool described;
    uint32_t progress;
} UsbStallSigns;

typedef struct UsbStall {
    bool worked;
    uint32_t progress;
    uint32_t moved_ms;
} UsbStall;

bool usb_stall_due(UsbStall *stall, UsbStallSigns signs, uint32_t now_ms);
