#include "board_layout.h"

#include "cover_cache.h"
#include "fonts/fonts.h"
#include "gfx/text.h"
#include "hal/display.h"

enum {
    TALL_COMPACT_COVER = HAL_DISPLAY_SHORT_SIDE == 240,
    HERO_MIDDLE = TALL_COMPACT_COVER ? 138 : BOARD_COMPACT_DISPLAY ? 117 : 188,
    HERO_BESIDE = TALL_COMPACT_COVER ? 132 : HAL_DISPLAY_SHORT_SIDE / 2
};

const BoardCoverLayout BOARD_COVER_LAYOUT = {
    .cover_hero =
        {
            {
                .still = HAL_DISPLAY_SHORT_SIDE / 2,
                .middle = HERO_MIDDLE,
                .size = TALL_COMPACT_COVER      ? 204
                        : BOARD_COMPACT_DISPLAY ? 150
                                                : 200,
                .side_size = TALL_COMPACT_COVER      ? 164
                             : BOARD_COMPACT_DISPLAY ? 116
                                                     : 154,
                .before = TALL_COMPACT_COVER      ? 35
                          : BOARD_COMPACT_DISPLAY ? 45
                                                  : 67,
                .after = TALL_COMPACT_COVER      ? 60
                         : BOARD_COMPACT_DISPLAY ? 74
                                                 : 106,
                .spacing = BOARD_COMPACT_DISPLAY ? 26 : 40,
                .side_light = 170,
                .clear = TALL_COMPACT_COVER      ? 240
                         : BOARD_COMPACT_DISPLAY ? 196
                                                 : 300,
            },
            {
                .still = HERO_MIDDLE,
                .middle = HAL_DISPLAY_SHORT_SIDE / 2,
                .size = TALL_COMPACT_COVER      ? 188
                        : BOARD_COMPACT_DISPLAY ? 136
                                                : 180,
                .side_size = TALL_COMPACT_COVER      ? 132
                             : BOARD_COMPACT_DISPLAY ? 96
                                                     : 128,
                .before = TALL_COMPACT_COVER      ? 72
                          : BOARD_COMPACT_DISPLAY ? 50
                                                  : 66,
                .after = TALL_COMPACT_COVER      ? 72
                         : BOARD_COMPACT_DISPLAY ? 50
                                                 : 66,
                .spacing = 30,
                .side_light = 150,
                .clear = HAL_DISPLAY_LONG_SIDE,
                .across = true,
            },
            {
                .still = HERO_BESIDE,
                .middle = TALL_COMPACT_COVER      ? 96
                          : BOARD_COMPACT_DISPLAY ? 92
                                                  : 146,
                .size = TALL_COMPACT_COVER      ? 172
                        : BOARD_COMPACT_DISPLAY ? 150
                                                : 200,
                .side_size = TALL_COMPACT_COVER      ? 132
                             : BOARD_COMPACT_DISPLAY ? 116
                                                     : 154,
                .before = TALL_COMPACT_COVER      ? 50
                          : BOARD_COMPACT_DISPLAY ? 45
                                                  : 67,
                .after = TALL_COMPACT_COVER      ? 84
                         : BOARD_COMPACT_DISPLAY ? 74
                                                 : 106,
                .spacing = BOARD_COMPACT_DISPLAY ? 26 : 40,
                .side_light = 170,
                .clear = TALL_COMPACT_COVER      ? 182
                         : BOARD_COMPACT_DISPLAY ? 167
                                                 : 246,
                .text_left = TALL_COMPACT_COVER      ? 204
                             : BOARD_COMPACT_DISPLAY ? 194
                                                     : 292,
                .across = true,
            },
        },
    .cover_hero_text =
        {
#if BOARD_COMPACT_DISPLAY
            [TEXT_SIZE_SMALL] = {.title_top = TALL_COMPACT_COVER ? 253 : 224,
                                 .artist_top = TALL_COMPACT_COVER ? 274 : 248,
                                 .line_height = 20},
            [TEXT_SIZE_MEDIUM] = {.title_top = TALL_COMPACT_COVER ? 249 : 222,
                                  .artist_top = TALL_COMPACT_COVER ? 272 : 248,
                                  .line_height = 23},
            [TEXT_SIZE_LARGE] = {.title_top = TALL_COMPACT_COVER ? 241 : 218,
                                 .artist_top = TALL_COMPACT_COVER ? 269 : 247,
                                 .line_height = 28},
#else
            [TEXT_SIZE_SMALL] = {.title_top = 342, .artist_top = 370, .line_height = 24},
            [TEXT_SIZE_MEDIUM] = {.title_top = 340, .artist_top = 372, .line_height = 28},
            [TEXT_SIZE_LARGE] = {.title_top = 336, .artist_top = 374, .line_height = 35},
#endif
        },
};

const CoverFlowTextLayout *board_cover_flow_text_layout(const Theme *theme)
{
    return &BOARD_COVER_LAYOUT.cover_hero_text[board_text_size(theme)];
}

#if BOARD_OPEN_REEL
const Font *board_cover_title(const Theme *theme)
{
    // Inter has no 16 px semibold, and a regular title reads like the rows below it.
    return !theme_is_portrait(theme) || board_text_size(theme) == TEXT_SIZE_SMALL
               ? &FONT_INTER_SEMIBOLD_18
               : theme->fonts.title;
}

const Font *board_cover_artist(const Theme *theme)
{
    return board_text_size(theme) == TEXT_SIZE_LARGE ? &FONT_INTER_REGULAR_18 : theme->fonts.body;
}

