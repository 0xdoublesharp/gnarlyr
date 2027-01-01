#include "gfx/text.h"

#include <stddef.h>

#include "core/seam.h"
#include "core/utf8.h"
#include "gfx/font_pack.h"
#include "gfx/text_bidi.h"

enum {
    GLYPH_NIBBLE = 0x0F,
    GLYPH_NIBBLE_BITS = 4,
    HALF_MASK = 0x7BEF,
    ELLIPSIS_CODEPOINT = 0x2026
};

typedef struct GlyphRun {
    int width;
    Color color;
} GlyphRun;

static Rect glyph_area(const Glyph *glyph, Point pen)
{
    return (Rect){pen.x + glyph->left, pen.y - glyph->top, glyph->width, glyph->height};
}

static void draw_glyph_row(Color *pixel, const uint8_t *bitmap, int index, GlyphRun run)
{
    for (int count = 0; count < run.width; count++, index++, pixel++) {
        uint8_t packed = bitmap[index >> 1];
        uint8_t level = (index & 1) != 0 ? packed & GLYPH_NIBBLE : packed >> GLYPH_NIBBLE_BITS;
        if (level == COLOR_ALPHA_OPAQUE) {
            *pixel = run.color;
        } else if (level != 0) {
            *pixel = color_blend(*pixel, run.color, level);
        }
    }
}

static void draw_glyph(Canvas *canvas, TextStyle style, const Glyph *glyph, Point pen)
{
    Rect area = glyph_area(glyph, pen);
    Rect visible = rect_intersection(area, canvas->clip);
    if (rect_is_empty(visible)) {
        return;
    }
    const uint8_t *bitmap = font_glyph_bitmap(style.font, glyph);
    int stride = canvas->bounds.width;
    Color *row =
        &canvas->pixels[(visible.y - canvas->bounds.y) * stride + (visible.x - canvas->bounds.x)];
    int index = (visible.y - area.y) * glyph->width + (visible.x - area.x);
    GlyphRun run = {visible.width, style.color};
    for (int y = 0; y < visible.height; y++) {
        draw_glyph_row(row, bitmap, index, run);
        row += stride;
        index += glyph->width;
    }
}

static Color half(Color color)
{
    return (Color)((color >> 1) & HALF_MASK);
}

static bool missing_cjk;

bool text_missing_cjk_seen(void)
{
    return missing_cjk;
}

void text_clear_missing_cjk(void)
{
    missing_cjk = false;
}

static bool draw_missing_box(Canvas *canvas, Color color, const Glyph *glyph, Rect cell)
{
    Rect box = {cell.x + 1, cell.y - glyph->top, cell.width - 2, glyph->height};
    Rect visible = rect_intersection(box, canvas->clip);
    if (box.width < 2 || rect_is_empty(visible)) {
        return false;
    }
    Color paper = canvas_pixel_at(canvas, visible.x + visible.width - 1, visible.y);
    Color ink = half(color) + half(paper);
    canvas_outline_rect(canvas, box, ink);
    return true;
}

static void (*text_service)(void);

CORE_SEAM void text_set_service(void (*service)(void))
{
    text_service = service;
}

bool text_service_active(void)
{
    return text_service != NULL;
}

int text_measure_advance(const Font *font, uint32_t codepoint, unsigned *measured)
{
    if (text_service != NULL && (++*measured & 1u) == 0u) {
        text_service();
    }
    const Glyph *glyph = font_find_glyph(font, codepoint);
    return glyph != NULL ? glyph->advance : 0;
}

static size_t byte_length(const char *text)
{
    size_t length = 0;
    while (text[length] != '\0') {
        length++;
    }
    return length;
}

CORE_COLD static bool bidi_exceeds_max(const char *text, size_t length)
{
    const char *cursor = text;
    const char *end = text + length;
    size_t count = 0;
    while (cursor < end) {
        if (utf8_next(&cursor) == 0) {
            break;
        }
        if (++count > TEXT_BIDI_MAX) {
            return true;
        }
    }
    return false;
}

