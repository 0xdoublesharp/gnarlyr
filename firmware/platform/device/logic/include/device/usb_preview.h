#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
    USB_PREVIEW_REPORT_BYTES = 4,
    USB_PREVIEW_TIMEOUT_MS = 5000
};

typedef struct UsbPreview {
    uint32_t deadline;
    uint8_t baseline;
    uint8_t desired;
    uint8_t applied;
    uint8_t token;
    uint8_t accepted_sequence;
    uint8_t applied_sequence;
    uint8_t eject_request;
} UsbPreview;

void usb_preview_init(UsbPreview *preview, uint8_t baseline);
bool usb_preview_request(UsbPreview *preview, const uint8_t report[USB_PREVIEW_REPORT_BYTES],
                         uint32_t now);
void usb_preview_expire(UsbPreview *preview, uint32_t now);
void usb_preview_cancel(UsbPreview *preview);
void usb_preview_report(const UsbPreview *preview, uint8_t report[USB_PREVIEW_REPORT_BYTES]);
uint8_t usb_preview_apply(UsbPreview *preview);
