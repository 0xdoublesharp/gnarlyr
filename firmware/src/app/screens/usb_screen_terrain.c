#include "gfx/wireframe.h"
#include "usb_screen_parts.h"

enum {
    TRACE_FLOOR = 1000,
    TRACE_HEADROOM_SHARE = 5,
    TRACE_DIM_STEPS = 5,
    TRACE_TICKS = 4,
    TRACE_TICK_HEIGHT = 3
};

static uint32_t trace_top(const UsbMeter *meter)
{
    uint32_t top = TRACE_FLOOR;
    for (int age = 0; age < meter->count; age++) {
        uint32_t total = usb_meter_rate(meter, USB_METER_READ, age);
        uint32_t written = usb_meter_rate(meter, USB_METER_WRITE, age);
        top = total > top ? total : top;
        top = written > top ? written : top;
    }
    return top + top / TRACE_HEADROOM_SHARE;
}

static WirePoint trace_point(Rect area, uint32_t rate, uint32_t top, int age)
{
    int x = (area.x + area.width - 1) * WIREFRAME_SUBPIXEL -
            age * (area.width - 1) * WIREFRAME_SUBPIXEL / (USB_METER_SAMPLES - 1);
    uint64_t rise = (uint64_t)rate * (uint32_t)(area.height - 1) * WIREFRAME_SUBPIXEL / top;
    return (WirePoint){x, (area.y + area.height - 1) * WIREFRAME_SUBPIXEL - (int)rise, 0};
}

static void draw_trace(const UsbPainter *painter, Rect area, UsbMeterDirection direction,
                       Color color)
{
    const UsbMeter *meter = &painter->scene->meter;
    uint32_t top = trace_top(meter);
    uint32_t was = usb_meter_rate(meter, direction, 0);
    WirePoint before = trace_point(area, was, top, 0);
    for (int age = 1; age < USB_METER_SAMPLES; age++) {
        uint32_t rate = usb_meter_rate(meter, direction, age);
        WirePoint point = trace_point(area, rate, top, age);
        if ((was | rate) != 0) {
            wireframe_line(painter->canvas, before, point, (WireStroke){color, UINT8_MAX});
        }
        before = point;
        was = rate;
    }
}

static Color trace_color(const UsbPainter *painter, Color lit)
{
    Color quiet = color_between(painter->theme->colors.backdrop_bottom, lit, 2, TRACE_DIM_STEPS);
    return painter->scene->busy ? lit : quiet;
}

void usb_screen_draw_graph(const UsbPainter *painter)
{
    Rect area = usb_screen_graph(painter->theme, &painter->layout);
    const ThemeColors *colors = &painter->theme->colors;
    int base = area.y + area.height - 1;
    canvas_fill_rect(painter->canvas, (Rect){area.x, base, area.width, 1}, colors->text_tertiary);
    for (int tick = 0; tick <= TRACE_TICKS; tick++) {
        int x = area.x + tick * (area.width - 1) / TRACE_TICKS;
        canvas_fill_rect(painter->canvas, (Rect){x, base - TRACE_TICK_HEIGHT, 1, TRACE_TICK_HEIGHT},
                         colors->divider);
    }
    Rect clip = painter->canvas->clip;
    painter->canvas->clip = rect_intersection(clip, area);
    draw_trace(painter, area, USB_METER_WRITE, trace_color(painter, colors->success));
    draw_trace(painter, area, USB_METER_READ, trace_color(painter, colors->accent));
    painter->canvas->clip = clip;
    usb_screen_service(painter->scene);
}
