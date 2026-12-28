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
    int first;
    int last;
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

static uint32_t position_at(uint32_t step, int offset)
{
    return step * (uint32_t)offset + step / 2 + (1u << (IMAGE_STEP_SHIFT - 1));
}

static TileSpan span_of(const ImageTile *tile, Rect part)
{
    uint32_t step = step_of(tile->source, tile->area.width);
    uint32_t position = position_at(step, part.x - tile->area.x);
    uint32_t end = position + step * (uint32_t)(part.width - 1);
    return (TileSpan){.position = position,
                      .step = step,
                      .first = image_max((int)(position >> IMAGE_STEP_SHIFT) - 1, 0),
                      .last = image_min((int)(end >> IMAGE_STEP_SHIFT) + 1, tile->source)};
}

static void fill_levels(const ImageTile *tile, int along, const TileSpan *span, TileWork *work)
{
    bool across = tile->light->across;
    int level = across ? 0 : light_along(tile->light, along);
    if (level == work->level) {
        return;
    }
    work->level = level;
    for (int column = span->first; column < span->last; column++) {
        if (across) {
            along = tile->area.x + column * tile->area.width / tile->source;
            level = light_along(tile->light, along);
        }
        work->levels[column] = (uint8_t)level;
    }
}

static void mix_rows_unlit(TileRow row, const TileSpan *span, TileWork *work)
{
    uint32_t *mixed = work->mixed + span->first;
    unsigned weight = row.weight;
    uint32_t color = 0;
    for (int column = span->first; column < span->last; column++) {
        uint32_t top = IMAGE_SPREAD(row.top[column]);
        uint32_t change = IMAGE_SPREAD(row.bottom[column]) - top;
        color = ((top << MIX_BITS) + change * weight) >> MIX_BITS & IMAGE_CHANNELS;
        *++mixed = color;
    }
    mixed[1] = color;
    work->mixed[span->first] = work->mixed[span->first + 1];
}

static void mix_rows(TileRow row, const TileSpan *span, TileWork *work)
{
    uint32_t *mixed = work->mixed + span->first;
    const uint8_t *levels = work->levels;
    unsigned weight = row.weight;
    uint32_t background = work->background;
    uint32_t color = 0;
    for (int column = span->first; column < span->last; column++) {
        unsigned level = levels[column];
        unsigned below = weight * level >> MIX_BITS;
        uint32_t top = IMAGE_SPREAD(row.top[column]);
        uint32_t change = IMAGE_SPREAD(row.bottom[column]) - top;
        color = (top * level + change * below + background * (MIX_ONE - level)) >> MIX_BITS &
                IMAGE_CHANNELS;
        *++mixed = color;
    }
    mixed[1] = color;
    work->mixed[span->first] = work->mixed[span->first + 1];
}

static void stretch_row(const uint32_t *mixed, const TileSpan *span, Color *target, int count)
{
    uint32_t position = span->position;
    uint32_t step = span->step;
    for (Color *end = target + count; target < end; target++) {
        const uint32_t *pair = &mixed[position >> IMAGE_STEP_SHIFT];
        unsigned right = position >> MIX_DROP & (MIX_ONE - 1);
        uint32_t left = pair[0];
        uint32_t color = ((left << MIX_BITS) + (pair[1] - left) * right) >> MIX_BITS;
        color &= IMAGE_CHANNELS;
        *target = (Color)(color | color >> 16);
        position += step;
    }
}

static bool tile_row(const ImageTile *tile, int y, TileRow *row)
{
    uint32_t at = position_at(step_of(tile->source, tile->area.height), y);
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

static bool mix_line(const ImageTile *tile, int y, const TileSpan *span, TileWork *work)
{
    TileRow row;
    if (!tile_row(tile, y, &row)) {
        return false;
    }
    if (tile->light == NULL) {
        mix_rows_unlit(row, span, work);
    } else {
        fill_levels(tile, tile->area.y + y, span, work);
        mix_rows(row, span, work);
    }
    return true;
}

bool image_draw_tile(Canvas *canvas, const ImageTile *tile, Rect part)
{
    part = rect_intersection(canvas->clip, rect_intersection(tile->area, part));
    if (rect_is_empty(part)) {
        return true;
    }
    TileWork work;
    work.level = -1;
    work.background = tile->light == NULL ? 0 : IMAGE_SPREAD(tile->light->background);
    TileSpan span = span_of(tile, part);
    Color *target = image_pixel_address(canvas, part.x, part.y);
    int first = part.y - tile->area.y;
    for (int y = first; y < first + part.height; y++) {
        int start = tile->coarse ? y & ~1 : y;
        if ((start == y || y == first) && !mix_line(tile, start, &span, &work)) {
            return false;
        }
        stretch_row(work.mixed, &span, target, part.width);
        target += canvas->bounds.width;
    }
    return true;
}

const Color *image_tile_rows(void *context, int row)
{
    const Image *image = context;
    return image->pixels + row * image->width;
}
