#include "ui/label.h"

#include "core/i18n.h"
#include "core/seam.h"
#include "core/utf8.h"
#include "gfx/text_bidi.h"

enum {
    ELLIPSIS_CODEPOINT = 0x2026,
    HYPHEN = '-',
    FADE_STEPS = 8,
    MARQUEE_INK_MARGIN = 8,
    CJK_MARKS = 0x3000,
    FULL_WIDTH_FORMS = 0xFF00,
    MARKS_PER_PAGE = 256,
    BRACKETS_FIRST = 0x3008,
    BRACKETS_LAST = 0x301B
};

static const char ELLIPSIS_TEXT[] = "\xE2\x80\xA6";

/* A bit for each letter that may not begin a line: closing brackets, commas, small kana and such,
   from U+3000 to U+30FF and then from U+FF00 to U+FF5F. */
static const uint8_t NO_START[] = {
    0x26, 0xAA, 0xAA, 0x0A, 0x00, 0x00, 0x00, 0x00, 0xAA, 0x02, 0x00, 0x00, 0x08, 0x00, 0x00,
    0x00, 0xA8, 0x40, 0x00, 0x60, 0xAA, 0x02, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0xA8, 0x40,
    0x00, 0x38, 0x02, 0x52, 0x00, 0x8C, 0x00, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00, 0x20,
};

__attribute__((noinline)) static bool is_wide(uint32_t codepoint)
{
    return (codepoint >= 0x2E80 && codepoint <= 0xD7AF) ||
           (codepoint >= 0xF900 && codepoint <= 0xFFEF) ||
           ((codepoint & ~0x80u) - 0x0E01u <= 0x5Eu);
}

static bool is_opening_bracket(uint32_t codepoint)
{
    return codepoint >= BRACKETS_FIRST && codepoint <= BRACKETS_LAST && (codepoint & 1u) == 0;
}

static bool starts_no_line(uint32_t codepoint)
{
    uint32_t thai_lao_bit = (codepoint & ~0x80u) - 0x0E2Fu;
    if (thai_lao_bit < 32u && ((UINT32_C(0xFF803FF5) >> thai_lao_bit) & 1u) != 0u) {
        return true;
    }
    uint32_t index = codepoint - CJK_MARKS;
    if (codepoint >= FULL_WIDTH_FORMS) {
        index = codepoint - FULL_WIDTH_FORMS + MARKS_PER_PAGE;
    } else if (index >= MARKS_PER_PAGE) {
        return false;
    }
    return index < 8u * sizeof NO_START && ((NO_START[index >> 3] >> (index & 7u)) & 1u) != 0;
}

static bool is_combining_mark(uint32_t codepoint)
{
    return codepoint - 0x0300u <= 0x6Fu || codepoint - 0x0591u <= 0x36u ||
           codepoint - 0x064Bu <= 0x14u || codepoint == 0x0670u;
}

static bool label_breaks_between(uint32_t previous, uint32_t next)
{
    if (is_combining_mark(next)) {
        return false;
    }
    if (previous == HYPHEN) {
        return next >= 'A';
    }
    /* Closing quotation marks are U+2019 and U+201D, opening ones U+2018 and U+201C. */
    if ((next & ~4u) == 0x2019 || (previous & ~4u) == 0x2018) {
        return false;
    }
    return (is_wide(previous) || is_wide(next)) && !starts_no_line(next) &&
           !is_opening_bracket(previous) && previous != 0xFF08 &&
           ((previous & ~0x80u) - 0x0E40u) > 4u;
}

static size_t trim_cut(const char *text, size_t length)
{
    for (;;) {
        while (length > 0 && text[length - 1] == ' ') {
            length--;
        }
        if (length < 2 || text[length - 2] != ' ' ||
            (text[length - 1] != '-' && text[length - 1] != '/' && text[length - 1] != ':')) {
            return length;
        }
        length -= 2;
    }
}

static size_t span_length(const char *text, const char *end)
{
    if (end != NULL) {
        return (size_t)(end - text);
    }
    size_t length = 0;
    while (text[length] != '\0') {
        length++;
    }
    return length;
}

