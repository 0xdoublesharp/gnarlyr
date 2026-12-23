#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "device/msc.h"
#include "emmc.h"

enum {
    USB_CARD_INTERNAL = 0,
    USB_CARD_SD = 1,
    USB_CARD_COUNT = 2,
    USB_CARD_FAST_INTERNAL = 1u << USB_CARD_INTERNAL,
    USB_CARD_FAST_SD = 1u << USB_CARD_SD
};

extern const MscStream USB_CARD_STREAM;

typedef struct UsbCardSpeed {
    uint8_t fast;
    uint8_t fallbacks;
    uint16_t fifo_words[USB_CARD_COUNT];
    uint32_t hcon[USB_CARD_COUNT];
} UsbCardSpeed;

void usb_card_prepare(const EmmcInfo *internal);
void usb_card_start_sd(void);
void usb_card_resume(uint8_t fast);
void usb_card_speed_up(bool internal_ready);
uint8_t usb_card_speed_down(void);
void usb_card_clear_fast(uint8_t lun);
bool usb_card_slow_down(uint8_t lun);
const UsbCardSpeed *usb_card_speed(void);
