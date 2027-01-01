#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "gfx/color.h"

enum {
    TEXT_SPY_CAPACITY = 1024,
    TEXT_SPY_TEXT = 224,
    TEXT_SPY_BEHIND = 16
};

typedef struct TextSpyEntry {
    char shown[TEXT_SPY_TEXT];
    char rest[TEXT_SPY_TEXT];
    const void *font;
    int baseline;
    Color color;
    uint8_t behind_count;
    Color behind[TEXT_SPY_BEHIND];
    uint32_t behind_pixels[TEXT_SPY_BEHIND];
    uint32_t box_pixels;
} TextSpyEntry;

typedef struct TextSpyCut {
    char text[TEXT_SPY_TEXT];
    int baseline;
} TextSpyCut;

void text_spy_reset(void);
int text_spy_cut_count(void);
const TextSpyCut *text_spy_cut(int index);
int text_spy_count(void);
const TextSpyEntry *text_spy_entry(int index);
void text_spy_sample_backgrounds(bool enabled);