CORE_COLD __attribute__((noinline)) static int width_bidi(const Font *font, const char *text,
                                                          size_t length)
{
    uint32_t shaped[TEXT_BIDI_MAX];
    bool overflow = bidi_exceeds_max(text, length);
    size_t count =
        text_bidi_shape(text, length, shaped, overflow ? TEXT_BIDI_MAX - 1 : TEXT_BIDI_MAX);
    if (overflow) {
        shaped[count++] = ELLIPSIS_CODEPOINT;
    }
    int width = 0;
    unsigned measured = 0;
    for (size_t index = 0; index < count; index++) {
        width += text_measure_advance(font, shaped[index], &measured);
    }
    return width;
}

int text_width_until(const Font *font, const char *text, const char *end)
{
    size_t length = end != NULL ? (size_t)(end - text) : byte_length(text);
    if (text_bidi_has_rtl(text, length)) {
        return width_bidi(font, text, length);
    }
    int width = 0;
    unsigned measured = 0;
    while (text != end) {
        uint32_t codepoint = utf8_next(&text);
        if (codepoint == 0) {
            break;
        }
        width += text_measure_advance(font, codepoint, &measured);
    }
    return width;
}

int text_width(const Font *font, const char *text)
{
    return text_width_until(font, text, NULL);
}

int text_draw(Canvas *canvas, TextStyle style, Point pen, const char *text)
{
    return text_draw_span(canvas, style, pen, (TextSpan){text, byte_length(text)});
}

int text_digit_width(const Font *font)
{
    int widest = 0;
    for (uint32_t digit = '0'; digit <= '9'; digit++) {
        const Glyph *glyph = font_find_glyph(font, digit);
        widest = glyph != NULL && glyph->advance > widest ? glyph->advance : widest;
    }
    return widest;
}

typedef struct MarkState {
    uint32_t base;
    int prev_advance;
    const char *cursor;
    const char *end;
    uint32_t next;
    bool has_upper;
} MarkState;

static bool is_thai_lao_tall(uint32_t codepoint)
{
    uint32_t base = codepoint & ~0x80u;
    return base - 0x0E1Bu <= 4u && (base & 1u) != 0u;
}

static bool is_thai_lao_upper(uint32_t codepoint)
{
    uint32_t bit = (codepoint & ~0x80u) - 0x0E31u;
    return bit < 32u && ((UINT32_C(0x10400479) >> bit) & 1u) != 0u;
}

static bool is_thai_lao_tone(uint32_t codepoint)
{
    return (codepoint & ~0x80u) - 0x0E48u <= 4u;
}

static bool is_thai_lao_sara_am(uint32_t codepoint)
{
    return (codepoint & ~0x80u) == 0x0E33u;
}

static uint32_t mark_next_codepoint(const MarkState *state)
{
    if (state->next != 0) {
        return state->next;
    }
    if (state->cursor != NULL && state->cursor < state->end) {
        const char *peek = state->cursor;
        return utf8_next(&peek);
    }
    return 0;
}

typedef struct DrawCursor {
    Canvas *canvas;
    TextStyle style;
    Point pen;
    int digit_width;
    MarkState marks;
    void (*service)(void);
    unsigned drawn;
} DrawCursor;

CORE_COLD __attribute__((noinline)) static void adjust_mark(const Font *font, const Glyph *glyph,
                                                            Point *at, MarkState *state)
{
    int ascent = font->ascent;
    bool should_lift = false;
    bool upper = is_thai_lao_upper(glyph->codepoint);
    bool tone = is_thai_lao_tone(glyph->codepoint);
    if (glyph->left >= 0 && state->prev_advance > 0) {
        at->x -= ((state->prev_advance + glyph->width) >> 1) + glyph->left;
        if ((upper || tone) && is_thai_lao_tall(state->base)) {
            at->x -= (ascent + 5) >> 3;
        }
        if (glyph->top > (ascent >> 1)) {
            should_lift =
                state->has_upper || (tone && is_thai_lao_sara_am(mark_next_codepoint(state)));
            state->has_upper = true;
        }
    } else {
        if (!upper && !tone) {
            return;
        }
        if (is_thai_lao_tall(state->base)) {
            at->x -= (ascent + 5) >> 3;
        }
        if (tone) {
            should_lift = state->has_upper || is_thai_lao_sara_am(mark_next_codepoint(state));
        }
        state->has_upper = state->has_upper || upper;
    }
    if (should_lift) {
        at->y -= ascent >> 2;
    }
}

