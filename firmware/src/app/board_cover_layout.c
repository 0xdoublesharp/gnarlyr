#include "board_layout.h"

#include "cover_cache.h"
#include "gfx/text.h"
#include "hal/display.h"

enum {
    TALL_COMPACT_COVER = HAL_DISPLAY_SHORT_SIDE == 240,
    HERO_MIDDLE = TALL_COMPACT_COVER ? 138 : BOARD_COMPACT_DISPLAY ? 117 : 188
};

const BoardCoverLayout BOARD_COVER_LAYOUT = {
    .cover_flow =
        {
            .center_x = HAL_DISPLAY_LONG_SIDE / 2,
            .center_top = TALL_COMPACT_COVER      ? 7
                          : BOARD_COMPACT_DISPLAY ? 4
                                                  : 6,
            .center_size = TALL_COMPACT_COVER      ? 144
                           : BOARD_COMPACT_DISPLAY ? 92
                                                   : 128,
            .side_offset = TALL_COMPACT_COVER      ? 108
                           : BOARD_COMPACT_DISPLAY ? 72
                                                   : 112,
            .side_spacing = TALL_COMPACT_COVER      ? 12
                            : BOARD_COMPACT_DISPLAY ? 32
                                                    : 52,
            .side_width = TALL_COMPACT_COVER      ? 64
                          : BOARD_COMPACT_DISPLAY ? 46
                                                  : 60,
            .side_near_height = TALL_COMPACT_COVER      ? 124
                                : BOARD_COMPACT_DISPLAY ? 84
                                                        : 120,
            .side_far_height = TALL_COMPACT_COVER      ? 98
                               : BOARD_COMPACT_DISPLAY ? 64
                                                       : 90,
            .side_near_light = 230,
            .side_far_light = 140,
            .fade_start = 2 * COVER_FLOW_ONE,
            .fade_end = 2 * COVER_FLOW_ONE + COVER_FLOW_ONE / 2,
        },
    .cover_flow_text =
        {
#if BOARD_COMPACT_DISPLAY
            [TEXT_SIZE_SMALL] = {.title_top = TALL_COMPACT_COVER ? 154 : 96,
                                 .artist_top = TALL_COMPACT_COVER ? 182 : 121,
                                 .line_height = 20,
                                 .reflection_rows = 28},
            [TEXT_SIZE_MEDIUM] = {.title_top = TALL_COMPACT_COVER ? 154 : 96,
                                  .artist_top = TALL_COMPACT_COVER ? 182 : 121,
                                  .line_height = 23,
                                  .reflection_rows = 28},
            [TEXT_SIZE_LARGE] = {.title_top = TALL_COMPACT_COVER ? 154 : 96,
                                 .artist_top = TALL_COMPACT_COVER ? 182 : 124,
                                 .line_height = 28,
                                 .reflection_rows = 28},
#else
            [TEXT_SIZE_SMALL] =
                {.title_top = 138, .artist_top = 164, .line_height = 24, .reflection_rows = 40},
            [TEXT_SIZE_MEDIUM] =
                {.title_top = 137, .artist_top = 166, .line_height = 28, .reflection_rows = 40},
            [TEXT_SIZE_LARGE] =
                {.title_top = 134, .artist_top = 169, .line_height = 35, .reflection_rows = 40},
#endif
        },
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
                .dark = TALL_COMPACT_COVER      ? 282
                        : BOARD_COMPACT_DISPLAY ? 252
                                                : 378,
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
                .dark = HAL_DISPLAY_LONG_SIDE + 1,
                .across = true,
            },
        },
    .cover_hero_text =
        {
#if BOARD_COMPACT_DISPLAY
            [TEXT_SIZE_SMALL] = {.title_top = TALL_COMPACT_COVER ? 256 : 224,
                                 .artist_top = TALL_COMPACT_COVER ? 278 : 248,
                                 .line_height = 20},
            [TEXT_SIZE_MEDIUM] = {.title_top = TALL_COMPACT_COVER ? 252 : 222,
                                  .artist_top = TALL_COMPACT_COVER ? 275 : 248,
                                  .line_height = 23},
            [TEXT_SIZE_LARGE] = {.title_top = TALL_COMPACT_COVER ? 242 : 218,
                                 .artist_top = TALL_COMPACT_COVER ? 270 : 247,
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
    const CoverFlowTextLayout *table = theme_is_portrait(theme)
                                           ? BOARD_COVER_LAYOUT.cover_hero_text
                                           : BOARD_COVER_LAYOUT.cover_flow_text;
    return &table[board_text_size(theme)];
}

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
