#pragma once

#include <stddef.h>

#include "gfx/canvas.h"
#include "gfx/font.h"

typedef struct TextStyle {
    const Font *font;
    Color color;
    bool tabular;
} TextStyle;

typedef struct TextSpan {
    const char *start;
    size_t byte_count;
} TextSpan;

bool text_missing_cjk_seen(void);
void text_clear_missing_cjk(void);
void text_set_service(void (*service)(void));
bool text_service_active(void);
int text_measure_advance(const Font *font, uint32_t codepoint, unsigned *measured);
int text_width_until(const Font *font, const char *text, const char *end);
int text_width(const Font *font, const char *text);
int text_digit_width(const Font *font);
int text_style_width(TextStyle style, const char *text);
int text_draw(Canvas *canvas, TextStyle style, Point pen, const char *text);
int text_draw_span(Canvas *canvas, TextStyle style, Point pen, TextSpan span);
int text_draw_span_serviced(Canvas *canvas, TextStyle style, Point pen, TextSpan span,
                            void (*service)(void));
int text_draw_span_dir(Canvas *canvas, TextStyle style, Point pen, TextSpan span, bool base_rtl);
int text_draw_span_dir_serviced(Canvas *canvas, TextStyle style, Point pen, TextSpan span,
                                bool base_rtl, void (*service)(void));
static inline int text_cell_width(TextStyle style, uint32_t codepoint, int advance)
{
    bool digit = codepoint >= '0' && codepoint <= '9';
    return style.tabular && digit ? text_digit_width(style.font) : advance;
}

void text_draw_glyph_scaled(Canvas *canvas, TextStyle style, Rect box, uint32_t codepoint,
                            int scale);
