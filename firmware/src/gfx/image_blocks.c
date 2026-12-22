#include "gfx/image_blocks.h"

#include "image_columns.h"

enum {
    BLOCK_PIXELS = IMAGE_BLOCK_SIDE * IMAGE_BLOCK_SIDE,
    PICK_BITS = 2,
    PICK_LAST = (1 << PICK_BITS) - 1,
    SHADE_SHIFT = 3,
    SHADE_FAR = 5,
    SHADE_NEAR = 3
};

static unsigned gap(unsigned first, unsigned second)
{
    return first > second ? first - second : second - first;
}

static unsigned distance(Color first, Color second)
{
    return 2 * gap(first >> 11, second >> 11) + gap(first >> 5 & 63, second >> 5 & 63) +
           2 * gap(first & 31, second & 31);
}

static Color farthest(const Color *colors, Color from)
{
    Color found = from;
    unsigned most = 0;
    for (int index = 0; index < BLOCK_PIXELS; index++) {
        unsigned away = distance(colors[index], from);
        if (away > most) {
            most = away;
            found = colors[index];
        }
    }
    return found;
}

static void pack_block(const Color *colors, ImageBlock *block)
{
    block->ends[0] = farthest(colors, colors[0]);
    block->ends[1] = farthest(colors, block->ends[0]);
    unsigned picks = 0;
    for (int index = 0; index < BLOCK_PIXELS; index++) {
        unsigned near = distance(colors[index], block->ends[0]);
        unsigned span = near + distance(colors[index], block->ends[1]);
        unsigned pick = span > 0 ? (PICK_LAST * near + span / 2) / span : 0;
        picks = picks >> PICK_BITS | pick << (IMAGE_BLOCK_SIDE - 1) * PICK_BITS;
        block->picks[index / IMAGE_BLOCK_SIDE] = (uint8_t)picks;
    }
}

void image_blocks_pack(const Image *rows, ImageBlock *blocks)
{
    for (int left = 0; left < rows->width; left += IMAGE_BLOCK_SIDE) {
        Color colors[BLOCK_PIXELS];
        for (int index = 0; index < BLOCK_PIXELS; index++) {
            int x = image_min(left + index % IMAGE_BLOCK_SIDE, rows->width - 1);
            int y = image_min(index / IMAGE_BLOCK_SIDE, rows->height - 1);
            colors[index] = rows->pixels[y * rows->width + x];
        }
        pack_block(colors, blocks++);
    }
}

static Color joined(uint32_t spread)
{
    return (Color)(spread | spread >> 16);
}

void image_blocks_row(const ImageBlock *blocks, int row, Color *pixels, int count)
{
    for (Color *end = pixels + count; pixels < end; blocks++) {
        uint32_t first = IMAGE_SPREAD(blocks->ends[0]);
        uint32_t last = IMAGE_SPREAD(blocks->ends[1]);
        uint32_t near = (first * SHADE_FAR + last * SHADE_NEAR) >> SHADE_SHIFT & IMAGE_CHANNELS;
        Color shades[] = {blocks->ends[0], joined(near), joined(first + last - near),
                          blocks->ends[1]};
        unsigned picks = blocks->picks[row];
        for (int index = 0; index < IMAGE_BLOCK_SIDE; index++) {
            *pixels++ = shades[picks & PICK_LAST];
            picks >>= PICK_BITS;
        }
    }
}
