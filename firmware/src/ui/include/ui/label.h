#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "gfx/text.h"
#include "ui/marquee.h"

typedef struct LabelFit {
    size_t byte_count;
    bool ellipsis;
} LabelFit;

typedef struct Label {
    Rect area;
    const char *text;
} Label;

typedef struct Marquee {
    int offset;
    int gap;
    Color fade;
    bool fades;
} Marquee;

LabelFit label_fit(const Font *font, const char *text, int max_width);
int label_baseline(const Font *font, Rect area);
Rect label_centered_area(const Font *font, Rect bounds, const char *text);
/* A right-to-left page lines up every name on the right, also one in Latin letters. */
void label_line_up(const Font *font, Label *label);
void label_draw(Canvas *canvas, TextStyle style, Label label);
void label_draw_serviced(Canvas *canvas, TextStyle style, Label label, void (*service)(void));
size_t label_wrap_line(const Font *font, const char *text, int max_width);
int label_wrap_count(const Font *font, const char *text, int max_width);
bool label_wraps_whole(const Font *font, const char *text, int max_width);
const Font *label_fitting_font(const Font *font, const Font *smaller, const char *text,
                               int max_width);
void label_draw_wrapped(Canvas *canvas, TextStyle style, Label label);
void label_draw_wrapped_serviced(Canvas *canvas, TextStyle style, Label label,
                                 void (*service)(void));
void label_draw_paragraph(Canvas *canvas, TextStyle style, Label label);
enum {
    MARQUEE_DRAW_CENTERED = 1,
    MARQUEE_DRAW_FADES = 2
};

void label_draw_scrolling(Canvas *canvas, TextStyle style, Label label, Marquee marquee);
void label_draw_marquee(Canvas *canvas, TextStyle style, Label label, const MarqueeTiming *timing,
                        uint32_t elapsed_ms, Color fade, uint8_t flags);
