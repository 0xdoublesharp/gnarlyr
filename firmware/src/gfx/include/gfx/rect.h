#pragma once

#include <stdbool.h>

typedef struct Point {
    int x;
    int y;
} Point;

typedef struct Rect {
    int x;
    int y;
    int width;
    int height;
} Rect;

bool rect_is_empty(Rect rect);
Rect rect_intersection(Rect first, Rect second);

static inline Rect rect_inset(Rect rect, int amount)
{
    return (Rect){rect.x + amount, rect.y + amount, rect.width - 2 * amount,
                  rect.height - 2 * amount};
}