__attribute__((noinline)) static void draw_codepoint(DrawCursor *draw, uint32_t codepoint)
{
    if (draw->service != NULL && (++draw->drawn & 1u) == 0u) {
        draw->service();
    }
    codepoint = font_glyph_codepoint(codepoint);
    const Glyph *glyph = font_find_glyph(draw->style.font, codepoint);
    if (glyph == NULL) {
        return;
    }
    bool digit = draw->digit_width != 0 && codepoint >= '0' && codepoint <= '9';
    int cell = digit ? draw->digit_width : glyph->advance;
    if (glyph->codepoint != codepoint) {
        bool visible = draw_missing_box(draw->canvas, draw->style.color, glyph,
                                        (Rect){draw->pen.x, draw->pen.y, cell, 0});
        if (visible && !font_pack_extra_attached() &&
            ((codepoint >= 0x0530 && codepoint <= 0x1FFF) ||
             (codepoint >= 0x3000 && codepoint <= 0xD7AF) ||
             (codepoint >= 0xF900 && codepoint <= 0xFFEF && (codepoint >> 4) != 0xFE0))) {
            missing_cjk = true;
        }
        codepoint = 0;
    } else {
        Point at = {draw->pen.x + (cell - glyph->advance) / 2, draw->pen.y};
        if (cell == 0) {
            adjust_mark(draw->style.font, glyph, &at, &draw->marks);
        }
        draw_glyph(draw->canvas, draw->style, glyph, at);
    }
    if (cell != 0) {
        draw->marks.base = codepoint;
        draw->marks.prev_advance = cell;
        draw->marks.has_upper = false;
    }
    draw->pen.x += cell;
}

CORE_COLD __attribute__((noinline)) static int draw_span_bidi(DrawCursor *draw,
                                                              const TextSpan *span, bool base_rtl)
{
    uint32_t visual[TEXT_BIDI_MAX];
    bool overflow = bidi_exceeds_max(span->start, span->byte_count);
    size_t count = text_bidi_visual(span->start, span->byte_count, base_rtl, visual,
                                    overflow ? TEXT_BIDI_MAX - 1 : TEXT_BIDI_MAX);
    if (overflow && base_rtl) {
        draw_codepoint(draw, ELLIPSIS_CODEPOINT);
    }
    for (size_t index = 0; index < count; index++) {
        draw->marks.next = index + 1 < count ? visual[index + 1] : 0;
        draw_codepoint(draw, visual[index]);
    }
    if (overflow && !base_rtl) {
        draw_codepoint(draw, ELLIPSIS_CODEPOINT);
    }
    return draw->pen.x;
}

__attribute__((noinline)) static int draw_span_core(Canvas *canvas, const TextStyle *style,
                                                    Point pen, const TextSpan *span, int dir,
                                                    void (*service)(void))
{
    DrawCursor draw = {
        .canvas = canvas,
        .style = *style,
        .pen = pen,
        /* A right-to-left line starts where its measured width puts it: its digits keep theirs. */
        .digit_width = style->tabular && dir <= 0 ? text_digit_width(style->font) : 0,
        .marks = {0, 0, NULL, NULL, 0, false},
        .service = text_service != NULL ? text_service : service,
        .drawn = 0,
    };
    if (dir > 0 || text_bidi_has_rtl(span->start, span->byte_count)) {
        bool base_rtl =
            dir >= 0 ? dir != 0 : text_bidi_is_rtl(span->start, span->byte_count, false);
        return draw_span_bidi(&draw, span, base_rtl);
    }
    draw.marks.cursor = span->start;
    draw.marks.end = span->start + span->byte_count;
    while (draw.marks.cursor < draw.marks.end) {
        uint32_t codepoint = utf8_next(&draw.marks.cursor);
        if (codepoint == 0) {
            break;
        }
        draw_codepoint(&draw, codepoint);
    }
    return draw.pen.x;
}

