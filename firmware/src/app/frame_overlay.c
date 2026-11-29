#include "frame_overlay.h"

#include "core/string_builder.h"
#include "ui/label.h"

enum {
    OVERLAY_WIDTH = 192,
    OVERLAY_LINE_HEIGHT = 18,
    OVERLAY_LINES = 4,
    OVERLAY_HEIGHT = OVERLAY_LINE_HEIGHT * OVERLAY_LINES,
    OVERLAY_MARGIN = 4,
    MICROSECONDS_PER_MILLISECOND = 1000,
    PERCENT = 100
};

static const Color OVERLAY_TEXT = COLOR_RGB(124, 252, 0);

Rect frame_overlay_area(const Theme *theme)
{
    return (Rect){theme->metrics.screen_width - OVERLAY_WIDTH - OVERLAY_MARGIN,
                  theme->metrics.screen_height - OVERLAY_HEIGHT - OVERLAY_MARGIN, OVERLAY_WIDTH,
                  OVERLAY_HEIGHT};
}

Color frame_overlay_background(void)
{
    return COLOR_RGB(0, 0, 0);
}

typedef struct OverlayLine {
    const char *pattern;
    const uint32_t *values;
    uint32_t unit;
} OverlayLine;

__attribute__((noinline)) static void format_line(OverlayLine line, char *text, size_t capacity)
{
    StringBuilder builder = string_builder_make(text, capacity);
    for (const char *at = line.pattern; *at != '\0'; at++) {
        if (*at == '#') {
            string_builder_append_unsigned(&builder, (*line.values++ + line.unit / 2) / line.unit);
        } else {
            string_builder_append_char(&builder, *at);
        }
    }
}

void frame_overlay_format(FrameBreakdown breakdown, char *text, size_t capacity)
{
    uint32_t values[] = {breakdown.total_us, breakdown.update_us, breakdown.draw_us,
                         breakdown.send_us};
    format_line((OverlayLine){"# u# d# s#", values, MICROSECONDS_PER_MILLISECOND}, text, capacity);
}

void frame_overlay_format_parts(const uint32_t *parts_us, char *text, size_t capacity)
{
    _Static_assert(DRAW_PART_COUNT == 6, "one pattern mark per draw part");
    format_line((OverlayLine){"c# r# t# b# h# a#", parts_us, MICROSECONDS_PER_MILLISECOND}, text,
                capacity);
}

static uint32_t share_percent(uint32_t part, uint32_t whole)
{
    return whole == 0 ? 0 : (uint32_t)((uint64_t)part * PERCENT / whole);
}

void frame_overlay_format_audio(HalAudioStats stats, char *text, size_t capacity)
{
    uint32_t values[] = {stats.buffered_ms, stats.underruns, stats.output_underruns,
                         share_percent(stats.busy_us, stats.elapsed_us)};
    format_line((OverlayLine){"b# x# o# L#%", values, 1}, text, capacity);
}

static uint32_t average(uint32_t total_us, uint32_t blocks)
{
    return blocks == 0 ? 0 : total_us / blocks;
}

void frame_overlay_format_block_times(HalAudioStats stats, char *text, size_t capacity)
{
    uint32_t values[] = {average(stats.decode_total_us, stats.blocks), stats.decode_max_us,
                         average(stats.read_total_us, stats.blocks), stats.read_max_us};
    format_line((OverlayLine){"d#/# c#/#", values, MICROSECONDS_PER_MILLISECOND}, text, capacity);
}

__attribute__((noinline)) static void draw_line(Canvas *canvas, const Font *font, Point line,
                                                const char *text)
{
    TextStyle style = {.font = font, .color = OVERLAY_TEXT};
    Rect area = {line.x, line.y, OVERLAY_WIDTH, OVERLAY_LINE_HEIGHT};
    label_draw(canvas, style, (Label){.area = label_centered_area(font, area, text), .text = text});
}

void frame_overlay_draw(Canvas *canvas, const Theme *theme, FrameBreakdown breakdown,
                        HalAudioStats stats)
{
    Rect area = frame_overlay_area(theme);
    if (rect_is_empty(rect_intersection(area, canvas->clip))) {
        return;
    }
    char text[FRAME_OVERLAY_TEXT_CAPACITY];
    canvas_fill_rect(canvas, area, frame_overlay_background());
    Point line = {area.x, area.y};
    frame_overlay_format(breakdown, text, sizeof text);
    draw_line(canvas, theme->fonts.small, line, text);
    line.y += OVERLAY_LINE_HEIGHT;
    frame_overlay_format_audio(stats, text, sizeof text);
    draw_line(canvas, theme->fonts.small, line, text);
    line.y += OVERLAY_LINE_HEIGHT;
    frame_overlay_format_block_times(stats, text, sizeof text);
    draw_line(canvas, theme->fonts.small, line, text);
    line.y += OVERLAY_LINE_HEIGHT;
    uint32_t parts[DRAW_PART_COUNT];
    for (int part = 0; part < DRAW_PART_COUNT; part++) {
        parts[part] = draw_profile_average_us((DrawPart)part);
    }
    frame_overlay_format_parts(parts, text, sizeof text);
    draw_line(canvas, theme->fonts.small, line, text);
}
