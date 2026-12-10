#include "device/usb_preview.h"

#include "core/deadline.h"
#include "core/seam.h"

enum {
    VERSION = 1,
    EJECT_STATUS = 2,
    BRIGHTNESS = 0x10,
    BEGIN = 1,
    SET = 2,
    END = 3,
    KEEPALIVE = 4,
    LOWEST = 1,
    HIGHEST = 10
};

static bool level_valid(uint8_t level)
{
    return level >= LOWEST && level <= HIGHEST;
}

void usb_preview_init(UsbPreview *preview, uint8_t baseline)
{
    uint8_t level = level_valid(baseline) ? baseline : 0;
    *preview = (UsbPreview){.baseline = level, .desired = level, .applied = level};
}

void usb_preview_cancel(UsbPreview *preview)
{
    preview->token = 0;
    preview->accepted_sequence = 0;
    preview->desired = preview->baseline;
}

void usb_preview_expire(UsbPreview *preview, uint32_t now)
{
    if (preview->token != 0 && deadline_reached(now, preview->deadline)) {
        usb_preview_cancel(preview);
    }
}

static bool accept(UsbPreview *preview, const uint8_t *report)
{
    uint8_t op = report[0], token = report[1], sequence = report[2], value = report[3];
    if (token == 0 || (op != SET && (sequence != 0 || value != 0))) {
        return false;
    }
    if (op == BEGIN) {
        if (preview->token != 0 || preview->applied != preview->baseline) {
            return false;
        }
        preview->token = token;
        preview->applied_sequence = 0;
        return true;
    }
    if (token != preview->token) {
        return false;
    }
    if (op == SET && sequence > preview->accepted_sequence && level_valid(value)) {
        preview->accepted_sequence = sequence;
        preview->desired = value;
        return true;
    }
    if (op == END) {
        usb_preview_cancel(preview);
    }
    return op == END || op == KEEPALIVE;
}

bool usb_preview_request(UsbPreview *preview, const uint8_t report[USB_PREVIEW_REPORT_BYTES],
                         uint32_t now)
{
    usb_preview_expire(preview, now);
    if (preview->baseline == 0 || !accept(preview, report)) {
        return false;
    }
    preview->deadline = now + USB_PREVIEW_TIMEOUT_MS;
    return true;
}

void usb_preview_report(const UsbPreview *preview, uint8_t report[USB_PREVIEW_REPORT_BYTES])
{
    uint8_t eject = preview->token == 0 ? preview->eject_request : 0;
    report[0] = eject != 0 ? EJECT_STATUS : VERSION;
    report[1] = BRIGHTNESS | preview->applied;
    report[2] = preview->token;
    report[3] = preview->token != 0 ? preview->applied_sequence : eject;
}

CORE_SEAM uint8_t usb_preview_apply(UsbPreview *preview)
{
    preview->applied_sequence = preview->accepted_sequence;
    if (preview->applied == preview->desired) {
        return 0;
    }
    preview->applied = preview->desired;
    return preview->applied;
}
