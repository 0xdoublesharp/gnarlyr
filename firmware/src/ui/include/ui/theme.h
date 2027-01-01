#pragma once

#include <stdbool.h>

#include "gfx/canvas.h"
#include "gfx/color.h"
#include "gfx/font.h"
#include "gfx/rect.h"
#include "ui/marquee.h"

enum {
    THEME_MAX_ROWS = 13,
    THEME_ART_HOME = 1,
    THEME_ART_NOW_PLAYING = 2,
    THEME_ART_LIST = 3,
    THEME_ART_SPLASH = 4,
    THEME_ART_CASSETTE_LABEL = 5,
    THEME_ART_CASSETTE_SHELL = 6,
    THEME_ART_CASSETTE_REEL_FIRST = 7,
    THEME_ART_CASSETTE_REEL_FRAMES = 12,
    THEME_ART_CASSETTE_REEL_LAST = THEME_ART_CASSETTE_REEL_FIRST +
        2 * THEME_ART_CASSETTE_REEL_FRAMES - 1,
    THEME_CASSETTE_SHELL_WIDTH = 480,
    THEME_CASSETTE_SHELL_HEIGHT = 222,
    THEME_CASSETTE_REEL_SIZE = 124,
    THEME_ART_POWER_FIRST = 32,
    THEME_POWER_FRAMES = 8,
    THEME_ART_POWER_END = THEME_ART_POWER_FIRST + 2 * THEME_POWER_FRAMES,
    THEME_POWER_WIDTH = 160,
    THEME_POWER_HEIGHT = 96,
    THEME_ART_ICON = 256,
    THEME_HEADER_SECONDARY_ALPHA = 14
};

typedef struct ThemeArtRequest {
    Rect area;
    uint16_t slot;
    uint8_t orientation;
    uint8_t text_size;
} ThemeArtRequest;

typedef struct ThemeColors {
    Color background;
    Color text;
    Color text_secondary;
    Color text_tertiary;
    Color selection_background;
    Color selection_top;
    Color selection_shine;
    Color selection_text;
    Color header_background;
    Color header_top;
    Color header_text;
    Color divider;
    Color scrollbar_thumb;
    Color danger;
    Color success;
    Color chevron;
    Color accent;
    Color accent_alt;
    Color backdrop_top;
    Color backdrop_bottom;
} ThemeColors;

typedef struct ThemeFonts {
    const Font *title;
    const Font *body;
    const Font *small;
    const Font *header;
} ThemeFonts;

typedef struct ThemeMetrics {
    int screen_width;
    int screen_height;
    int header_height;
    int header_inset;
    int row_height;
    int padding;
    int scrollbar_width;
    int scrollbar_inset;
    int detail_gap;
    int status_icon_size;
    int text_size;
} ThemeMetrics;

typedef struct HeaderRoom {
    int16_t left;
    int16_t right;
    int16_t shift;
} HeaderRoom;

typedef enum ThemeSceneTarget {
    THEME_SCENE_HORIZON,
    THEME_SCENE_SUN_RADIUS,
    THEME_SCENE_SLATS,
    THEME_SCENE_FLOOR_LINES,
    THEME_SCENE_RAYS,
    THEME_SCENE_PULSE,
    THEME_SCENE_TARGETS
} ThemeSceneTarget;

enum {
    THEME_STYLE_CASSETTE_FULLSCREEN = 1u << 8,
    THEME_STYLE_POWER = 1u << 9
};

typedef struct ThemeVisualStyle {
    uint16_t wait_frame_ms;
    uint16_t scene_mask;
    uint8_t scene[THEME_SCENE_TARGETS];
} ThemeVisualStyle;

typedef struct Theme {
    ThemeColors colors;
    ThemeFonts fonts;
    ThemeMetrics metrics;
    MarqueeTiming marquee;
    uint8_t appearance;
    bool status_bar_compact;
    bool horizon;
    bool header_rule;
    void *art_context;
    bool (*draw_art)(const struct Theme *theme, Canvas *canvas, int slot, Rect area);
    HeaderRoom header_room;
    bool compact_lists;
    bool hide_hints;
    bool covers_across;
    bool solid_selection;
#if BOARD_INPUT_HAS_WHEEL
    bool back_selected;
#endif
    const ThemeVisualStyle *visual_style;
} Theme;

Rect theme_header_area(const Theme *theme);
Rect theme_content_area(const Theme *theme);
int theme_visible_rows(const Theme *theme);
bool theme_is_portrait(const Theme *theme);

static inline bool theme_art_is_cassette_reel(int slot)
{
    return slot >= THEME_ART_CASSETTE_REEL_FIRST && slot <= THEME_ART_CASSETTE_REEL_LAST;
}

Color theme_selection_fill(const Theme *theme);

static inline Color theme_selected_ink(const Theme *theme, bool selected, Color usual)
{
    return selected && theme->solid_selection ? theme->colors.selection_text : usual;
}

bool theme_art_draw(const Theme *theme, Canvas *canvas, int slot, Rect area);
void theme_background_draw(const Theme *theme, Canvas *canvas, int slot, Rect area);
