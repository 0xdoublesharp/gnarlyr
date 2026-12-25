#include "text_spy.h"

#include <stdio.h>
#include <string.h>

#define text_draw text_spy_real_draw
#define text_draw_span text_spy_real_draw_span
#define text_draw_span_serviced text_spy_real_draw_span_serviced
#define text_draw_span_dir text_spy_real_draw_span_dir
#define text_draw_span_dir_serviced text_spy_real_draw_span_dir_serviced
#include "text.c"
#undef text_draw
#undef text_draw_span
#undef text_draw_span_serviced
#undef text_draw_span_dir
#undef text_draw_span_dir_serviced

int text_draw(Canvas *canvas, TextStyle style, Point pen, const char *text);
int text_draw_span(Canvas *canvas, TextStyle style, Point pen, TextSpan span);
int text_draw_span_serviced(Canvas *canvas, TextStyle style, Point pen, TextSpan span,
                            void (*service)(void));
int text_draw_span_dir(Canvas *canvas, TextStyle style, Point pen, TextSpan span, bool base_rtl);
int text_draw_span_dir_serviced(Canvas *canvas, TextStyle style, Point pen, TextSpan span,
                                bool base_rtl, void (*service)(void));

static void record_entry(TextSpan span, TextSpyEntry *spied);

static TextSpyEntry entries[TEXT_SPY_CAPACITY];
static int entry_count;
static TextSpyCut cuts[TEXT_SPY_CAPACITY];
static int cut_count;
static char last_span[TEXT_SPY_TEXT];

void text_spy_reset(void)
{
    entry_count = 0;
    cut_count = 0;
}

int text_spy_cut_count(void)
{
    return cut_count;
}

const TextSpyCut *text_spy_cut(int index)
{
    return &cuts[index];
}

static void record_cut(int baseline)
{
    TextSpyCut cut = {.baseline = baseline};
    snprintf(cut.text, sizeof cut.text, "%s", last_span);
    for (int index = 0; index < cut_count; index++) {
        if (memcmp(&cuts[index], &cut, sizeof cut) == 0) {
            return;
        }
    }
    if (cut_count < TEXT_SPY_CAPACITY) {
        cuts[cut_count++] = cut;
    }
}

int text_spy_count(void)
{
    return entry_count;
}

const TextSpyEntry *text_spy_entry(int index)
{
    return &entries[index];
}

static void count_behind(TextSpyEntry *entry, Color color)
{
    entry->box_pixels++;
    for (int index = 0; index < entry->behind_count; index++) {
        if (entry->behind[index] == color) {
            entry->behind_pixels[index]++;
            return;
        }
    }
    if (entry->behind_count < TEXT_SPY_BEHIND) {
        entry->behind[entry->behind_count] = color;
        entry->behind_pixels[entry->behind_count++] = 1;
    }
}

enum {
    MASK_PIXELS = 480 * 96,
    MASK_INK = 0xFFFF
};

static Color mask[MASK_PIXELS];
static bool sampling;

void text_spy_sample_backgrounds(bool enabled)
{
    sampling = enabled;
}

static Rect text_box(const Canvas *canvas, const Font *font, Point pen, TextSpan span)
{
    int width = text_width_until(font, span.start, span.start + span.byte_count);
    Rect box = rect_intersection(canvas->clip, (Rect){pen.x - 1, pen.y - font->ascent - 1,
                                                      width + 2, font_line_height(font) + 2});
    return box.width * box.height <= MASK_PIXELS ? box : (Rect){0, 0, 0, 0};
}

static bool inked(Rect box, int x, int y)
{
    bool inside = x >= box.x && y >= box.y && x < box.x + box.width && y < box.y + box.height;
    return inside && mask[(y - box.y) * box.width + (x - box.x)] != 0;
}

static bool borders_ink(Rect box, int x, int y)
{
    return inked(box, x - 1, y) || inked(box, x + 1, y) || inked(box, x, y - 1) ||
           inked(box, x, y + 1);
}

static void sample_behind(TextSpyEntry *entry, const Canvas *canvas, TextStyle style, Point pen,
                          TextSpan span)
{
    Rect box = text_box(canvas, style.font, pen, span);
    memset(mask, 0, sizeof mask);
    Canvas glyphs = canvas_make(mask, box);
    style.color = MASK_INK;
    text_spy_real_draw_span(&glyphs, style, pen, span);
    for (int y = box.y; y < box.y + box.height; y++) {
        for (int x = box.x; x < box.x + box.width; x++) {
            if (!inked(box, x, y) && borders_ink(box, x, y)) {
                count_behind(entry, canvas_pixel_at(canvas, x, y));
            }
        }
    }
}

static void record_drawn(const Canvas *canvas, TextStyle style, Point pen, TextSpan span)
{
    TextSpyEntry entry;
    memset(&entry, 0, sizeof entry);
    entry.font = style.font;
    entry.baseline = pen.y;
    if (sampling) {
        entry.color = style.color;
        sample_behind(&entry, canvas, style, pen, span);
    }
    record_entry(span, &entry);
}

static void record_entry(TextSpan span, TextSpyEntry *spied)
{
    TextSpyEntry entry = *spied;
    snprintf(last_span, sizeof last_span, "%s", span.start);
    size_t shown = span.byte_count < TEXT_SPY_TEXT - 1 ? span.byte_count : TEXT_SPY_TEXT - 1;
    memcpy(entry.shown, span.start, shown);
    snprintf(entry.rest, sizeof entry.rest, "%s", span.start);
    for (int index = 0; index < entry_count; index++) {
        if (memcmp(&entries[index], &entry, sizeof entry) == 0) {
            return;
        }
    }
    if (entry_count < TEXT_SPY_CAPACITY) {
        entries[entry_count++] = entry;
    }
}

int text_draw(Canvas *canvas, TextStyle style, Point pen, const char *text)
{
    if (strcmp(text, "\xE2\x80\xA6") == 0) {
        record_cut(pen.y);
    }
    record_drawn(canvas, style, pen, (TextSpan){text, strlen(text)});
    return text_spy_real_draw(canvas, style, pen, text);
}

int text_draw_span(Canvas *canvas, TextStyle style, Point pen, TextSpan span)
{
    record_drawn(canvas, style, pen, span);
    return text_spy_real_draw_span(canvas, style, pen, span);
}

int text_draw_span_serviced(Canvas *canvas, TextStyle style, Point pen, TextSpan span,
                            void (*service)(void))
{
    record_drawn(canvas, style, pen, span);
    return text_spy_real_draw_span_serviced(canvas, style, pen, span, service);
}

int text_draw_span_dir(Canvas *canvas, TextStyle style, Point pen, TextSpan span, bool base_rtl)
{
    record_drawn(canvas, style, pen, span);
    return text_spy_real_draw_span_dir(canvas, style, pen, span, base_rtl);
}

int text_draw_span_dir_serviced(Canvas *canvas, TextStyle style, Point pen, TextSpan span,
                                bool base_rtl, void (*service)(void))
{
    record_drawn(canvas, style, pen, span);
    return text_spy_real_draw_span_dir_serviced(canvas, style, pen, span, base_rtl, service);
}
