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

static void record(TextSpan span, const void *font, int baseline)
{
    TextSpyEntry entry = {.font = font, .baseline = baseline};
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
    record((TextSpan){text, strlen(text)}, style.font, pen.y);
    return text_spy_real_draw(canvas, style, pen, text);
}

int text_draw_span(Canvas *canvas, TextStyle style, Point pen, TextSpan span)
{
    record(span, style.font, pen.y);
    return text_spy_real_draw_span(canvas, style, pen, span);
}

int text_draw_span_serviced(Canvas *canvas, TextStyle style, Point pen, TextSpan span,
                            void (*service)(void))
{
    record(span, style.font, pen.y);
    return text_spy_real_draw_span_serviced(canvas, style, pen, span, service);
}

int text_draw_span_dir(Canvas *canvas, TextStyle style, Point pen, TextSpan span, bool base_rtl)
{
    record(span, style.font, pen.y);
    return text_spy_real_draw_span_dir(canvas, style, pen, span, base_rtl);
}

int text_draw_span_dir_serviced(Canvas *canvas, TextStyle style, Point pen, TextSpan span,
                                bool base_rtl, void (*service)(void))
{
    record(span, style.font, pen.y);
    return text_spy_real_draw_span_dir_serviced(canvas, style, pen, span, base_rtl, service);
}
