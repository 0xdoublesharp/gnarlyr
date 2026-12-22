#pragma once

#include <stdbool.h>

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
    bool coarse;
} Quad;

typedef struct QuadLight {
    uint16_t left;
    uint16_t right;
} QuadLight;

enum {
    IMAGE_TILE_SOURCE = 222
};

typedef struct TileLight {
    int level;
    int clear;
    int dark;
    int hidden_first;
    int hidden_last;
    bool across;
} TileLight;

typedef struct ImageTile {
    const Color *(*rows)(void *context, int row);
    void *context;
    int source;
    int pixels;
    Rect area;
    const TileLight *light;
} ImageTile;

void image_draw_quad(Canvas *canvas, Image image, Quad quad);
void image_draw_quad_lit(Canvas *canvas, Image image, Quad quad, QuadLight light);
void image_draw_quad_smooth(Canvas *canvas, Image image, Quad quad, QuadLight light);
void image_draw_cover_bicubic(Canvas *canvas, Image image, Rect area);
void image_draw_reflection(Canvas *canvas, Image image, Quad quad, QuadLight light, int rows);
void image_fill_quad(Canvas *canvas, Quad quad, Color color);
bool image_draw_tile(Canvas *canvas, const ImageTile *tile, Rect part);
const Color *image_tile_rows(void *context, int row);
