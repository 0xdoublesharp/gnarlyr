#include <stddef.h>

#include "image_columns.h"

enum {
    MIX_BITS = 5,
    MIX_ONE = 1 << MIX_BITS,
    MIX_DROP = IMAGE_STEP_SHIFT - MIX_BITS,
    LIGHT_SHIFT = 8,
    SHADOW_LIGHT = 128,
    SHADOW_STEP = 20
};

static const uint32_t CHANNELS = 0x07E0F81Fu;

typedef struct TileRow {
    const Color *top;
    const Color *bottom;
    unsigned weight;
    int light;
} TileRow;

static uint32_t spread(Color color)
{
    return ((uint32_t)color | (uint32_t)color << 16) & CHANNELS;
}

static int light_along(const TileLight *light, int along)
{
    int near = image_max(light->hidden_first - along, along - light->hidden_last + 1);
    int shade = image_min(COLOR_LIGHT_FULL, SHADOW_LIGHT + image_max(near, 0) * SHADOW_STEP);
    int span = light->dark - light->clear;
    int left = image_max(image_min(light->dark - along, span), 0);
    return ((light->level * left / span * left / span) * shade) >> LIGHT_SHIFT;
}

typedef struct TileStep {
    uint32_t step;
    int32_t last;
} TileStep;

static TileStep tile_step(int source, int length)
{
    return (TileStep){((uint32_t)source << IMAGE_STEP_SHIFT) / (uint32_t)length,
                      (source - 1) << IMAGE_STEP_SHIFT};
}

static uint32_t source_at(TileStep step, int offset)
{
    int32_t at =
        (int32_t)(step.step * (uint32_t)offset + step.step / 2) - (1 << (IMAGE_STEP_SHIFT - 1));
    return (uint32_t)(at < 0 ? 0 : at > step.last ? step.last : at);
}

static uint32_t mix_down(TileRow row, int column, int light)
{
    unsigned bottom = (row.weight * (unsigned)light) >> LIGHT_SHIFT;
    unsigned top = (((unsigned)light) >> (LIGHT_SHIFT - MIX_BITS)) - bottom;
    return ((spread(row.top[column]) * top + spread(row.bottom[column]) * bottom) >> MIX_BITS) &
           CHANNELS;
}

static uint32_t lit_column(const ImageTile *tile, TileRow row, int column)
{
    column = image_min(column, tile->source - 1);
    int light = row.light;
    if (tile->light->across) {
        light = light_along(tile->light, tile->area.x + column * tile->area.width / tile->source);
    }
    return mix_down(row, column, light);
}

static void draw_row(Canvas *canvas, const ImageTile *tile, Rect part, TileRow row)
{
    TileStep step = tile_step(tile->source, tile->area.width);
    int held = -2;
    uint32_t left = 0;
    uint32_t right = 0;
    Color *target = image_pixel_address(canvas, part.x, part.y);
    for (int offset = part.x - tile->area.x; part.width > 0; offset++, part.width--) {
        uint32_t at = source_at(step, offset);
        int column = (int)(at >> IMAGE_STEP_SHIFT);
        if (column != held) {
            left = column == held + 1 ? right : lit_column(tile, row, column);
            right = lit_column(tile, row, column + 1);
            held = column;
        }
        unsigned weight = (at >> MIX_DROP) & (MIX_ONE - 1);
        uint32_t mixed = ((left * (MIX_ONE - weight) + right * weight) >> MIX_BITS) & CHANNELS;
        *target++ = (Color)(mixed | mixed >> 16);
    }
}

bool image_draw_tile(Canvas *canvas, const ImageTile *tile, Rect part)
{
    part = rect_intersection(canvas->clip, rect_intersection(tile->area, part));
    int bottom = part.y + part.height;
    if (rect_is_empty(part)) {
        return true;
    }
    TileStep step = tile_step(tile->source, tile->area.height);
    for (; part.y < bottom; part.y++) {
        uint32_t at = source_at(step, part.y - tile->area.y);
        int row = (int)(at >> IMAGE_STEP_SHIFT);
        const Color *top = tile->rows(tile->context, row);
        if (top == NULL) {
            return false;
        }
        draw_row(canvas, tile, part,
                 (TileRow){.top = top,
                           .bottom = row + 1 < tile->source ? top + tile->source : top,
                           .weight = (at >> MIX_DROP) & (MIX_ONE - 1),
                           .light = light_along(tile->light, part.y)});
    }
    return true;
}

const Color *image_tile_rows(void *context, int row)
{
    const Image *image = context;
    return image->pixels + row * image->width;
}
