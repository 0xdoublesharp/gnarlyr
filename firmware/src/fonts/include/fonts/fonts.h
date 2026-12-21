#pragma once

#include "gfx/font.h"

extern const Font FONT_INTER_REGULAR_16;
extern const Font FONT_INTER_REGULAR_22;
extern const Font FONT_INTER_SEMIBOLD_22;
extern const Font FONT_INTER_REGULAR_18;
extern const Font FONT_INTER_SEMIBOLD_18;
extern const Font FONT_INTER_REGULAR_26;
extern const Font FONT_INTER_SEMIBOLD_26;

enum {
    FONT_BOOT_TABLE_BYTES = 1080,
    FONT_BOOT_BYTES = 5564
};
void fonts_prepare(void);
