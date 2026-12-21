#include "record_art.h"

#include <stddef.h>
#include <stdint.h>

#include "ui/brand_mark.h"

enum {
    WHOLE = 64,
    RIM,
    BODY,
    GROOVE,
    LABEL,
    HOLE
};

static const uint8_t LAYERS[][2] = {{WHOLE, RIM}, {63, BODY}, {54, GROOVE}, {53, BODY},
                                    {45, GROOVE}, {44, BODY}, {36, GROOVE}, {35, BODY},
                                    {23, LABEL},  {3, HOLE}};

void record_art_draw(Canvas *canvas, Rect area, const ThemeColors *colors)
{
    int size = area.width < area.height ? area.width : area.height;
    Color body = color_between(colors->background, colors->text, 1, 8);
    Color inks[] = {color_between(body, colors->text, 1, 3), body,
                    color_between(body, colors->text, 1, 6),
                    color_between(body, colors->accent, 3, 4), colors->background};
    for (size_t layer = 0; layer < sizeof LAYERS / sizeof LAYERS[0]; layer++) {
        int across = LAYERS[layer][0] * size / WHOLE;
        across -= (size - across) & 1;
        Rect disc = {area.x + (area.width - across) / 2, area.y + (area.height - across) / 2,
                     across, across};
        brand_mark_disc(canvas, disc, inks[LAYERS[layer][1] - RIM]);
    }
}
