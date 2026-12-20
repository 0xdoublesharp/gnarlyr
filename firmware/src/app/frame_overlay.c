#include "frame_overlay.h"

#include "core/seam.h"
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
static const char FRAME_PATTERN[] = "# u# d# s#";
static const char AUDIO_PATTERN[] = "b# x# o# L#%";
static const char BLOCK_PATTERN[] = "d#/# c#/#";
static const char PARTS_PATTERN[] = "c# r# t# b# h# a#";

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

typedef struct OverlayCursor {
    Canvas *canvas;
    const Font *font;
    Rect line;
} OverlayCursor;

__attribute__((noinline)) static void format_line(const OverlayLine *line, char *text,
                                                  size_t capacity)
{
    StringBuilder builder = string_builder_make(text, capacity);
    const uint32_t *values = line->values;
    for (const char *at = line->pattern; *at != '\0'; at++) {
        if (*at == '#') {
            string_builder_append_unsigned(&builder, (*values++ + line->unit / 2) / line->unit);
        } else {
            string_builder_append_char(&builder, *at);
        }
    }
}

static uint32_t share_percent(uint32_t part, uint32_t whole)
{
    return whole == 0 ? 0 : (uint32_t)((uint64_t)part * PERCENT / whole);
}

static void fill_audio_values(const HalAudioStats *stats, uint32_t values[4])
{
    values[0] = stats->buffered_ms;
    values[1] = stats->underruns;
    values[2] = stats->output_underruns;
    values[3] = share_percent(stats->busy_us, stats->elapsed_us);
}

static uint32_t average(uint32_t total_us, uint32_t blocks)
{
    return blocks == 0 ? 0 : total_us / blocks;
}

static void fill_block_values(const HalAudioStats *stats, uint32_t values[4])
{
    values[0] = average(stats->decode_total_us, stats->blocks);
    values[1] = stats->decode_max_us;
    values[2] = average(stats->read_total_us, stats->blocks);
    values[3] = stats->read_max_us;
}

void frame_overlay_format(FrameBreakdown breakdown, char *text, size_t capacity)
{
    uint32_t values[] = {breakdown.total_us, breakdown.update_us, breakdown.draw_us,
                         breakdown.send_us};
    OverlayLine line = {FRAME_PATTERN, values, MICROSECONDS_PER_MILLISECOND};
    format_line(&line, text, capacity);
}

void frame_overlay_format_parts(const uint32_t *parts_us, char *text, size_t capacity)
{
    _Static_assert(DRAW_PART_COUNT == 6, "one pattern mark per draw part");
    OverlayLine line = {PARTS_PATTERN, parts_us, MICROSECONDS_PER_MILLISECOND};
    format_line(&line, text, capacity);
}

void frame_overlay_format_audio(HalAudioStats stats, char *text, size_t capacity)
{
    uint32_t values[4];
    fill_audio_values(&stats, values);
    OverlayLine line = {AUDIO_PATTERN, values, 1};
    format_line(&line, text, capacity);
}

void frame_overlay_format_block_times(HalAudioStats stats, char *text, size_t capacity)
{
    uint32_t values[4];
    fill_block_values(&stats, values);
    OverlayLine line = {BLOCK_PATTERN, values, MICROSECONDS_PER_MILLISECOND};
    format_line(&line, text, capacity);
}

__attribute__((noinline)) static void draw_formatted(OverlayCursor *cursor, const char *pattern,
                                                     const uint32_t *values, uint32_t unit)
{
    char text[FRAME_OVERLAY_TEXT_CAPACITY];
    OverlayLine spec = {pattern, values, unit};
    format_line(&spec, text, sizeof text);
    TextStyle style = {.font = cursor->font, .color = OVERLAY_TEXT};
    label_draw(
        cursor->canvas, style,
        (Label){.area = label_centered_area(cursor->font, cursor->line, text), .text = text});
    cursor->line.y += OVERLAY_LINE_HEIGHT;
}

CORE_COLD __attribute__((noinline)) void frame_overlay_draw(Canvas *canvas, const Theme *theme,
                                                            FrameBreakdown breakdown,
                                                            HalAudioStats stats)
{
    Rect area = frame_overlay_area(theme);
    if (rect_is_empty(rect_intersection(area, canvas->clip))) {
        return;
    }
    canvas_fill_rect(canvas, area, frame_overlay_background());
    OverlayCursor cursor = {
        canvas, theme->fonts.small, {area.x, area.y, OVERLAY_WIDTH, OVERLAY_LINE_HEIGHT}};
    uint32_t values[DRAW_PART_COUNT] = {breakdown.total_us, breakdown.update_us, breakdown.draw_us,
                                        breakdown.send_us};
    draw_formatted(&cursor, FRAME_PATTERN, values, MICROSECONDS_PER_MILLISECOND);
    fill_audio_values(&stats, values);
    draw_formatted(&cursor, AUDIO_PATTERN, values, 1);
    fill_block_values(&stats, values);
    draw_formatted(&cursor, BLOCK_PATTERN, values, MICROSECONDS_PER_MILLISECOND);
    for (int part = 0; part < DRAW_PART_COUNT; part++) {
        values[part] = draw_profile_average_us((DrawPart)part);
    }
    draw_formatted(&cursor, PARTS_PATTERN, values, MICROSECONDS_PER_MILLISECOND);
}
