#pragma once

#include "gfx/frame_diff.h"
#include "now_playing_screen.h"

enum {
    CASSETTE_NOW_PLAYING_FRAME_MS = 80
};

typedef struct CassetteNowPlayingLayout {
    Rect body;
    Rect label;
    Rect reels[2];
    Rect window;
} CassetteNowPlayingLayout;

static inline Rect cassette_landscape_body(const Theme *theme)
{
    int inset = theme->metrics.padding / 2;
    return (Rect){inset, 4, theme->metrics.screen_width - inset * 2,
                  theme->metrics.screen_height - 64};
}

static inline Rect cassette_landscape_metadata(Rect body)
{
    return (Rect){body.x + 20, body.y + 6, body.width - 216, 80};
}

CassetteNowPlayingLayout cassette_now_playing_layout(const Theme *theme);
int cassette_now_playing_radius(uint32_t position_ms, uint32_t duration_ms, int maximum);
void cassette_now_playing_draw(const NowPlayingScreen *screen, Canvas *canvas);
bool cassette_now_playing_animate(NowPlayingScreen *screen, FrameDiff *diff, bool visible);
