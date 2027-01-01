#include "device/usb_fallback.h"

#include "core/deadline.h"

void usb_fallback_start(UsbFallback *fallback, bool high_speed)
{
    *fallback = (UsbFallback){.watching = high_speed, .cause = USB_FALLBACK_NONE};
}

void usb_fallback_enumerated(UsbFallback *fallback, uint32_t now_ms)
{
    if (fallback->watching && !fallback->timing) {
        fallback->timing = true;
        fallback->started_ms = now_ms;
    }
}

static bool speed_failed(UsbFallback *fallback, UsbFallbackSigns signs, uint32_t now_ms)
{
    if (!fallback->timing) {
        return !fallback->fell_back && signs.resets >= USB_FALLBACK_RESETS;
    }
    if (signs.described && !signs.configured && signs.resets < USB_FALLBACK_RESETS) {
        fallback->started_ms = now_ms;
    }
    return deadline_elapsed(now_ms, fallback->started_ms, USB_FALLBACK_MS);
}

bool usb_fallback_due(UsbFallback *fallback, UsbFallbackSigns signs, uint32_t now_ms)
{
    bool works =
        signs.configured && (fallback->fell_back || signs.commands >= USB_FALLBACK_COMMANDS);
    if (works) {
        fallback->watching = false;
    }
    if (!fallback->watching || !speed_failed(fallback, signs, now_ms)) {
        return false;
    }
    if (fallback->fell_back) {
        fallback->watching = false;
        fallback->fell_back = false;
        return true;
    }
    fallback->cause = !fallback->timing  ? USB_FALLBACK_RESETS_ONLY
                      : signs.configured ? USB_FALLBACK_FEW_COMMANDS
                                         : USB_FALLBACK_NOT_CONFIGURED;
    fallback->commands = signs.commands;
    fallback->fell_back = true;
    fallback->timing = false;
    return true;
}
