#include "frame_overlay.h"

#include "core/string_builder.h"
#include "hal/display.h"
#include "ui/label.h"

enum {
    OVERLAY_MARGIN = 4,
    OVERLAY_WIDTH = BOARD_COMPACT_DISPLAY ? HAL_DISPLAY_SHORT_SIDE - 2 * OVERLAY_MARGIN : 192,
    OVERLAY_LINE_HEIGHT = 18,
    OVERLAY_LINES = 4,
    OVERLAY_HEIGHT = OVERLAY_LINE_HEIGHT * OVERLAY_LINES,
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

enum {
    LINE_FRAME,
    LINE_AUDIO,
    LINE_BLOCKS,
    LINE_PARTS,
    LINE_VALUES = 4,
    OVERLAY_VALUES = LINE_VALUES * 3 + DRAW_PART_COUNT
};

typedef struct OverlayLine {
    const char *pattern;
    uint32_t unit;
} OverlayLine;

static const OverlayLine LINES[OVERLAY_LINES] = {
    {"# u# d# s#", MICROSECONDS_PER_MILLISECOND},
    {"b# x# o# L#%", 1},
    {"d#/# c#/#", MICROSECONDS_PER_MILLISECOND},
    {"c# r# t# b# h# a#", MICROSECONDS_PER_MILLISECOND},
};

__attribute__((noinline)) static const uint32_t *format_line(int line, const uint32_t *values,
                                                             char *text, size_t capacity)
{
    StringBuilder builder = string_builder_make(text, capacity);
    uint32_t unit = LINES[line].unit;
    for (const char *at = LINES[line].pattern; *at != '\0'; at++) {
        if (*at == '#') {
            string_builder_append_unsigned(&builder, (*values++ + unit / 2) / unit);
        } else {
            string_builder_append_char(&builder, *at);
        }
    }
    return values;
}

static void frame_values(FrameBreakdown breakdown, uint32_t *values)
{
    values[0] = breakdown.total_us;
    values[1] = breakdown.update_us;
    values[2] = breakdown.draw_us;
    values[3] = breakdown.send_us;
}

void frame_overlay_format(FrameBreakdown breakdown, char *text, size_t capacity)
{
    uint32_t values[LINE_VALUES];
    frame_values(breakdown, values);
    (void)format_line(LINE_FRAME, values, text, capacity);
}

void frame_overlay_format_parts(const uint32_t *parts_us, char *text, size_t capacity)
{
    _Static_assert(DRAW_PART_COUNT == 6, "one pattern mark per draw part");
    (void)format_line(LINE_PARTS, parts_us, text, capacity);
}

static uint32_t share_percent(uint32_t part, uint32_t whole)
{
    return whole == 0 ? 0 : (uint32_t)((uint64_t)part * PERCENT / whole);
}

static void audio_values(const HalAudioStats *stats, uint32_t *values)
{
    values[0] = stats->buffered_ms;
    values[1] = stats->underruns;
    values[2] = stats->output_underruns;
    values[3] = share_percent(stats->busy_us, stats->elapsed_us);
}

void frame_overlay_format_audio(const HalAudioStats *stats, char *text, size_t capacity)
{
    uint32_t values[LINE_VALUES];
    audio_values(stats, values);
    (void)format_line(LINE_AUDIO, values, text, capacity);
}

static uint32_t average(uint32_t total_us, uint32_t blocks)
{
    return blocks == 0 ? 0 : total_us / blocks;
}

static void block_values(const HalAudioStats *stats, uint32_t *values)
{
    values[0] = average(stats->decode_total_us, stats->blocks);
    values[1] = stats->decode_max_us;
    values[2] = average(stats->read_total_us, stats->blocks);
    values[3] = stats->read_max_us;
}

void frame_overlay_format_block_times(const HalAudioStats *stats, char *text, size_t capacity)
{
    uint32_t values[LINE_VALUES];
    block_values(stats, values);
    (void)format_line(LINE_BLOCKS, values, text, capacity);
}

__attribute__((noinline)) static void draw_line(Canvas *canvas, const Font *font, Point line,
                                                const char *text)
{
    TextStyle style = {.font = font, .color = OVERLAY_TEXT};
    Rect area = {line.x, line.y, OVERLAY_WIDTH, OVERLAY_LINE_HEIGHT};
    label_draw(canvas, style, (Label){.area = label_centered_area(font, area, text), .text = text});
}

static void overlay_values(FrameBreakdown breakdown, const HalAudioStats *stats, uint32_t *values)
{
    frame_values(breakdown, values);
    audio_values(stats, values + LINE_VALUES);
    block_values(stats, values + LINE_VALUES * 2);
    for (int part = 0; part < DRAW_PART_COUNT; part++) {
        values[LINE_VALUES * 3 + part] = draw_profile_average_us((DrawPart)part);
    }
}

void frame_overlay_draw(Canvas *canvas, const Theme *theme, FrameBreakdown breakdown,
                        const HalAudioStats *stats)
{
    Rect area = frame_overlay_area(theme);
    if (rect_is_empty(rect_intersection(area, canvas->clip))) {
        return;
    }
    uint32_t values[OVERLAY_VALUES];
    overlay_values(breakdown, stats, values);
    canvas_fill_rect(canvas, area, frame_overlay_background());
    const uint32_t *next = values;
    for (int line = 0; line < OVERLAY_LINES; line++) {
        char text[FRAME_OVERLAY_TEXT_CAPACITY];
        next = format_line(line, next, text, sizeof text);
        draw_line(canvas, theme->fonts.small, (Point){area.x, area.y + line * OVERLAY_LINE_HEIGHT},
                  text);
    }
}
