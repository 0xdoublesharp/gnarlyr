#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum UsbPlugState {
    USB_PLUG_UNPLUGGED,
    USB_PLUG_SETTLING,
    USB_PLUG_LISTENING,
    USB_PLUG_SERVED
} UsbPlugState;

typedef enum UsbPlugAction {
    USB_PLUG_NOTHING,
    USB_PLUG_START,
    USB_PLUG_STOP
} UsbPlugAction;

typedef enum UsbPlugAnswer {
    USB_PLUG_ASK,
    USB_PLUG_STORAGE,
    USB_PLUG_CHARGE,
    USB_PLUG_DAC
} UsbPlugAnswer;

enum {
    USB_PLUG_STEADY_MS = 1000,
    USB_PLUG_LISTEN_TIMEOUT_MS = 15000,
    USB_PLUG_RAPID_DROP_MS = 2000,
    USB_PLUG_UNPLUG_RESET_MS = 2000,
    USB_PLUG_DROP_LIMIT = 3
};

typedef struct UsbPlug {
    UsbPlugState state;
    uint8_t rapid_drops;
    uint32_t since_ms;
} UsbPlug;

UsbPlugAction usb_plug_update(UsbPlug *plug, bool cable, uint32_t now_ms);
void usb_plug_started(UsbPlug *plug, bool listening);
void usb_plug_served(UsbPlug *plug);
void usb_plug_retry(UsbPlug *plug);
UsbPlugAction usb_plug_request(UsbPlug *plug, bool connect);
bool usb_plug_listens(UsbPlugAnswer answer, bool requested);
bool usb_plug_asks(UsbPlugAnswer answer, bool requested);
