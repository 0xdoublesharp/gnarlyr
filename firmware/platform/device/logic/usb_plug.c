#include "device/usb_plug.h"

#include "core/deadline.h"

static void reset_rapid_drops_if_idle(UsbPlug *plug, uint32_t now_ms)
{
    if (plug->rapid_drops != 0 &&
        deadline_elapsed(now_ms, plug->since_ms, USB_PLUG_UNPLUG_RESET_MS)) {
        plug->rapid_drops = 0;
    }
}

static UsbPlugAction leave(UsbPlug *plug, uint32_t now_ms)
{
    if (plug->state == USB_PLUG_UNPLUGGED) {
        reset_rapid_drops_if_idle(plug, now_ms);
        return USB_PLUG_NOTHING;
    }
    UsbPlugAction action = USB_PLUG_NOTHING;
    if (plug->state == USB_PLUG_LISTENING) {
        action = USB_PLUG_STOP;
        if (!deadline_elapsed(now_ms, plug->since_ms, USB_PLUG_RAPID_DROP_MS)) {
            if (plug->rapid_drops < USB_PLUG_DROP_LIMIT) {
                plug->rapid_drops++;
            }
        } else {
            plug->rapid_drops = 0;
        }
    }
    plug->state = USB_PLUG_UNPLUGGED;
    plug->since_ms = now_ms;
    return action;
}

UsbPlugAction usb_plug_update(UsbPlug *plug, bool cable, uint32_t now_ms)
{
    if (!cable) {
        return leave(plug, now_ms);
    }
    if (plug->state == USB_PLUG_UNPLUGGED) {
        reset_rapid_drops_if_idle(plug, now_ms);
        if (plug->rapid_drops >= USB_PLUG_DROP_LIMIT) {
            plug->state = USB_PLUG_SERVED;
            return USB_PLUG_NOTHING;
        }
        plug->state = USB_PLUG_SETTLING;
        plug->since_ms = now_ms;
    }
    if (plug->state == USB_PLUG_SETTLING &&
        deadline_elapsed(now_ms, plug->since_ms,
                         (uint32_t)USB_PLUG_STEADY_MS << plug->rapid_drops)) {
        plug->since_ms = now_ms;
        return USB_PLUG_START;
    }
    if (plug->state == USB_PLUG_LISTENING &&
        deadline_elapsed(now_ms, plug->since_ms, USB_PLUG_LISTEN_TIMEOUT_MS)) {
        plug->state = USB_PLUG_SERVED;
        plug->rapid_drops = 0;
        return USB_PLUG_STOP;
    }
    return USB_PLUG_NOTHING;
}

void usb_plug_started(UsbPlug *plug, bool listening)
{
    plug->state = listening ? USB_PLUG_LISTENING : USB_PLUG_SERVED;
    if (!listening) {
        plug->rapid_drops = 0;
    }
}

void usb_plug_served(UsbPlug *plug)
{
    plug->state = USB_PLUG_SERVED;
    plug->rapid_drops = 0;
}

void usb_plug_retry(UsbPlug *plug)
{
    plug->rapid_drops = 0;
    if (plug->state == USB_PLUG_SERVED) {
        plug->state = USB_PLUG_UNPLUGGED;
    }
}

UsbPlugAction usb_plug_request(UsbPlug *plug, bool connect)
{
    UsbPlugAction action = plug->state == USB_PLUG_LISTENING ? USB_PLUG_STOP : USB_PLUG_NOTHING;
    plug->state = connect ? USB_PLUG_UNPLUGGED : USB_PLUG_SERVED;
    plug->rapid_drops = 0;
    return action;
}

bool usb_plug_listens(UsbPlugAnswer answer, bool requested)
{
    return requested || answer != USB_PLUG_CHARGE;
}

bool usb_plug_asks(UsbPlugAnswer answer, bool requested)
{
    return !requested && answer == USB_PLUG_ASK;
}