static NowPlayingFrame cover_frame(const Theme *theme, int lift, bool no_cue)
{
    int pad = theme->metrics.padding;
    int wide = theme->metrics.screen_width;
    int width = wide - 2 * pad;
    int high = theme->metrics.screen_height;
    int top = theme->metrics.header_height + pad + lift;
    bool portrait = theme_is_portrait(theme);
    int progress = high - (!no_cue ? 55 : portrait ? 30 : 44);
    int times = progress + (!no_cue ? 7 : portrait ? 7 : 10);
    Rect art = {pad, top, 148, 148};
    int left = art.x + art.width + pad;
    // The art and the text stay put when the shortcut expires.
    Rect column = {left, top, wide - left - pad, progress - top - (no_cue ? 16 : 8)};
    if (portrait) {
        int size = board_text_size(theme);
        int lines = font_line_height(board_cover_title(theme)) +
                    font_line_height(board_cover_artist(theme)) +
                    2 * font_line_height(theme->fonts.small) +
                    (size == TEXT_SIZE_SMALL    ? 4
                     : size == TEXT_SIZE_MEDIUM ? (no_cue ? 5 : 2)
                                                : 0);
        int side = progress - top - lines -
                   (no_cue                    ? (size == TEXT_SIZE_SMALL ? 11 : 14)
                    : size == TEXT_SIZE_LARGE ? 6
                                              : 9);
        art = (Rect){(wide - side) / 2, top, side, side};
        column.x = pad;
        column.y = top + side +
                   (no_cue                    ? (size == TEXT_SIZE_SMALL ? 5 : 6)
                    : size == TEXT_SIZE_LARGE ? 1
                                              : 4);
        column.width = width;
        column.height = progress - column.y - 5;
    }
    return (NowPlayingFrame){art,
                             column,
                             {pad, progress, width, 4},
                             {pad, times, width, 20},
                             {pad, no_cue ? high : high - 25, width, no_cue ? 0 : 20}};
}
#endif

NowPlayingFrame board_now_playing_frame_sized(const Theme *theme, bool stage, int lift, bool no_cue)
{
    int padding = theme->metrics.padding;
    int wide = theme->metrics.screen_width;
    int high = theme->metrics.screen_height;
    int width = wide - 2 * padding;
#if BOARD_COMPACT_DISPLAY
    bool portrait = theme_is_portrait(theme);
    bool short_screen = !portrait && !TALL_COMPACT_COVER;
    int top = theme->metrics.header_height + (short_screen ? 6 : padding) + lift;
    int cue_height = no_cue && !short_screen ? 0 : !portrait ? 22 : TALL_COMPACT_COVER ? 24 : 34;
    Rect progress = {padding,
                     high - cue_height -
                         (portrait       ? 30
                          : short_screen ? 11
                                         : 29),
                     width, 3};
    Rect times = {padding, progress.y + 8, width, 20};
    Rect cue = short_screen ? times : (Rect){padding, high - cue_height, width, cue_height};
#if BOARD_OPEN_REEL
    if (!stage) {
        return cover_frame(theme, lift, no_cue);
    }
#endif
    if (portrait) {
        static const int sizes[TEXT_SIZE_COUNT] = {102, 96, 82};
        int size = sizes[board_text_size(theme)] - lift + (TALL_COMPACT_COVER && !stage ? 10 : 0);
        Rect art =
            stage ? (Rect){padding, top, width, size} : (Rect){(wide - size) / 2, top, size, size};
        int column = top + size + 10;
        return (NowPlayingFrame){
            art, {padding, column, width, progress.y - padding - column}, progress, times, cue};
    }
    int avail = progress.y - top - (short_screen ? 6 : padding);
    int limit = stage ? (short_screen ? 84 : COVER_FULL_SIZE) : TALL_COMPACT_COVER ? 104 : 80;
    int size = avail > limit ? limit : avail;
    Rect art = {padding + (stage ? 0 : 3), top, stage ? 116 : size, size};
    int column = art.x + art.width + padding;
    int col_top = top - 3;
    int col_bottom = progress.y - 4;
    return (NowPlayingFrame){art,
                             {column, col_top, wide - padding - column, col_bottom - col_top},
                             progress,
                             times,
                             cue};
#else
    if (theme_is_portrait(theme)) {
        int cue_height = no_cue ? 0 : 44;
        int progress_y = high - cue_height - 34;
        bool large = board_text_size(theme) == TEXT_SIZE_LARGE && !stage;
        int size = (large ? NOW_PLAYING_PORTRAIT_LARGE_ART : NOW_PLAYING_PORTRAIT_ART) - lift;
        int top = theme->metrics.header_height + padding + lift;
        Rect art =
            stage ? (Rect){padding, top, width, size} : (Rect){(wide - size) / 2, top, size, size};
        int column = top + size + NOW_PLAYING_COLUMN_GAP;
        return (NowPlayingFrame){art,
                                 {padding, column, width, progress_y - 14 - column},
                                 {padding, progress_y, width, 3},
                                 {padding, progress_y + 8, width, 20},
                                 {padding, high - cue_height, width, cue_height}};
    }
    int column = padding + (stage ? NOW_PLAYING_STAGE_WIDTH : NOW_PLAYING_ART_COLUMN) + padding;
    Rect art = stage ? (Rect){padding, 38, NOW_PLAYING_STAGE_WIDTH, 124}
                     : (Rect){padding + 4, 42, COVER_FULL_SIZE, COVER_FULL_SIZE};
    Rect times = {padding, high - 25, width, 20};
    return (NowPlayingFrame){art,
                             {column, 33, wide - padding - column, high - 70},
                             {padding, high - 33, width, 3},
                             times,
                             times};
#endif
}

NowPlayingFrame board_now_playing_frame(const Theme *theme, bool stage, int lift)
{
    return board_now_playing_frame_sized(theme, stage, lift, theme->hide_hints);
}
