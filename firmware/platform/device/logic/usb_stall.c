#include "device/usb_stall.h"

#include "core/deadline.h"

bool usb_stall_due(UsbStall *stall, UsbStallSigns signs, uint32_t now_ms)
{
    stall->worked |= signs.configured;
    bool dropped = !signs.configured && !signs.described;
    bool waiting = stall->worked && (signs.owed || dropped);
    if (!waiting || signs.progress != stall->progress) {
        stall->progress = signs.progress;
        stall->moved_ms = now_ms;
        return false;
    }
    if (!deadline_elapsed(now_ms, stall->moved_ms, USB_STALL_MS)) {
        return false;
    }
    stall->worked = false;
    return true;
}