CORE_COLD __attribute__((noinline)) static LabelFit
fit_until_bidi(const Font *font, const char *text, size_t length, int max_width, int ellipsis_width)
{
    const char *stop = text + length;
    if (text_width_until(font, text, stop) <= max_width) {
        return (LabelFit){.byte_count = length, .ellipsis = false};
    }
    int limit = max_width - ellipsis_width;
    const char *cursor = text;
    const char *cut = text;
    const char *word = NULL;
    uint32_t previous = 0;
    while (cursor < stop) {
        const char *before = cursor;
        uint32_t codepoint = utf8_next(&cursor);
        if (codepoint == 0) {
            break;
        }
        if (before != text && (codepoint == ' ' || label_breaks_between(previous, codepoint))) {
            if (text_width_until(font, text, before) <= limit &&
                trim_cut(text, (size_t)(before - text)) > 0) {
                word = before;
            }
        }
        int used = text_width_until(font, text, cursor);
        if (used <= limit) {
            cut = cursor;
        }
        if (used > max_width + ellipsis_width) {
            break;
        }
        previous = codepoint;
    }
    if (word != NULL) {
        cut = word;
    }
    return (LabelFit){.byte_count = trim_cut(text, (size_t)(cut - text)), .ellipsis = true};
}

__attribute__((noinline)) static LabelFit fit_until(const Font *font, const char *text,
                                                    const char *end, int max_width)
{
    unsigned measured = 0;
    int ellipsis_width = text_measure_advance(font, ELLIPSIS_CODEPOINT, &measured);
    size_t length = span_length(text, end);
    if (text_bidi_has_rtl(text, length)) {
        return fit_until_bidi(font, text, length, max_width, ellipsis_width);
    }
    int limit = max_width - ellipsis_width;
    int used = 0;
    int word_width = 0;
    const char *cursor = text;
    const char *cut = text;
    const char *word = NULL;
    uint32_t previous = 0;
    while (cursor != end) {
        const char *before = cursor;
        uint32_t codepoint = utf8_next(&cursor);
        if (codepoint == 0) {
            break;
        }
        if (before != text && used <= limit &&
            (previous == ' ' || label_breaks_between(previous, codepoint))) {
            word = before;
            word_width = used;
        }
        used += text_measure_advance(font, codepoint, &measured);
        if (used <= limit) {
            cut = cursor;
        }
        if (used > max_width) {
            if (word != NULL && word_width * 3 >= limit * 2) {
                cut = word;
            }
            return (LabelFit){.byte_count = trim_cut(text, (size_t)(cut - text)), .ellipsis = true};
        }
        previous = codepoint;
    }
    return (LabelFit){.byte_count = (size_t)(cursor - text), .ellipsis = false};
}

LabelFit label_fit(const Font *font, const char *text, int max_width)
{
    return fit_until(font, text, NULL, max_width);
}

int label_baseline(const Font *font, Rect area)
{
    int top = area.y + (area.height - font_line_height(font)) / 2;
    return top + font->ascent;
}

Rect label_centered_area(const Font *font, Rect bounds, const char *text)
{
    int width = text_width(font, text);
    if (width > bounds.width) {
        width = bounds.width;
    }
    return (Rect){bounds.x + (bounds.width - width) / 2, bounds.y, width, bounds.height};
}

void label_line_up(const Font *font, Label *label)
{
    if (i18n_is_rtl()) {
        int width = text_width(font, label->text);
        if (width < label->area.width) {
            label->area.x += label->area.width - width;
            label->area.width = width;
        }
    }
}

static void serve(void (*service)(void))
{
    if (service != NULL) {
        service();
    }
}

typedef struct LineDraw {
    Rect area;
    int baseline;
    const char *text;
    const char *end;
    bool centered;
    bool base_rtl;
    void (*service)(void);
} LineDraw;

static void draw_fitted_line(Canvas *canvas, TextStyle style, LineDraw line)
{
    LabelFit fit = fit_until(style.font, line.text, line.end, line.area.width);
    serve(line.service);
    int indent = 0;
    if (line.centered || line.base_rtl) {
        int width = text_width_until(style.font, line.text, line.text + fit.byte_count);
        if (fit.ellipsis) {
            width += text_width(style.font, ELLIPSIS_TEXT);
        }
        serve(line.service);
        indent = line.centered ? (line.area.width - width) / 2 : line.area.width - width;
    }
    Point pen = {line.area.x + indent, line.baseline};
    TextSpan span = {line.text, fit.byte_count};
    if (line.base_rtl && fit.ellipsis) {
        pen.x = text_draw(canvas, style, pen, ELLIPSIS_TEXT);
        serve(line.service);
    }
    pen.x = text_draw_span_dir_serviced(canvas, style, pen, span, line.base_rtl, line.service);
    if (!line.base_rtl && fit.ellipsis) {
        serve(line.service);
        text_draw(canvas, style, pen, ELLIPSIS_TEXT);
    }
}

