#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
    USB_LEAVE_HOLD_MS = 1000,
    USB_LEAVE_FORCE_MS = 3000,
    USB_LEAVE_WAIT_MS = 15000,
    USB_LEAVE_GRACE_MS = 2000,
    USB_LEAVE_GONE_MS = 500
};

typedef enum UsbLeaveState {
    USB_LEAVE_SERVING,
    USB_LEAVE_WAITING,
    USB_LEAVE_TIMED_OUT,
    USB_LEAVE_REMOVING,
    USB_LEAVE_EJECTED,
    USB_LEAVE_FORCED
} UsbLeaveState;

typedef struct UsbLeave {
    uint8_t state;
    bool holding;
    uint8_t request;
    uint32_t pressed_ms;
    uint32_t held_ms;
    uint32_t since_ms;
} UsbLeave;

typedef struct UsbLeaveNow {
    uint32_t now_ms;
    bool quiet;
    bool refused;
    bool mounted;
    bool gone;
    bool at_risk;
} UsbLeaveNow;

typedef struct UsbPresence {
    uint32_t seen_ms;
    uint16_t frame;
    bool gone;
} UsbPresence;

void usb_leave_key(UsbLeave *leave, bool pressed, uint32_t now_ms);
UsbLeaveState usb_leave_step(UsbLeave *leave, UsbLeaveNow now);
UsbLeaveState usb_leave_lost(UsbLeave *leave, bool at_risk, uint32_t now_ms);
bool usb_leave_forcing(const UsbLeave *leave);
bool usb_presence_follow(UsbPresence *presence, bool configured, uint16_t frame, uint32_t now_ms);
