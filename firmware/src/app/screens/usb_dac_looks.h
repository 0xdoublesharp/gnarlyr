#pragma once

#include "usb_dac_motion.h"
#include "usb_dac_plan.h"

typedef enum UsbDacInk {
    USB_DAC_INK_UNLIT,
    USB_DAC_INK_LIT,
    USB_DAC_INK_HOT
} UsbDacInk;

typedef struct UsbDacStrip {
    Rect cell;
    int pitch;
    int count;
    bool upright;
} UsbDacStrip;

typedef struct UsbDacArc {
    Point middle;
    int radius;
    int half;
    int turn;
    Color ink;
    Color red;
} UsbDacArc;

void usb_dac_arc_draw(Canvas *canvas, const UsbDacArc *arc);
void usb_dac_look_draw(const UsbPainter *painter);
Color usb_dac_light_of(const ThemeColors *colors);
void usb_dac_dial_draw(const UsbPainter *painter, Rect face, int side);
Rect usb_dac_needle_area(Rect face, int row, int before, int after);
int usb_dac_needle_of(int32_t position);
UsbDacStrip usb_dac_bar_strip(const Theme *theme, Rect row);
UsbDacStrip usb_dac_band_strip(Rect face, int band);
Rect usb_dac_strip_cells(const UsbDacStrip *strip, int first, int last);
UsbDacInk usb_dac_strip_ink(const UsbDacStrip *strip, int index, uint8_t level, uint8_t peak);
Rect usb_dac_strip_change(const UsbDacStrip *strip, uint8_t before, uint8_t after);
