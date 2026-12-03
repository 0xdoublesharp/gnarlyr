#include "device/usb_leave.h"

#include "core/deadline.h"
#include "core/seam.h"

static void enter(UsbLeave *leave, UsbLeaveState state, uint32_t now_ms)
{
    leave->state = (uint8_t)state;
    leave->since_ms = now_ms;
}

CORE_SEAM void usb_leave_key(UsbLeave *leave, bool pressed, uint32_t now_ms)
{
    if (pressed) {
        if (leave->state == USB_LEAVE_TIMED_OUT) {
            enter(leave, USB_LEAVE_SERVING, now_ms);
        }
        leave->pressed_ms = now_ms;
    } else if (leave->holding && leave->state == USB_LEAVE_WAITING &&
               !deadline_elapsed(now_ms, leave->pressed_ms, USB_LEAVE_HOLD_MS)) {
        enter(leave, USB_LEAVE_SERVING, now_ms);
    }
    leave->holding = pressed;
}

bool usb_leave_forcing(const UsbLeave *leave)
{
    return leave->holding && deadline_reached(leave->pressed_ms, leave->since_ms);
}

static bool held_for(const UsbLeave *leave, uint32_t from_ms, uint32_t span_ms, uint32_t now_ms)
{
    return leave->holding && deadline_elapsed(now_ms, from_ms, span_ms);
}

static void serving(UsbLeave *leave, UsbLeaveNow now)
{
    if (held_for(leave, leave->pressed_ms, USB_LEAVE_HOLD_MS, now.now_ms)) {
        if (now.quiet && !now.mounted) {
            enter(leave, USB_LEAVE_REMOVING, now.now_ms);
        } else {
            if (++leave->request == 0) {
                leave->request = 1;
            }
            enter(leave, USB_LEAVE_WAITING, now.now_ms);
        }
    }
}

static void waiting(UsbLeave *leave, UsbLeaveNow now)
{
    if (now.quiet && !now.mounted) {
        enter(leave, USB_LEAVE_REMOVING, now.now_ms);
    } else if (deadline_elapsed(now.now_ms, leave->since_ms, USB_LEAVE_WAIT_MS)) {
        leave->holding = false;
        enter(leave, USB_LEAVE_TIMED_OUT, now.now_ms);
    } else if (usb_leave_forcing(leave) &&
               deadline_elapsed(now.now_ms, leave->pressed_ms, USB_LEAVE_FORCE_MS)) {
        enter(leave, USB_LEAVE_FORCED, now.now_ms);
    }
}

static void removing(UsbLeave *leave, UsbLeaveNow now)
{
    if (now.refused) {
        enter(leave, USB_LEAVE_FORCED, now.now_ms);
    } else if (deadline_elapsed(now.now_ms, leave->since_ms, USB_LEAVE_GRACE_MS)) {
        enter(leave, USB_LEAVE_EJECTED, now.now_ms);
    }
}

UsbLeaveState usb_leave_step(UsbLeave *leave, UsbLeaveNow now)
{
    switch (leave->state) {
    case USB_LEAVE_SERVING:
        serving(leave, now);
        break;
    case USB_LEAVE_WAITING:
        waiting(leave, now);
        break;
    case USB_LEAVE_REMOVING:
        removing(leave, now);
        break;
    default:
        break;
    }
    return (UsbLeaveState)leave->state;
}
