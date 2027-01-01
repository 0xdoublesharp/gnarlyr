#pragma once

#include "gfx/canvas.h"

typedef struct UsbFigures {
    const char *text;
    int x;
    int top;
    int tall;
    Color ink;
} UsbFigures;

int usb_figures_width(const char *text, int tall);
void usb_figures_draw(Canvas *canvas, UsbFigures figures);