int text_draw_span_dir_serviced(Canvas *canvas, TextStyle style, Point pen, TextSpan span,
                                bool base_rtl, void (*service)(void))
{
    return draw_span_core(canvas, &style, pen, &span, base_rtl ? 1 : 0, service);
}

int text_draw_span_dir(Canvas *canvas, TextStyle style, Point pen, TextSpan span, bool base_rtl)
{
    return draw_span_core(canvas, &style, pen, &span, base_rtl ? 1 : 0, NULL);
}

int text_draw_span_serviced(Canvas *canvas, TextStyle style, Point pen, TextSpan span,
                            void (*service)(void))
{
    return draw_span_core(canvas, &style, pen, &span, -1, service);
}

int text_draw_span(Canvas *canvas, TextStyle style, Point pen, TextSpan span)
{
    return draw_span_core(canvas, &style, pen, &span, -1, NULL);
}

enum {
    SUBPIXEL_BITS = 8,
    SUBPIXEL_ONE = 1 << SUBPIXEL_BITS,
    SUBPIXEL_MASK = SUBPIXEL_ONE - 1,
    FULL_LEVEL = 15,
    EDGE_FLOOR = 4,
    EDGE_CEILING = 11
};

static int level_at(const uint8_t *bitmap, const Glyph *glyph, int x, int y)
{
    if (x < 0 || y < 0 || x >= glyph->width || y >= glyph->height) {
        return 0;
    }
    return font_bitmap_level(bitmap, glyph, x, y);
}

static int source_position(int target, int scale)
{
    return ((2 * target + 1) * (SUBPIXEL_ONE / 2)) / scale + SUBPIXEL_ONE / 2;
}

static uint8_t smoothed_level(const uint8_t *bitmap, const Glyph *glyph, int source_x, int top,
                              int down)
{
    int left = (source_x >> SUBPIXEL_BITS) - 1;
    int across = source_x & SUBPIXEL_MASK;
    int upper = level_at(bitmap, glyph, left, top) * (SUBPIXEL_ONE - across) +
                level_at(bitmap, glyph, left + 1, top) * across;
    int lower = level_at(bitmap, glyph, left, top + 1) * (SUBPIXEL_ONE - across) +
                level_at(bitmap, glyph, left + 1, top + 1) * across;
    int level = (upper * (SUBPIXEL_ONE - down) + lower * down) >> (2 * SUBPIXEL_BITS);
    int sharpened = (level - EDGE_FLOOR) * FULL_LEVEL / (EDGE_CEILING - EDGE_FLOOR);
    return (uint8_t)(sharpened < 0 ? 0 : sharpened > FULL_LEVEL ? FULL_LEVEL : sharpened);
}

CORE_COLD void text_draw_glyph_scaled(Canvas *canvas, TextStyle style, Rect box, uint32_t codepoint,
                                      int scale)
{
    const Glyph *glyph = font_find_glyph(style.font, codepoint);
    if (glyph == NULL || scale < 1) {
        return;
    }
    int width = glyph->width * scale;
    int height = glyph->height * scale;
    Rect area = {box.x + (box.width - width) / 2, box.y + (box.height - height) / 2, width, height};
    Rect visible = rect_intersection(rect_intersection(area, box), canvas->clip);
    const uint8_t *bitmap = font_glyph_bitmap(style.font, glyph);
    for (int y = visible.y; y < visible.y + visible.height; y++) {
        int source_y = source_position(y - area.y, scale);
        int top = (source_y >> SUBPIXEL_BITS) - 1;
        int down = source_y & SUBPIXEL_MASK;
        for (int x = visible.x; x < visible.x + visible.width; x++) {
            int source_x = source_position(x - area.x, scale);
            uint8_t level = smoothed_level(bitmap, glyph, source_x, top, down);
            if (level > 0) {
                canvas_blend_pixel(canvas, (Point){x, y}, style.color, level);
            }
        }
    }
}
