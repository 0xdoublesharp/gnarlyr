#include "default_theme.h"

#include "fonts/fonts.h"
#include "hal/display.h"
#include "ui/icons.h"

enum {
    HEADER_HEIGHT = BOARD_COMPACT_DISPLAY ? 22 : 30,
    LANDSCAPE_HEADER_INSET = BOARD_COMPACT_DISPLAY ? 56 : 84,
    COMPACT_HEADER_HEIGHT = BOARD_COMPACT_DISPLAY ? 20 : 22,
    DEFAULT_ROW_HEIGHT = BOARD_COMPACT_DISPLAY ? 24 : 32,
    DEFAULT_PADDING = BOARD_COMPACT_DISPLAY ? 8 : 12,
    DEFAULT_DETAIL_GAP = BOARD_COMPACT_DISPLAY ? 6 : 10,
    STATUS_ICON_SIZE = ICON_SMALL_GRID,
    NARROW_PORTRAIT_WIDTH = 170,
    NARROW_PORTRAIT_PADDING = 4
};

#define MEDIUM_TITLE (BOARD_COMPACT_DISPLAY ? &FONT_INTER_SEMIBOLD_18 : &FONT_INTER_SEMIBOLD_22)
#define MEDIUM_BODY (BOARD_COMPACT_DISPLAY ? &FONT_INTER_REGULAR_18 : &FONT_INTER_REGULAR_22)
#define HEADER_FONT (BOARD_COMPACT_DISPLAY ? &FONT_INTER_REGULAR_16 : MEDIUM_TITLE)

#define THEME_COLORS                                                                               \
    {                                                                                              \
        .background = COLOR_RGB(16, 17, 20),                                                       \
        .text = COLOR_RGB(242, 242, 245),                                                          \
        .text_secondary = COLOR_RGB(176, 176, 184),                                                \
        .text_tertiary = COLOR_RGB(128, 128, 136),                                                 \
        .selection_background = COLOR_RGB(34, 96, 208),                                            \
        .selection_top = COLOR_RGB(82, 145, 240),                                                  \
        .selection_shine = COLOR_RGB(120, 170, 248),                                               \
        .selection_text = COLOR_RGB(255, 255, 255),                                                \
        .header_background = COLOR_RGB(22, 23, 27),                                                \
        .header_top = COLOR_RGB(46, 47, 54),                                                       \
        .header_text = COLOR_RGB(242, 242, 245),                                                   \
        .divider = COLOR_RGB(48, 49, 56),                                                          \
        .scrollbar_thumb = COLOR_RGB(96, 97, 106),                                                 \
        .danger = COLOR_RGB(235, 77, 61),                                                          \
        .success = COLOR_RGB(52, 199, 89),                                                         \
        .chevron = COLOR_RGB(176, 176, 184),                                                       \
        .accent = COLOR_RGB(96, 156, 244),                                                         \
        .accent_alt = COLOR_RGB(150, 154, 170),                                                    \
        .backdrop_top = COLOR_RGB(26, 27, 32),                                                     \
        .backdrop_bottom = COLOR_RGB(18, 19, 22),                                                  \
    }

const Theme ECHO_THEME = {
    .colors = THEME_COLORS,
    .appearance = APPEARANCE_THEME_COUNT,
    .compact_lists = BOARD_COMPACT_DISPLAY,
    .fonts =
        {
            .title = MEDIUM_TITLE,
            .body = MEDIUM_BODY,
            .small = &FONT_INTER_REGULAR_16,
            .header = HEADER_FONT,
        },
    .metrics =
        {
            .screen_width = HAL_DISPLAY_WIDTH,
            .screen_height = HAL_DISPLAY_HEIGHT,
            .header_height = HEADER_HEIGHT,
            .header_inset = LANDSCAPE_HEADER_INSET,
            .row_height = DEFAULT_ROW_HEIGHT,
            .padding = DEFAULT_PADDING,
            .scrollbar_width = 4,
            .scrollbar_inset = 2,
            .detail_gap = DEFAULT_DETAIL_GAP,
            .status_icon_size = STATUS_ICON_SIZE,
            .text_size = TEXT_SIZE_MEDIUM,
        },
    .marquee = {.pause_ms = 1200, .speed_px_per_s = 50, .gap_px = 40},
};

const Theme ECHO_NOTICE_THEME = {
    .colors = THEME_COLORS,
    .appearance = APPEARANCE_THEME_COUNT,
    .fonts =
        {
            .title = &FONT_INTER_REGULAR_16,
            .body = &FONT_INTER_REGULAR_16,
            .small = &FONT_INTER_REGULAR_16,
            .header = &FONT_INTER_REGULAR_16,
        },
    .metrics =
        {
            .screen_width = HAL_DISPLAY_WIDTH,
            .screen_height = HAL_DISPLAY_HEIGHT,
            .header_height = HEADER_HEIGHT,
            .header_inset = LANDSCAPE_HEADER_INSET,
            .row_height = DEFAULT_ROW_HEIGHT,
            .padding = DEFAULT_PADDING,
            .scrollbar_width = 4,
            .scrollbar_inset = 2,
            .detail_gap = DEFAULT_DETAIL_GAP,
            .status_icon_size = STATUS_ICON_SIZE,
            .text_size = TEXT_SIZE_MEDIUM,
        },
    .marquee = {.pause_ms = 1200, .speed_px_per_s = 50, .gap_px = 40},
};

