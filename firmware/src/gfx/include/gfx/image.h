#pragma once

#include <stdbool.h>

#include "core/cover_sizes.h"
#include "gfx/canvas.h"

typedef struct Image {
    const Color *pixels;
    int width;
    int height;
} Image;

typedef struct Quad {
    int left;
    int width;
    int left_top;
    int left_height;
    int right_top;
    int right_height;
} Quad;

enum {
    IMAGE_TILE_SOURCE = COVER_MAX_SIZE
};

typedef struct TileLight {
    int level;
    int clear;
    int dark;
    int hidden_first;
    int hidden_last;
    Color background;
    bool across;
} TileLight;

typedef struct ImageTile {
    const Color *(*rows)(void *context, int row);
    void *context;
    int source;
    bool coarse;
    Rect area;
    const TileLight *light; // NULL draws the image at full brightness.
} ImageTile;

void image_draw_quad(Canvas *canvas, Image image, Quad quad);
void image_draw_quad_smooth(Canvas *canvas, Image image, Quad quad);
void image_draw_cover_bicubic(Canvas *canvas, Image image, Rect area);
bool image_draw_tile(Canvas *canvas, const ImageTile *tile, Rect part);
const Color *image_tile_rows(void *context, int row);
