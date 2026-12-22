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

typedef struct TileRow {
    const Color *top;
    const Color *bottom;
    unsigned weight;
} TileRow;

typedef struct TileWork {
    uint32_t mixed[IMAGE_TILE_SOURCE + 2];
    uint8_t levels[IMAGE_TILE_SOURCE];
    int level;
    uint32_t background;
} TileWork;

typedef struct TileSpan {
    uint32_t position;
    uint32_t step;
    int pixels;
    int below;
} TileSpan;

static int light_along(const TileLight *light, int along)
{
    int near = image_max(light->hidden_first - along, along - light->hidden_last + 1);
    int shade = image_min(COLOR_LIGHT_FULL, SHADOW_LIGHT + image_max(near, 0) * SHADOW_STEP);
    int span = light->dark - light->clear;
    int left = image_max(image_min(light->dark - along, span), 0);
    return ((light->level * left / span * left / span) * shade) >> (2 * LIGHT_SHIFT - MIX_BITS);
}

static uint32_t step_of(int source, int length)
{
    return ((uint32_t)source << IMAGE_STEP_SHIFT) / (uint32_t)length;
}

static uint32_t position_at(uint32_t step, int offset, int pixels)
{
    return step * (uint32_t)offset + step * (uint32_t)pixels / 2 + (1u << (IMAGE_STEP_SHIFT - 1));
}

static void fill_levels(const ImageTile *tile, int along, TileWork *work)
{
    bool across = tile->light->across;
    int level = across ? 0 : light_along(tile->light, along);
    if (level == work->level) {
        return;
    }
    work->level = level;
    for (int column = 0; column < tile->source; column++) {
        if (across) {
            along = tile->area.x + column * tile->area.width / tile->source;
            level = light_along(tile->light, along);
        }
        work->levels[column] = (uint8_t)level;
    }
}

static void mix_rows(TileRow row, TileWork *work, int count)
{
    uint32_t *mixed = work->mixed;
    const uint8_t *levels = work->levels;
    unsigned weight = row.weight;
    uint32_t background = work->background;
    uint32_t color = 0;
    for (int column = 0; column < count; column++) {
        unsigned level = levels[column];
        unsigned below = weight * level >> MIX_BITS;
        color = (IMAGE_SPREAD(row.top[column]) * (level - below) +
                 IMAGE_SPREAD(row.bottom[column]) * below + background * (MIX_ONE - level)) >>
                    MIX_BITS &
                IMAGE_CHANNELS;
        *++mixed = color;
    }
    mixed[1] = color;
    work->mixed[0] = work->mixed[1];
}

static void stretch_row(const uint32_t *mixed, const TileSpan *span, Color *target, int count)
{
    uint32_t position = span->position;
    int wide = span->pixels;
    int below = span->below;
    while (count > 0) {
        const uint32_t *pair = &mixed[position >> IMAGE_STEP_SHIFT];
        unsigned right = position >> MIX_DROP & (MIX_ONE - 1);
        uint32_t color = (pair[0] * (MIX_ONE - right) + pair[1] * right) >> MIX_BITS;
        color &= IMAGE_CHANNELS;
        color |= color >> 16;
        int beside = count > 1 ? wide - 1 : 0;
        target[0] = (Color)color;
        target[beside] = (Color)color;
        target[below] = (Color)color;
        target[below + beside] = (Color)color;
        target += wide;
        count -= wide;
        position += span->step;
    }
}

static bool tile_row(const ImageTile *tile, int y, TileRow *row)
{
    uint32_t at = position_at(step_of(tile->source, tile->area.height), y, tile->pixels);
    int below = (int)(at >> IMAGE_STEP_SHIFT);
    int above = image_max(below - 1, 0);
    row->top = tile->rows(tile->context, above);
    row->bottom = row->top;
    row->weight = at >> MIX_DROP & (MIX_ONE - 1);
    if (row->top != NULL && below > above && below < tile->source) {
        row->bottom += tile->source;
    }
    return row->top != NULL;
}

bool image_draw_tile(Canvas *canvas, const ImageTile *tile, Rect part)
{
    part = rect_intersection(canvas->clip, rect_intersection(tile->area, part));
    if (rect_is_empty(part)) {
        return true;
    }
    TileWork work;
    work.level = -1;
    work.background = IMAGE_SPREAD(tile->light->background);
    int stride = canvas->bounds.width;
    TileSpan span = {.step = step_of(tile->source, tile->area.width), .pixels = tile->pixels};
    span.position = position_at(span.step, part.x - tile->area.x, span.pixels);
    span.step *= (uint32_t)span.pixels;
    int first = part.y - tile->area.y;
    Color *target = image_pixel_address(canvas, part.x, part.y);
    for (int offset = first; offset < first + part.height;) {
        int start = offset - offset % tile->pixels;
        int next = image_min(start + tile->pixels, first + part.height);
        TileRow row;
        if (!tile_row(tile, start, &row)) {
            return false;
        }
        fill_levels(tile, tile->area.y + start, &work);
        mix_rows(row, &work, tile->source);
        span.below = (next - offset - 1) * stride;
        stretch_row(work.mixed, &span, target, part.width);
        target += (next - offset) * stride;
        offset = next;
    }
    return true;
}

const Color *image_tile_rows(void *context, int row)
{
    const Image *image = context;
    return image->pixels + row * image->width;
}