void label_draw_serviced(Canvas *canvas, TextStyle style, Label label, void (*service)(void))
{
    Canvas clipped = canvas_clipped(canvas, label.area);
    if (rect_is_empty(clipped.clip) || label.text == NULL) {
        return;
    }
    bool base_rtl = text_bidi_is_rtl(label.text, SIZE_MAX, false);
    draw_fitted_line(&clipped, style,
                     (LineDraw){.area = label.area,
                                .baseline = label_baseline(style.font, label.area),
                                .text = label.text,
                                .end = NULL,
                                .centered = false,
                                .base_rtl = base_rtl,
                                .service = service});
}

void label_draw(Canvas *canvas, TextStyle style, Label label)
{
    label_draw_serviced(canvas, style, label, NULL);
}

static bool prefers_break_after(uint32_t codepoint)
{
    return codepoint == 0x3001 || codepoint == 0x3002 || codepoint == 0xFF0C || codepoint == 0xB7;
}

size_t label_wrap_line(const Font *font, const char *text, int max_width)
{
    if (text == NULL) {
        return 0;
    }
    const char *line_end = text;
    while (*line_end != '\0' && *line_end != '\n') {
        line_end++;
    }
    bool has_rtl = text_bidi_has_rtl(text, (size_t)(line_end - text));
    int used = 0;
    const char *cursor = text;
    const char *fitting = text;
    bool has_fit = false;
    unsigned measured = 0;
    const char *preferred = NULL;
    uint32_t previous = 0;
    for (;;) {
        const char *before = cursor;
        uint32_t codepoint = utf8_next(&cursor);
        bool ends = codepoint == ' ' || codepoint == '\n' || codepoint == 0;
        if (ends || (before != text && label_breaks_between(previous, codepoint))) {
            if (has_rtl) {
                used = text_width_until(font, text, before);
            }
            if (used <= max_width || !has_fit) {
                fitting = before;
                has_fit = true;
                preferred =
                    prefers_break_after(previous) && used * 2 >= max_width ? before : preferred;
            }
            if ((ends && codepoint != ' ') || used > max_width) {
                break;
            }
        }
        if (!has_rtl) {
            used += text_measure_advance(font, codepoint, &measured);
        }
        previous = codepoint;
    }
    return (size_t)((preferred != NULL && used > max_width ? preferred : fitting) - text);
}

static const char *after_wrap(const char *cursor)
{
    while (*cursor == ' ') {
        cursor++;
    }
    return *cursor == '\n' ? cursor + 1 : cursor;
}

int label_wrap_count(const Font *font, const char *text, int max_width)
{
    int count = 0;
    const char *cursor = text;
    do {
        cursor = after_wrap(cursor + label_wrap_line(font, cursor, max_width));
        count++;
    } while (*cursor != '\0');
    return count;
}

bool label_wraps_whole(const Font *font, const char *text, int max_width)
{
    do {
        const char *end = text + label_wrap_line(font, text, max_width);
        if (text_width_until(font, text, end) > max_width) {
            return false;
        }
        text = after_wrap(end);
    } while (*text != '\0');
    return true;
}

const Font *label_fitting_font(const Font *font, const Font *smaller, const char *text,
                               int max_width)
{
    return label_wraps_whole(font, text, max_width) ? font : smaller;
}

static void draw_wrapped(Canvas *canvas, TextStyle style, const Label *label, bool centered,
                         void (*service)(void))
{
    Canvas clipped = canvas_clipped(canvas, label->area);
    if (rect_is_empty(clipped.clip)) {
        return;
    }
    int line_height = font_line_height(style.font);
    int room = label->area.height / line_height;
    int lines = label_wrap_count(style.font, label->text, label->area.width);
    serve(service);
    lines = lines > room ? room : lines;
    lines = lines < 1 ? 1 : lines;
    int top = centered ? (label->area.height - lines * line_height) / 2 : 0;
    Rect row = {label->area.x, label->area.y + top, label->area.width, line_height};
    bool base_rtl = text_bidi_is_rtl(label->text, SIZE_MAX, false);
    const char *cursor = label->text;
    for (int line = 1; line <= lines; line++, row.y += line_height) {
        const char *end = NULL;
        if (line < lines) {
            end = cursor + label_wrap_line(style.font, cursor, label->area.width);
            serve(service);
        }
        draw_fitted_line(&clipped, style,
                         (LineDraw){.area = row,
                                    .baseline = row.y + style.font->ascent,
                                    .text = cursor,
                                    .end = end,
                                    .centered = centered,
                                    .base_rtl = base_rtl,
                                    .service = service});
        serve(service);
        if (end == NULL) {
            break;
        }
        cursor = after_wrap(end);
    }
}