typedef struct ThemeAccent {
    Color background;
    Color top;
    Color shine;
} ThemeAccent;

static const ThemeAccent ACCENTS[ACCENT_COLOR_COUNT] = {
    {COLOR_RGB(56, 136, 248), COLOR_RGB(82, 145, 240), COLOR_RGB(136, 200, 255)},
    {COLOR_RGB(200, 40, 48), COLOR_RGB(236, 88, 92), COLOR_RGB(246, 130, 130)},
    {COLOR_RGB(214, 104, 20), COLOR_RGB(244, 150, 64), COLOR_RGB(250, 184, 112)},
    {COLOR_RGB(36, 150, 72), COLOR_RGB(82, 196, 112), COLOR_RGB(130, 220, 150)},
    {COLOR_RGB(16, 140, 150), COLOR_RGB(60, 186, 194), COLOR_RGB(110, 212, 218)},
    {COLOR_RGB(118, 60, 200), COLOR_RGB(160, 108, 236), COLOR_RGB(190, 150, 246)},
    {COLOR_RGB(206, 52, 128), COLOR_RGB(240, 104, 170), COLOR_RGB(248, 150, 200)},
    {COLOR_RGB(96, 98, 110), COLOR_RGB(136, 138, 150), COLOR_RGB(170, 172, 182)},
};

void default_theme_set_accent(Theme *theme, AccentColor accent)
{
    if (theme->appearance != APPEARANCE_GRAPHITE && theme->appearance != APPEARANCE_THEME_COUNT) {
        return;
    }
    const ThemeAccent *colors = &ACCENTS[(int)accent < ACCENT_COLOR_COUNT ? accent : ACCENT_BLUE];
    theme->colors.selection_background =
        color_between(theme->colors.background, colors->background, 1, 4);
    theme->colors.selection_text = theme->colors.text;
    theme->colors.selection_top = colors->top;
    theme->colors.selection_shine = colors->shine;
    theme->colors.accent = colors->shine;
}

typedef struct ThemeTextSize {
    const Font *title;
    const Font *body;
    int row_height;
} ThemeTextSize;

static const ThemeTextSize TEXT_SIZES[TEXT_SIZE_COUNT] = {
#if BOARD_COMPACT_DISPLAY
    {&FONT_INTER_REGULAR_16, &FONT_INTER_REGULAR_16, 21},
    {MEDIUM_TITLE, MEDIUM_BODY, DEFAULT_ROW_HEIGHT},
    {BOARD_DISPLAY_HEIGHT <= NARROW_PORTRAIT_WIDTH ? &FONT_INTER_REGULAR_22
                                                   : &FONT_INTER_SEMIBOLD_22,
     &FONT_INTER_REGULAR_22, 28},
#else
    {&FONT_INTER_SEMIBOLD_18, &FONT_INTER_REGULAR_18, 24},
    {MEDIUM_TITLE, MEDIUM_BODY, DEFAULT_ROW_HEIGHT},
    {&FONT_INTER_SEMIBOLD_26, &FONT_INTER_REGULAR_26, 38},
#endif
};

void default_theme_set_text_size(Theme *theme, TextSize size)
{
    int index = (int)size < TEXT_SIZE_COUNT ? (int)size : TEXT_SIZE_MEDIUM;
    theme->fonts.title = TEXT_SIZES[index].title;
    theme->fonts.body = TEXT_SIZES[index].body;
    theme->metrics.row_height = TEXT_SIZES[index].row_height;
    theme->metrics.text_size = index;
}

void default_theme_set_orientation(Theme *theme, Orientation orientation)
{
    bool portrait = orientation != ORIENTATION_LANDSCAPE;
    ThemeMetrics *metrics = &theme->metrics;
    metrics->screen_width = portrait ? HAL_DISPLAY_SHORT_SIDE : HAL_DISPLAY_LONG_SIDE;
    metrics->screen_height = portrait ? HAL_DISPLAY_LONG_SIDE : HAL_DISPLAY_SHORT_SIDE;
    bool narrow = BOARD_DISPLAY_HEIGHT <= NARROW_PORTRAIT_WIDTH && portrait;
    metrics->padding = narrow ? NARROW_PORTRAIT_PADDING : DEFAULT_PADDING;
    metrics->scrollbar_inset = narrow ? 1 : 2;
    metrics->header_height = theme->status_bar_compact ? COMPACT_HEADER_HEIGHT : HEADER_HEIGHT;
    metrics->header_inset = portrait ? metrics->padding : LANDSCAPE_HEADER_INSET;
}

void default_theme_set_status_bar(Theme *theme, bool compact)
{
    theme->status_bar_compact = compact;
    theme->fonts.header = compact ? TEXT_SIZES[TEXT_SIZE_SMALL].title : HEADER_FONT;
    theme->metrics.status_icon_size = compact ? 10 : STATUS_ICON_SIZE;
    theme->metrics.row_height =
        TEXT_SIZES[theme->metrics.text_size].row_height -
        (compact && !BOARD_COMPACT_DISPLAY ? (theme->metrics.text_size == TEXT_SIZE_SMALL ? 1 : 2)
                                           : 0);
    theme->metrics.header_height = compact ? COMPACT_HEADER_HEIGHT : HEADER_HEIGHT;
}
