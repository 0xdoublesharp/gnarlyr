#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "core/cover_sizes.h"

enum {
    COVER_GRID_SIZE = COVER_BUILD_SIZE,
    // Use shorter bands on the Neo to stay within the same decoder arena.
    COVER_GRID_BAND_ROWS = COVER_BUILD_SIZE == COVER_MAX_SIZE ? 48 : 56,
    COVER_GRID_HALF = COVER_HALF_SIZE,
    COVER_GRID_CELLS = COVER_GRID_BAND_ROWS * COVER_GRID_SIZE,
    COVER_GRID_FULL_CELLS = COVER_GRID_SIZE * COVER_GRID_SIZE,
    COVER_GRID_HALF_CELLS = COVER_GRID_HALF * COVER_GRID_HALF,
    COVER_GRID_CHANNELS = 3,
    COVER_GRID_BLACK = 3,
    COVER_GRID_LIMIT = 16384,
    COVER_GRID_BLOCK_OUTPUTS = 8,
    COVER_GRID_WEIGHT_ONE = 512,
    COVER_GRID_COLUMN_LIMIT = 512
};

typedef enum CoverColor {
    COVER_COLOR_GRAY,
    COVER_COLOR_RGB,
    COVER_COLOR_YCBCR,
    COVER_COLOR_CMYK,
    COVER_COLOR_CMYK_INVERTED,
    COVER_COLOR_YCCK
} CoverColor;

typedef struct CoverRect {
    uint32_t x;
    uint32_t y;
    uint32_t width;
    uint32_t height;
} CoverRect;

typedef struct CoverSpan {
    uint32_t first;
    uint32_t count;
    uint16_t weights[COVER_GRID_SIZE];
} CoverSpan;

typedef struct CoverBand {
    uint32_t first;
    uint32_t rows;
} CoverBand;

typedef struct CoverHalfFold {
    uint32_t sums[COVER_GRID_HALF][COVER_GRID_CHANNELS];
} CoverHalfFold;

typedef struct CoverGrid {
    uint32_t start_x;
    uint32_t start_y;
    uint32_t span;
    uint32_t sample_width[COVER_GRID_CHANNELS];
    uint32_t sample_height[COVER_GRID_CHANNELS];
    uint32_t column_first[COVER_GRID_CHANNELS];
    uint32_t column_count[COVER_GRID_CHANNELS];
    uint32_t columns[COVER_GRID_CHANNELS][COVER_GRID_COLUMN_LIMIT];
    uint32_t totals_x[COVER_GRID_CHANNELS][COVER_GRID_SIZE];
    uint32_t totals_y[COVER_GRID_CHANNELS][COVER_GRID_SIZE];
    int32_t row[COVER_GRID_CHANNELS][COVER_GRID_SIZE];
    int32_t sums[COVER_GRID_CHANNELS][COVER_GRID_CELLS];
    int32_t *black;
    uint32_t orientation;
    uint32_t band_first;
    uint32_t band_rows;
    bool band_along_x;
    uint32_t cached_y;
    uint32_t cached_height;
    CoverSpan cached_rows;
} CoverGrid;

bool cover_grid_init(CoverGrid *grid, uint32_t width, uint32_t height);
void cover_grid_select_band(CoverGrid *grid, uint32_t orientation, CoverBand band);
bool cover_grid_attach_black(CoverGrid *grid, int32_t *plane);
void cover_grid_set_sampling(CoverGrid *grid, uint32_t channel, uint32_t width, uint32_t height);
bool cover_grid_touches(const CoverGrid *grid, CoverRect rect);
bool cover_grid_row_past(const CoverGrid *grid, uint32_t y);
void cover_grid_add(CoverGrid *grid, uint32_t channel, CoverRect rect, int32_t value);
void cover_grid_add_block(CoverGrid *grid, uint32_t channel, CoverRect block,
                          const int32_t *samples, uint32_t outputs);
void cover_grid_add_color(CoverGrid *grid, CoverRect rect, const int32_t *values,
                          uint32_t channels);
void cover_grid_row_start(CoverGrid *grid);
void cover_grid_row_pixel(CoverGrid *grid, uint32_t x, const int32_t *values, uint32_t channels);
void cover_grid_row_finish(CoverGrid *grid, uint32_t y, uint32_t channels);
void cover_grid_render_band(CoverGrid *grid, CoverColor color, CoverBand band, uint16_t *pixels);
void cover_grid_fold_half(CoverHalfFold *fold, const uint16_t *band, CoverBand slice,
                          uint16_t *half);
