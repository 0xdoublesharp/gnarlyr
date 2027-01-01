#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum UsbAudioCharging {
    USB_AUDIO_CHARGE_LIKE_PLAYER,
    USB_AUDIO_CHARGE_FULL,
    USB_AUDIO_CHARGE_80,
    USB_AUDIO_CHARGE_HOLD,
    USB_AUDIO_CHARGE_OFF,
    USB_AUDIO_CHARGE_COUNT
} UsbAudioCharging;

typedef enum UsbAudioBrightness {
    USB_AUDIO_BRIGHTNESS_LIKE_PLAYER,
    USB_AUDIO_BRIGHTNESS_LOW,
    USB_AUDIO_BRIGHTNESS_MEDIUM,
    USB_AUDIO_BRIGHTNESS_HIGH,
    USB_AUDIO_BRIGHTNESS_COUNT
} UsbAudioBrightness;

enum {
    USB_AUDIO_LOOK_COUNT = 5,
    USB_AUDIO_CHARGING_SHIFT = 3,
    USB_AUDIO_BRIGHTNESS_SHIFT = 6,
    USB_AUDIO_FIELD_MASK = 7
};

typedef struct UsbAudioChoices {
    uint8_t look;
    uint8_t charging;
    uint8_t brightness;
} UsbAudioChoices;

static inline UsbAudioChoices usb_audio_unpack(uint8_t stored)
{
    uint8_t look = stored & USB_AUDIO_FIELD_MASK;
    uint8_t charging = (stored >> USB_AUDIO_CHARGING_SHIFT) & USB_AUDIO_FIELD_MASK;
    return (UsbAudioChoices){.look = look < USB_AUDIO_LOOK_COUNT ? look : 0,
                             .charging = charging < USB_AUDIO_CHARGE_COUNT ? charging : 0,
                             .brightness = stored >> USB_AUDIO_BRIGHTNESS_SHIFT};
}

static inline bool usb_audio_same(UsbAudioChoices first, UsbAudioChoices second)
{
    return first.look == second.look && first.charging == second.charging &&
           first.brightness == second.brightness;
}

static inline uint8_t usb_audio_pack(uint8_t stored, UsbAudioChoices choices)
{
    if (usb_audio_same(usb_audio_unpack(stored), choices)) {
        return stored;
    }
    return (uint8_t)(choices.look | choices.charging << USB_AUDIO_CHARGING_SHIFT |
                     choices.brightness << USB_AUDIO_BRIGHTNESS_SHIFT);
}
