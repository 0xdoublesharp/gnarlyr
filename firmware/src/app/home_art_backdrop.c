#include "home_art.h"

#include "gfx/gradient.h"

static void draw_horizon(Canvas *canvas, Rect area, const Theme *theme)
{
    int top = area.y + area.height / 2;
    int height = area.y + area.height - top;
    Color ink = color_between(theme->colors.divider, theme->colors.accent, 1, 3);
    for (int line = 0; line < 7; line++) {
        canvas_fill_rect(canvas, (Rect){area.x, top + line * line * height / 36, area.width, 1},
                         ink);
    }
    int mid = area.x + area.width / 2;
    for (int y = 0; y < height; y++) {
        int step = 6 + y * area.width / (height * 5);
        for (int ray = -5; ray <= 5; ray++) {
            canvas_fill_rect(canvas, (Rect){mid + ray * step, top + y, 1, 1}, ink);
        }
    }
}

void home_art_draw_backdrop(Canvas *canvas, Rect area, const Theme *theme)
{
    Canvas clipped = canvas_clipped(canvas, area);
    gradient_backdrop(&clipped, area, theme->colors.backdrop_top, theme->colors.backdrop_bottom);
    if (theme->horizon && !rect_is_empty(clipped.clip)) {
        draw_horizon(&clipped, area, theme);
    }
}
