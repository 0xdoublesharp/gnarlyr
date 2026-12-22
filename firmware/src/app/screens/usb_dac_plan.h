#pragma once

#include "usb_screen_parts.h"

enum {
    USB_DAC_WANDER = 17
};

typedef struct UsbDacPlan {
    Rect faces[USB_SCENE_CHANNELS];
    Rect figures;
    Rect status;
    Rect volume;
    Rect output;
    bool wide;
} UsbDacPlan;

UsbDacPlan usb_dac_plan(const Theme *theme, const UsbScreenLayout *layout, const UsbScene *scene);
uint8_t usb_dac_look_of(const UsbScene *scene);
uint32_t usb_dac_facts(const UsbScene *scene);
Rect usb_dac_fact_area(const UsbDacPlan *plan, bool volume);
