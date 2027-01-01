#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cover_cache.h"
#include "gfx/image.h"
#include "settings/settings.h"
#include "ui/theme.h"

typedef struct CoverTint {
    uint32_t record;
    bool tinted;
    ThemeColors colors;
    ThemeColors room;
    ThemeColors room_from;
    ThemeColors room_goal;
    uint32_t room_turned_ms;
    ThemeColors *header;
    const void *header_screen;
    const void *kept_screen;
    Rect kept;
} CoverTint;

extern CoverTint cover_tint;

int color_luminance(Color color);
Color color_readable(Color hue, int background);
bool cover_tint_pick(const Image *cover, const ThemeColors *base, ThemeColors *tint);
void cover_tint_update(const CoverCache *covers, const Theme *theme, bool reloaded);
void cover_tint_art_update(void *context, uint32_t now_ms);
void cover_tint_swap(ThemeColors *colors);
void cover_tint_swap_playing(const Theme *theme, const CoverCache *covers);

static inline bool cover_tint_shown(const Theme *theme, const CoverCache *covers)
{
    return theme->appearance == APPEARANCE_SLEEVE && cover_tint.tinted &&
           cover_tint.record == covers->full_record;
}
