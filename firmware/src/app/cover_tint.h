#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "cover_cache.h"
#include "gfx/image.h"
#include "ui/theme.h"

typedef struct CoverTint {
    uint32_t record;
    bool tinted;
    ThemeColors colors;
} CoverTint;

extern CoverTint cover_tint;

int color_luminance(Color color);
Color color_readable(Color hue, int background);
bool cover_tint_pick(const Image *cover, const ThemeColors *base, ThemeColors *tint);
void cover_tint_update(const CoverCache *covers, const Theme *theme, bool reloaded);
void cover_tint_art_update(void *context, uint32_t now_ms);
bool cover_tint_shown(void);
void cover_tint_swap(void);
