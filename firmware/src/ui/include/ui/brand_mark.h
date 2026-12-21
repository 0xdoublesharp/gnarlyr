#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "gfx/canvas.h"
#include "gfx/font.h"

enum {
    BRAND_MARK_SMOOTH_SIZE = 24,
    BRAND_MARK_LEAD_SHARE = 4,
    BRAND_MARK_LEAD_PARTS = 5,
    BRAND_MARK_LEAD_GAP_PARTS = 3
};

typedef struct BrandMark {
    Rect area;
    Color behind;
    uint8_t alpha;
    Color ink;
} BrandMark;

typedef struct BrandMarkGap {
    int start;
    int end;
} BrandMarkGap;

BrandMarkGap brand_mark_gap(int size, int band);
void brand_mark_disc(Canvas *canvas, Rect box, Color color);
void brand_mark_draw(Canvas *canvas, BrandMark mark);

static inline Rect brand_mark_lead_area(Rect row, const Font *font)
{
    int size = font->ascent * BRAND_MARK_LEAD_SHARE / BRAND_MARK_LEAD_PARTS;
    return (Rect){row.x, row.y + (row.height - size) / 2, size, size};
}

static inline int brand_mark_lead_step(Rect mark)
{
    return mark.width + mark.width / BRAND_MARK_LEAD_GAP_PARTS;
}
