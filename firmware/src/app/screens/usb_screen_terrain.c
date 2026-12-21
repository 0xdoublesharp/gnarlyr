#include "core/i18n.h"
#include "gfx/wireframe.h"
#include "usb_screen_parts.h"

enum {
    TRACE_FLOOR = 1000,
    TRACE_HEADROOM_SHARE = 5,
    TRACE_DIM_STEPS = 5,
    TRACE_TICKS = 4,
    TRACE_TICK_HEIGHT = 3,
    TRACE_HEADER_TOP = 3,
    TRACE_HEADER_GAP = 2,
    TRACE_BOTTOM_PAD = 5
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

static void draw_graph_header(const UsbPainter *painter, Rect area, uint32_t top)
{
    const Theme *theme = painter->theme;
    const ThemeColors *colors = &theme->colors;
    const Font *font = theme->fonts.small;
    int pad = theme->metrics.padding / 2;
    int line = font_line_height(font);
    char limit[USB_SCREEN_NUMBER_CAPACITY];
    usb_screen_rate_text(limit, top);
    TextStyle scale = {font, colors->text_tertiary, true};
    int limit_w = text_style_width(scale, limit);
    Rect right = {area.x + area.width - pad - limit_w, area.y + TRACE_HEADER_TOP, limit_w, line};
    Rect left = {area.x + pad, right.y, right.x - (area.x + pad) - pad, line};
    usb_screen_text(painter, left, (TextStyle){font, colors->text_secondary, false},
                    i18n_text(STR_USB_RATE_UNIT));
    usb_screen_text(painter, right, scale, limit);
    Color rule = color_between(colors->background, colors->divider, 1, 2);
    canvas_fill_rect(painter->canvas,
                     (Rect){area.x + 1, right.y + line + TRACE_HEADER_GAP, area.width - 2, 1},
                     rule);
}

static Rect graph_plot(const Theme *theme, Rect area)
{
    int pad = theme->metrics.padding / 2;
    int top =
        area.y + TRACE_HEADER_TOP + font_line_height(theme->fonts.small) + 2 * TRACE_HEADER_GAP + 1;
    int height = area.y + area.height - TRACE_BOTTOM_PAD - top;
    return (Rect){area.x + pad, top, area.width - 2 * pad, height > 2 ? height : 2};
}

static void draw_graph_scale(Canvas *canvas, const ThemeColors *colors, Rect plot)
{
    Color mid = color_between(colors->background, colors->divider, 1, 2);
    canvas_fill_rect(canvas, (Rect){plot.x, plot.y + plot.height / 2, plot.width, 1}, mid);
    int base = plot.y + plot.height - 1;
    canvas_fill_rect(canvas, (Rect){plot.x, base, plot.width, 1}, colors->text_tertiary);
    for (int tick = 0; tick <= TRACE_TICKS; tick++) {
        int x = plot.x + tick * (plot.width - 1) / TRACE_TICKS;
        canvas_fill_rect(canvas, (Rect){x, base - TRACE_TICK_HEIGHT, 1, TRACE_TICK_HEIGHT},
                         colors->divider);
    }
}

void usb_screen_draw_graph(const UsbPainter *painter)
{
    Rect area = usb_screen_graph(painter->theme, &painter->layout);
    const ThemeColors *colors = &painter->theme->colors;
    canvas_fill_rect(painter->canvas, area, colors->background);
    canvas_outline_rect(painter->canvas, area, colors->divider);
    draw_graph_header(painter, area, trace_top(&painter->scene->meter));
    Rect plot = graph_plot(painter->theme, area);
    draw_graph_scale(painter->canvas, colors, plot);
    Rect clip = painter->canvas->clip;
    painter->canvas->clip = rect_intersection(clip, plot);
    draw_trace(painter, plot, USB_METER_WRITE, trace_color(painter, colors->success));
    draw_trace(painter, plot, USB_METER_READ, trace_color(painter, colors->accent));
    painter->canvas->clip = clip;
    usb_screen_service(painter->scene);
}
