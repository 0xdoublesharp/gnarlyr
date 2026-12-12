#pragma once

#include "gfx/frame_diff.h"
#include "hal/display.h"
#include "now_playing_screen.h"

#ifdef ECHO_DEVICE_MODULE
#include "hal/system.h"
#endif

enum {
    CASSETTE_NOW_PLAYING_FRAME_MS = 80
};

typedef struct CassetteNowPlayingLayout {
    Rect body;
    Rect label;
    Rect label_area;
    Rect text[3];
    Rect reels[2];
    Rect window;
} CassetteNowPlayingLayout;

static inline bool cassette_now_playing_has_art(const Theme *theme)
{
    if (HAL_DISPLAY_WIDTH != (int)THEME_CASSETTE_SHELL_WIDTH ||
        HAL_DISPLAY_HEIGHT != (int)THEME_CASSETTE_SHELL_HEIGHT || theme->visual_style == 0 ||
        (theme->visual_style->scene_mask & THEME_STYLE_CASSETTE_FULLSCREEN) == 0 ||
        theme->draw_art == 0 || theme_is_portrait(theme)) {
        return false;
    }
#ifdef ECHO_DEVICE_MODULE
    return hal_system_extension_code() != 0;
#else
    return true;
#endif
}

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

static inline NowPlayingFrame open_reel_frame(const Theme *theme, NowPlayingFrame frame)
{
    if (theme_is_portrait(theme)) {
        int extra = 18;
        frame.art.height += extra;
        frame.column.y += extra;
        frame.column.height -= extra;
    } else {
        int extra = 160 - frame.art.width;
        frame.art.width += extra;
        frame.column.x += extra;
        frame.column.width -= extra;
        frame.column.y = frame.art.y;
        frame.column.height = frame.progress.y - theme->metrics.padding - frame.column.y;
    }
    return frame;
}

CassetteNowPlayingLayout cassette_now_playing_layout(const Theme *theme);
int cassette_now_playing_radius(uint32_t position_ms, uint32_t duration_ms, int maximum);
void cassette_now_playing_draw(const NowPlayingScreen *screen, Canvas *canvas);
bool cassette_now_playing_animate(NowPlayingScreen *screen, FrameDiff *diff, bool visible);
