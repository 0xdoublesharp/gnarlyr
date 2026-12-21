#include "ui/brand_mark.h"

enum {
    SUB_SHIFT = 4,
    SUB = 1 << SUB_SHIFT,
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

static int row_inset(const Round *round, int row)
{
    int reach = round->radius - (2 * row + 1) * SUB / 2;
    if (reach < 0) {
        reach = -reach;
    }
    return reach >= round->radius
               ? -1
               : round->radius - root_of(round->radius * round->radius - reach * reach);
}

static void blend_at(Canvas *canvas, Point point, Color color, int cover)
{
    canvas_blend_pixel(canvas, point, color, (uint8_t)(cover * COLOR_ALPHA_OPAQUE / SUB));
}

static void fill_row(Canvas *canvas, const Round *round, int row, bool smooth)
{
    int inset = row_inset(round, row);
    const int *gaps = round->gaps;
    if (inset < 0 || (row >= gaps[0] && row < gaps[1]) || (row >= gaps[2] && row < gaps[3])) {
        return;
    }
    if (!smooth) {
        inset = (inset + SUB / 2) & ~(SUB - 1);
    }
    int left = round->box.x * SUB + inset;
    int right = (round->box.x + round->box.width) * SUB - inset;
    int first = (left + SUB - 1) >> SUB_SHIFT;
    int last = right >> SUB_SHIFT;
    if (first >= last) {
        return;
    }
    canvas_fill_rect(canvas, (Rect){first, round->box.y + row, last - first, 1}, round->color);
    blend_at(canvas, (Point){first - 1, round->box.y + row}, round->color, first * SUB - left);
    blend_at(canvas, (Point){last, round->box.y + row}, round->color, right - last * SUB);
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
