#pragma once

#include "gfx/frame_diff.h"
#include "gfx/text.h"
#include "hal/display.h"
#include "now_playing_screen.h"
#include "tape_deck.h"

#ifdef ECHO_DEVICE_MODULE
#include "hal/system.h"
#endif

enum {
    CASSETTE_NOW_PLAYING_FRAME_MS = 80
};

typedef struct CassetteNowPlayingLayout {
    Rect body;
    Rect label;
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
    if (BOARD_COMPACT_DISPLAY) {
        return (Rect){body.x + 16, body.y + 6, body.width - 202, body.height - 12};
    }
    return (Rect){body.x + 20, body.y + 4, body.width - 216, 74};
}

static inline NowPlayingFrame open_reel_frame(const Theme *theme, NowPlayingFrame frame)
{
    int pad = theme->metrics.padding;
    int wide = theme->metrics.screen_width;
    if (theme_is_portrait(theme)) {
        frame.art.height += 22;
        frame.column.y += 22;
        frame.column.height -= 22;
    } else {
        int top = theme->metrics.header_height;
        int lines = font_line_height(theme->fonts.title) + font_line_height(theme->fonts.body) + 3;
        int y = frame.progress.y - lines - pad / 2;
        frame.art = (Rect){0, top, wide, y - top - pad / 2};
        frame.column = (Rect){pad, y, wide - 2 * pad, lines};
    }
    return frame;
}

typedef struct CassetteTape {
    uint32_t played;
    uint32_t total;
} CassetteTape;

CassetteNowPlayingLayout cassette_now_playing_layout(const Theme *theme);
CassetteNowPlayingLayout cassette_now_playing_screen_layout(const NowPlayingScreen *screen);
int cassette_now_playing_radius(uint32_t position_ms, uint32_t duration_ms, int maximum);
void cassette_now_playing_measure(NowPlayingScreen *screen);
CassetteTape cassette_now_playing_tape(const NowPlayingScreen *screen);
void cassette_now_playing_draw(const NowPlayingScreen *screen, Canvas *canvas);
bool cassette_now_playing_has_deck(const NowPlayingScreen *screen);
const TapeLook *cassette_now_playing_look(const NowPlayingScreen *screen);
TapeDeck cassette_now_playing_deck(const NowPlayingScreen *screen);
char cassette_now_playing_side(const NowPlayingScreen *screen);
void cassette_now_playing_format(HalAudioFormat format, char *buffer, size_t capacity);
bool cassette_now_playing_animate(NowPlayingScreen *screen, FrameDiff *diff, bool visible);
