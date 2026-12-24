#include "ui/record_art.h"

#include <stddef.h>
#include <stdint.h>

#include "ui/brand_mark.h"

enum {
    WHOLE = 64
};

static const uint8_t SIZES[] = {WHOLE, 63, 54, 53, 45, 44, 36, 35, 23, 3};

void record_art_draw(Canvas *canvas, Rect area, const ThemeColors *colors)
{
    int size = area.width < area.height ? area.width : area.height;
    Color body = color_blend(colors->background, colors->text, 2);
    Color inks[] = {color_blend(body, colors->text, 5), body, color_blend(body, colors->text, 3),
                    color_blend(body, colors->accent, 11), colors->background};
    int across = 0;
    for (size_t layer = 0; layer < sizeof SIZES; layer++) {
        // Each groove is the rim of the disc under it, so every ring keeps the same width.
        across = layer < 8 && (layer & 1u) ? across - 2 : SIZES[layer] * size / WHOLE;
        across -= (size - across) & 1;
        size_t kind = layer == 0 ? 0 : layer >= 8 ? layer - 5 : (layer & 1u) ? 1 : 2;
        brand_mark_disc(canvas,
                        (Rect){area.x + (area.width - across) / 2,
                               area.y + (area.height - across) / 2, across, across},
                        inks[kind]);
    }
}
