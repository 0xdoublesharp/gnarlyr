#pragma once

#include "gfx/font_pack.h"

typedef struct FontPackExtra {
    FontPackReader reader;
    uint32_t start[FONT_PACK_EXTRA_FACES];
    uint32_t size[FONT_PACK_EXTRA_FACES];
    uint32_t language_count;
    char languages[FONT_PACK_EXTRA_LANGUAGES * FONT_PACK_LANGUAGE_BYTES];
} FontPackExtra;

bool font_pack_decode_extra(FontPackExtra *extra, const uint8_t *header, uint32_t size);
