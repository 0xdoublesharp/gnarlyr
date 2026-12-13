#pragma once

#include "gfx/font.h"

extern const Font FONT_INTER_REGULAR_16;
extern const Font FONT_INTER_REGULAR_22;
extern const Font FONT_INTER_SEMIBOLD_22;
extern const Font FONT_INTER_REGULAR_18;
extern const Font FONT_INTER_SEMIBOLD_18;
extern const Font FONT_INTER_REGULAR_26;
extern const Font FONT_INTER_SEMIBOLD_26;

#if BOARD_COMPACT_DISPLAY
enum {
    FONT_BOOT_BYTES = 0
};
#else
enum {
    FONT_BOOT_BYTES = 4481
};
void fonts_prepare(void);
#endif
