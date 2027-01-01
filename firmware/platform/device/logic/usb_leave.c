#include "device/usb_leave.h"

#include "core/deadline.h"
#include "core/seam.h"

static void enter(UsbLeave *leave, UsbLeaveState state, uint32_t now_ms)
{
    leave->state = (uint8_t)state;
    leave->since_ms = now_ms;
}

static bool awaiting(const UsbLeave *leave)
{
    return leave->state == USB_LEAVE_WAITING || leave->state == USB_LEAVE_TIMED_OUT;
}

CORE_SEAM void usb_leave_key(UsbLeave *leave, bool pressed, uint32_t now_ms)
{
    if (pressed) {
        leave->pressed_ms = now_ms;
    } else if (leave->holding) {
        leave->held_ms = now_ms - leave->pressed_ms;
        if (awaiting(leave) && leave->held_ms < USB_LEAVE_HOLD_MS) {
            enter(leave, USB_LEAVE_SERVING, now_ms);
        }
    }
    leave->holding = pressed;
}

bool usb_leave_forcing(const UsbLeave *leave)
{
    return leave->holding && deadline_reached(leave->pressed_ms, leave->since_ms);
}

static bool held_for(const UsbLeave *leave, uint32_t span_ms, uint32_t now_ms)
{
    return leave->holding ? deadline_elapsed(now_ms, leave->pressed_ms, span_ms)
                          : leave->held_ms >= span_ms;
}

static void serving(UsbLeave *leave, UsbLeaveNow now)
{
    if (held_for(leave, USB_LEAVE_HOLD_MS, now.now_ms)) {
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

static bool forced(const UsbLeave *leave, uint32_t now_ms)
{
    return deadline_reached(leave->pressed_ms, leave->since_ms) &&
           held_for(leave, USB_LEAVE_FORCE_MS, now_ms);
}

static void waiting(UsbLeave *leave, UsbLeaveNow now)
{
    if (now.quiet && !now.mounted) {
        enter(leave, USB_LEAVE_REMOVING, now.now_ms);
    } else if (forced(leave, now.now_ms)) {
        enter(leave, USB_LEAVE_FORCED, now.now_ms);
    } else if (leave->state == USB_LEAVE_WAITING && !usb_leave_forcing(leave) &&
               deadline_elapsed(now.now_ms, leave->since_ms, USB_LEAVE_WAIT_MS)) {
        leave->holding = false;
        enter(leave, USB_LEAVE_TIMED_OUT, now.now_ms);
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

static bool asked(const UsbLeave *leave, uint32_t now_ms)
{
    if (leave->state == USB_LEAVE_SERVING) {
        return held_for(leave, USB_LEAVE_HOLD_MS, now_ms);
    }
    return awaiting(leave) || leave->state == USB_LEAVE_REMOVING;
}

UsbLeaveState usb_leave_lost(UsbLeave *leave, bool at_risk, uint32_t now_ms)
{
    enter(leave, at_risk ? USB_LEAVE_FORCED : USB_LEAVE_EJECTED, now_ms);
    return (UsbLeaveState)leave->state;
}

static void advance(UsbLeave *leave, UsbLeaveNow now)
{
    if (now.gone && asked(leave, now.now_ms)) {
        (void)usb_leave_lost(leave, now.at_risk, now.now_ms);
    } else if (leave->state == USB_LEAVE_SERVING) {
        serving(leave, now);
    } else if (awaiting(leave)) {
        waiting(leave, now);
    } else if (leave->state == USB_LEAVE_REMOVING) {
        removing(leave, now);
    }
}

UsbLeaveState usb_leave_step(UsbLeave *leave, UsbLeaveNow now)
{
    advance(leave, now);
    leave->held_ms = 0;
    return (UsbLeaveState)leave->state;
}

bool usb_presence_follow(UsbPresence *presence, bool configured, uint16_t frame, uint32_t now_ms)
{
    if (configured && frame != presence->frame) {
        presence->seen_ms = now_ms;
    }
    presence->frame = frame;
    presence->gone = deadline_elapsed(now_ms, presence->seen_ms, USB_LEAVE_GONE_MS);
    return presence->gone;
}