void label_draw_wrapped(Canvas *canvas, TextStyle style, Label label)
{
    label_draw_wrapped_serviced(canvas, style, label, NULL);
}

void label_draw_wrapped_serviced(Canvas *canvas, TextStyle style, Label label,
                                 void (*service)(void))
{
    draw_wrapped(canvas, style, &label, true, service);
}

void label_draw_paragraph(Canvas *canvas, TextStyle style, Label label)
{
    draw_wrapped(canvas, style, &label, false, NULL);
}

static void fade_edges(Canvas *canvas, Rect area, Marquee marquee, bool base_rtl)
{
    int right = area.x + area.width - 1;
    for (int step = 0; step < FADE_STEPS && step < area.width / 2; step++) {
        uint8_t alpha = (uint8_t)(COLOR_ALPHA_OPAQUE - 2 * step);
        int lead = base_rtl ? area.x + step : right - step;
        int trail = base_rtl ? right - step : area.x + step;
        for (int y = area.y; y < area.y + area.height; y++) {
            canvas_blend_pixel(canvas, (Point){lead, y}, marquee.fade, alpha);
            if (marquee.offset > 0) {
                canvas_blend_pixel(canvas, (Point){trail, y}, marquee.fade, alpha);
            }
        }
    }
}

static void draw_scrolling_measured(Canvas *clipped, TextStyle style, Label label, int width,
                                    Marquee marquee, bool base_rtl)
{
    size_t len = span_length(label.text, NULL);
    int baseline = label_baseline(style.font, label.area);
    int start = base_rtl ? label.area.x + label.area.width - width + marquee.offset
                         : label.area.x - marquee.offset;
    int step = width + marquee.gap;
    int repeat_start = base_rtl ? start - step : start + step;
    int clip_right = clipped->clip.x + clipped->clip.width;
    TextSpan span = {label.text, len};
    if (start + width + MARQUEE_INK_MARGIN > clipped->clip.x &&
        start - MARQUEE_INK_MARGIN < clip_right) {
        text_draw_span_dir(clipped, style, (Point){start, baseline}, span, base_rtl);
    }
    if ((marquee.gap > 0 || marquee.offset > 0) &&
        repeat_start + width + MARQUEE_INK_MARGIN > clipped->clip.x &&
        repeat_start - MARQUEE_INK_MARGIN < clip_right) {
        text_draw_span_dir(clipped, style, (Point){repeat_start, baseline}, span, base_rtl);
    }
    if (marquee.fades) {
        fade_edges(clipped, label.area, marquee, base_rtl);
    }
}

void label_draw_scrolling(Canvas *canvas, TextStyle style, Label label, Marquee marquee)
{
    Canvas clipped = canvas_clipped(canvas, label.area);
    if (rect_is_empty(clipped.clip)) {
        return;
    }
    bool base_rtl = text_bidi_is_rtl(label.text, SIZE_MAX, false);
    draw_scrolling_measured(&clipped, style, label, text_width(style.font, label.text), marquee,
                            base_rtl);
}

void label_draw_marquee(Canvas *canvas, TextStyle style, Label label, const MarqueeTiming *timing,
                        uint32_t elapsed_ms, Color fade, uint8_t flags)
{
    Canvas clipped = canvas_clipped(canvas, label.area);
    if (rect_is_empty(clipped.clip) || label.text == NULL) {
        return;
    }
    int width = text_width(style.font, label.text);
    Marquee marquee = {0};
    if (width <= label.area.width) {
        if ((flags & MARQUEE_DRAW_CENTERED) != 0) {
            label.area.x += (label.area.width - width) / 2;
            label.area.width = width;
        }
    } else if (marquee_wait_ms(*timing, width, label.area.width, elapsed_ms) == MARQUEE_STILL) {
        label_draw(canvas, style, label);
        return;
    } else {
        marquee = (Marquee){.offset = marquee_offset_in(*timing, width, label.area, elapsed_ms),
                            .gap = timing->gap_px,
                            .fade = fade,
                            .fades = (flags & MARQUEE_DRAW_FADES) != 0};
    }
    draw_scrolling_measured(&clipped, style, label, width, marquee,
                            text_bidi_is_rtl(label.text, SIZE_MAX, false));
}
