#include "gfx/gradient.h"

enum {
    DITHER_SIDE = 4,
    DITHER_MASK = DITHER_SIDE - 1,
    LEVEL_SHIFT = 4,
    LEVELS = 1 << LEVEL_SHIFT,
    RED_SHIFT = 11,
    GREEN_SHIFT = 5,
    FIVE_BITS = 31,
    SIX_BITS = 63
};

typedef struct Levels {
    int red;
    int green;
    int blue;
} Levels;

static const uint8_t THRESHOLDS[DITHER_SIDE][DITHER_SIDE] = {
    {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

static int level_between(int from, int to, int step, int steps)
{
    return from * LEVELS + (to - from) * LEVELS * step / steps;
}

static Levels row_levels(Color top, Color bottom, int step, int steps)
{
    if (steps <= 0) {
        step = steps = 1;
    }
    int green_top = top >> GREEN_SHIFT & SIX_BITS;
    int green_bottom = bottom >> GREEN_SHIFT & SIX_BITS;
    return (Levels){level_between(top >> RED_SHIFT, bottom >> RED_SHIFT, step, steps),
                    level_between(green_top, green_bottom, step, steps),
                    level_between(top & FIVE_BITS, bottom & FIVE_BITS, step, steps)};
}

static Color dithered(Levels levels, int threshold)
{
    return (Color)((levels.red + threshold) >> LEVEL_SHIFT << RED_SHIFT |
                   (levels.green + threshold) >> LEVEL_SHIFT << GREEN_SHIFT |
                   (levels.blue + threshold) >> LEVEL_SHIFT);
}

static uint32_t color_pair(Color first, Color second)
{
#if defined(__BYTE_ORDER__) && defined(__ORDER_BIG_ENDIAN__) &&                                    \
    __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    return (uint32_t)first << 16 | (uint32_t)second;
#else
    return (uint32_t)first | (uint32_t)second << 16;
#endif
}

static void fill_span(Color *pixel, int count, unsigned phase, const Color pattern[DITHER_SIDE])
{
    if (((uintptr_t)pixel & 2u) != 0 && count > 0) {
        *pixel++ = pattern[phase];
        phase = (phase + 1u) & DITHER_MASK;
        count--;
    }
    if (count >= 2) {
        /* Pack the 4-pixel Bayer cycle into two aligned 32-bit stores. */
        uint32_t first = color_pair(pattern[phase], pattern[(phase + 1u) & DITHER_MASK]);
        uint32_t second =
            color_pair(pattern[(phase + 2u) & DITHER_MASK], pattern[(phase + 3u) & DITHER_MASK]);
        for (; count >= DITHER_SIDE; count -= DITHER_SIDE, pixel += DITHER_SIDE) {
            __builtin_memcpy(pixel, &first, sizeof first);
            __builtin_memcpy(pixel + 2, &second, sizeof second);
        }
        if (count >= 2) {
            __builtin_memcpy(pixel, &first, sizeof first);
            pixel += 2;
            phase = (phase + 2u) & DITHER_MASK;
            count -= 2;
        }
    }
    if (count > 0) {
        *pixel = pattern[phase];
    }
}

static void fill_row(Color *pixel, Rect visible, int y, Levels levels)
{
    Color pattern[DITHER_SIDE];
    const uint8_t *thresholds = THRESHOLDS[(unsigned)y & DITHER_MASK];
    for (int column = 0; column < DITHER_SIDE; column++) {
        pattern[column] = dithered(levels, thresholds[column]);
    }
    fill_span(pixel, visible.width, (unsigned)visible.x & DITHER_MASK, pattern);
}

void gradient_fill(Canvas *canvas, Rect area, Color top, Color bottom)
{
    if (top == bottom) {
        canvas_fill_rect(canvas, area, top);
        return;
    }
    Rect visible = rect_intersection(canvas->clip, area);
    if (rect_is_empty(visible)) {
        return;
    }
    int offset =
        (visible.y - canvas->bounds.y) * canvas->bounds.width + (visible.x - canvas->bounds.x);
    for (int y = visible.y; y < visible.y + visible.height; y++, offset += canvas->bounds.width) {
        fill_row(&canvas->pixels[offset], visible, y,
                 row_levels(top, bottom, y - area.y, area.height - 1));
    }
}
