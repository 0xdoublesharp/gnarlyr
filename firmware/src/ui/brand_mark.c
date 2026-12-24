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
    Color color;
    int gaps[4];
} Round;

static int root_of(int value)
{
    int root = 0;
    for (int bit = 1 << 30; bit != 0; bit >>= 2) {
        if (value >= root + bit) {
            value -= root + bit;
            root = (root >> 1) + bit;
        } else {
            root >>= 1;
        }
    }
    return root;
}

BrandMarkGap brand_mark_gap(int size, int band)
{
    int start = (GAP_EDGES[2 * band] * size + GAP_SPAN / 2) / GAP_SPAN;
    int end = (GAP_EDGES[2 * band + 1] * size + GAP_SPAN / 2) / GAP_SPAN;
    return (BrandMarkGap){start, end > start ? end : start + 1};
}

static int row_inset(const Round *round, int depth)
{
    int reach = round->radius - depth;
    if (reach < 0) {
        reach = -reach;
    }
    return reach >= round->radius
               ? round->radius
               : round->radius - root_of(round->radius * round->radius - reach * reach);
}

// Shallow rows near the poles cross several pixels, so each row is sampled more than once.
static void blend_edges(Canvas *canvas, const Round *round, int row, Rect span)
{
    for (int x = span.x; x < span.x + span.width; x++) {
        int cover = 0;
        for (int part = 0; part < SLICES; part++) {
            int inset = row_inset(round, row * SUB + (2 * part + 1) * SUB / (2 * SLICES));
            int held = (x + 1) * SUB - inset;
            cover += held < 0 ? 0 : held > SUB ? SUB : held;
        }
        uint8_t alpha = (uint8_t)(cover * COLOR_ALPHA_OPAQUE / (SUB * SLICES));
        canvas_blend_pixel(canvas, (Point){round->box.x + x, span.y}, round->color, alpha);
        canvas_blend_pixel(canvas, (Point){round->box.x + round->box.width - 1 - x, span.y},
                           round->color, alpha);
    }
}

static void fill_row(Canvas *canvas, const Round *round, int row, bool smooth)
{
    const int *gaps = round->gaps;
    if ((row >= gaps[0] && row < gaps[1]) || (row >= gaps[2] && row < gaps[3])) {
        return;
    }
    int y = round->box.y + row;
    int first = row_inset(round, (2 * row + 1) * SUB / 2);
    if (!smooth) {
        first = (first + SUB / 2) >> SUB_SHIFT;
    } else {
        int above = row_inset(round, row * SUB + SUB / (2 * SLICES));
        int below = row_inset(round, (row + 1) * SUB - SUB / (2 * SLICES));
        int near = (above < below ? above : below) >> SUB_SHIFT;
        first = ((above > below ? above : below) + SUB - 1) >> SUB_SHIFT;
        blend_edges(canvas, round, row, (Rect){near, y, first - near, 1});
    }
    canvas_fill_rect(canvas, (Rect){round->box.x + first, y, round->box.width - 2 * first, 1},
                     round->color);
}

static void fill_round(Canvas *canvas, const Round *round)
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
    fill_round(canvas, &(Round){box, box.width * SUB / 2, color, {0, 0, 0, 0}});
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
                 color_between(mark.behind, mark.ink, mark.alpha, UINT8_MAX),
                 {upper.start, upper.end, lower.start, lower.end}};
    fill_round(canvas, &sun);
}
