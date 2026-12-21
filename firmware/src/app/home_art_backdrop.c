#include "home_art.h"

#include "gfx/gradient.h"

void home_art_draw_backdrop(Canvas *canvas, Rect area, const Theme *theme)
{
    Canvas clipped = canvas_clipped(canvas, area);
    gradient_backdrop(&clipped, area, theme->colors.backdrop_top, theme->colors.backdrop_bottom);
}
