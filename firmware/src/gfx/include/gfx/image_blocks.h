#pragma once

#include <stdint.h>

#include "gfx/image.h"

enum {
    IMAGE_BLOCK_SIDE = 4
};

typedef struct ImageBlock {
    Color ends[2];
    uint8_t picks[IMAGE_BLOCK_SIDE];
} ImageBlock;

void image_blocks_pack(const Image *rows, ImageBlock *blocks);
void image_blocks_row(const ImageBlock *blocks, int row, Color *pixels, int count);
