#include "ui/brand_mark.h"

enum {
    SUB_SHIFT = 4,
    SUB = 1 << SUB_SHIFT,
    SLICES = 4,
    GAP_SPAN = 192
};

static const uint8_t GAP_EDGES[] = {118, 129, 154, 167};

typedef struct Round {
    Rect box;
    int radius;
    int half;
    Color color;
    int gaps[4];
} Round;

BrandMarkGap brand_mark_gap(int size, int band)
{
    int start = (GAP_EDGES[2 * band] * size + GAP_SPAN / 2) / GAP_SPAN;
    int end = (GAP_EDGES[2 * band + 1] * size + GAP_SPAN / 2) / GAP_SPAN;
    return (BrandMarkGap){start, end > start ? end : start + 1};
}

// How far in the disc starts at a depth. Half the width at the last depth is close to the next one,
// so the square root settles in a step or two.
static int row_inset(Round *round, int depth)
{
    int reach = round->radius - depth;
    int square = round->radius * round->radius - reach * reach;
    if (square <= 0) {
        return round->radius;
    }
    do {
        round->half = (round->half + square / round->half) / 2;
    } while (round->half * round->half > square);
    return round->radius - round->half;
}

// Shallow rows near the poles cross several pixels, so each row is sampled more than once.
static int blend_edges(Canvas *canvas, Round *round, int row)
{
    int insets[SLICES];
    for (int part = 0; part < SLICES; part++) {
        insets[part] = row_inset(round, row * SUB + (2 * part + 1) * SUB / (2 * SLICES));
    }
    int above = insets[0];
    int below = insets[SLICES - 1];
    int first = ((above > below ? above : below) + SUB - 1) >> SUB_SHIFT;
    for (int x = (above < below ? above : below) >> SUB_SHIFT; x < first; x++) {
        int cover = 0;
        for (int part = 0; part < SLICES; part++) {
            int held = (x + 1) * SUB - insets[part];
            cover += held < 0 ? 0 : held > SUB ? SUB : held;
        }
        uint8_t alpha = (uint8_t)(cover * COLOR_ALPHA_OPAQUE / (SUB * SLICES));
        Point left = {round->box.x + x, round->box.y + row};
        Point right = {round->box.x + round->box.width - 1 - x, left.y};
        canvas_blend_pixel(canvas, left, round->color, alpha);
        canvas_blend_pixel(canvas, right, round->color, alpha);
    }
    return first;
}

static void fill_row(Canvas *canvas, Round *round, int row, bool smooth)
{
    const int *gaps = round->gaps;
    if ((row >= gaps[0] && row < gaps[1]) || (row >= gaps[2] && row < gaps[3])) {
        return;
    }
    int first = smooth ? blend_edges(canvas, round, row)
                       : (row_inset(round, (2 * row + 1) * SUB / 2) + SUB / 2) >> SUB_SHIFT;
    canvas_fill_rect(
        canvas, (Rect){round->box.x + first, round->box.y + row, round->box.width - 2 * first, 1},
        round->color);
}

static void fill_round(Canvas *canvas, Round *round)
{
    int first = canvas->clip.y - round->box.y;
    int last = canvas->clip.y + canvas->clip.height - round->box.y;
    first = first > 0 ? first : 0;
    last = last < round->box.height ? last : round->box.height;
    for (int row = first; row < last; row++) {
        fill_row(canvas, round, row, round->box.height >= BRAND_MARK_SMOOTH_SIZE);
    }
}

void brand_mark_disc(Canvas *canvas, Rect box, Color color)
{
    int radius = box.width * SUB / 2;
    fill_round(canvas, &(Round){box, radius, radius, color, {0, 0, 0, 0}});
}

void brand_mark_draw(Canvas *canvas, BrandMark mark)
{
    int size = mark.area.width < mark.area.height ? mark.area.width : mark.area.height;
    Rect box = {mark.area.x + (mark.area.width - size) / 2,
                mark.area.y + (mark.area.height - size) / 2, size, size};
    BrandMarkGap upper = brand_mark_gap(size, 0);
    BrandMarkGap lower = brand_mark_gap(size, 1);
    Round sun = {box,
                 size * SUB / 2,
                 size * SUB / 2,
                 color_between(mark.behind, mark.ink, mark.alpha, UINT8_MAX),
                 {upper.start, upper.end, lower.start, lower.end}};
    fill_round(canvas, &sun);
}
