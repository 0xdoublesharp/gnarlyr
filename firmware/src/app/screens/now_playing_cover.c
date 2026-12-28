#include "now_playing_internal.h"

#include "core/i18n.h"
#include "cover_cache.h"
#include "cover_tint.h"
#include "hal/display.h"
#include "hal/power.h"
#include "ui/icons.h"
#include "ui/record_art.h"

enum {
    LARGE_ROW_CHUNK = 4
};

void now_playing_cover_draw(Canvas *canvas, Image cover, Rect area, bool edge)
{
    if (edge && !BOARD_OPEN_REEL) {
        image_draw_cover_bicubic(canvas, cover, area);
        return;
    }
    Quad square = {area.x, area.width, area.y, area.height, area.y, area.height};
    bool smooth = (BOARD_OPEN_REEL || !BOARD_COMPACT_DISPLAY) && area.width > COVER_FULL_SIZE;
    void (*draw_art)(Canvas *, Image, Quad) = smooth ? image_draw_quad_smooth : image_draw_quad;
    draw_art(canvas, cover, square);
}

Screen *now_playing_screen_init(NowPlayingScreen *now_playing, NowPlayingConfig config)
{
    if (config.cover_draw == NULL) {
        config.cover_draw = now_playing_cover_draw;
    }
    now_playing_screen_setup(now_playing, config);
    now_playing_screen_bind(now_playing);
    return &now_playing->screen;
}

__attribute__((noinline)) static unsigned cover_hue(const Image *cover)
{
    uint16_t weight[7] = {0};
    unsigned width = (unsigned)cover->width;
    unsigned height = (unsigned)cover->height;
    for (unsigned y = 4; y <= 28; y += 3) {
        const Color *row = cover->pixels + (height * y / 32) * width;
        for (unsigned x = 4; x <= 28; x += 3) {
            Color color = row[width * x / 32];
            int red = color >> 11;
            int green = color >> 6 & 31;
            int blue = color & 31;
            int high = red > green ? red : green;
            int low = red < green ? red : green;
            high = blue > high ? blue : high;
            low = blue < low ? blue : low;
            int chroma = high - low;
            unsigned hue = (unsigned)((red >= green) * 4 + (green >= blue) * 2 + (blue > red));
            if (chroma >= 5 && high >= 7 && low <= 24) {
                weight[hue] += (uint16_t)chroma;
            }
        }
    }
    unsigned strongest = 0;
    for (unsigned hue = 1; hue < 7; hue++) {
        if (weight[hue] > weight[strongest]) {
            strongest = hue;
        }
    }
    return weight[strongest] >= 32 ? strongest : 0;
}

static void take_cover_tint(NowPlayingScreen *screen, bool reloaded)
{
    cover_tint_update(screen->config.covers, screen->config.theme, reloaded);
    if (cover_tint.tinted) {
        screen->accent_cover[0] = cover_tint.colors.accent;
        screen->accent_cover[1] = cover_tint.colors.accent_alt;
    }
}

// Blending toward the text ink settles the neon hues while it lifts their contrast past 10:1.
static Color cover_ink(const ThemeColors *colors, Color hue)
{
    int ground = color_luminance(colors->background);
    bool rising = color_luminance(colors->text) > ground;
    return now_playing_toward(hue, colors->text, rising ? 12 * ground : ground / 11, rising);
}

void now_playing_cover_update_accent(NowPlayingScreen *screen, bool reloaded)
{
    static const Color HUES[] = {
        0,
        COLOR_RGB(0, 128, 255),
        COLOR_RGB(128, 255, 0),
        COLOR_RGB(0, 255, 128),
        COLOR_RGB(255, 0, 128),
        COLOR_RGB(128, 0, 255),
        COLOR_RGB(255, 128, 0),
    };
    const ThemeColors *colors = &screen->config.theme->colors;
    Image cover;
    if (!now_playing_current_cover(screen, &cover)) {
        screen->has_accent_cover = false;
        return;
    }
    uint32_t record = screen->config.covers->full_record;
    uint16_t track = screen->album_index == LIBRARY_NONE ? screen->text_track : 0;
    if (!reloaded && screen->has_accent_cover && screen->accent_record == record &&
        screen->accent_album == screen->album_index && screen->accent_track == track &&
        screen->accent_background == colors->background &&
        screen->accent_theme[0] == colors->accent &&
        screen->accent_theme[1] == colors->accent_alt) {
        return;
    }
    screen->has_accent_cover = true;
    screen->accent_record = record;
    screen->accent_album = screen->album_index;
    screen->accent_track = track;
    screen->accent_background = colors->background;
    screen->accent_cover[0] = screen->accent_theme[0] = colors->accent;
    screen->accent_cover[1] = screen->accent_theme[1] = colors->accent_alt;
    unsigned hue = 0;
    if (screen->config.theme->appearance == APPEARANCE_SLEEVE) {
        take_cover_tint(screen, reloaded);
    } else {
        hue = cover_hue(&cover);
    }
    if (hue != 0) {
        screen->accent_cover[0] = cover_ink(colors, HUES[hue]);
        screen->accent_cover[1] = cover_ink(colors, HUES[hue ^ 7u]);
    }
}

static void draw_frame(const NowPlayingScreen *now_playing, Canvas *canvas, Rect art)
{
    const ThemeColors *colors = &now_playing->config.theme->colors;
    Rect frame = {art.x - NOW_PLAYING_ART_FRAME, art.y - NOW_PLAYING_ART_FRAME,
                  art.width + 2 * NOW_PLAYING_ART_FRAME, art.height + 2 * NOW_PLAYING_ART_FRAME};
    canvas_outline_rect(
        canvas, frame,
        color_between(colors->divider, now_playing_cover_accent(now_playing, false), 1, 3));
}

#if BOARD_OPEN_REEL
static Color stage_backdrop(const ThemeColors *colors)
{
    if (colors->backdrop_bottom != colors->background) {
        return colors->backdrop_bottom;
    }
    int ground = color_luminance(colors->background);
    if (ground >= 24) {
        return color_between(colors->background, 0, 5, 16);
    }
    return color_between(colors->background, colors->divider, 5, 16);
}

static Color mixed(Color a, Color b)
{
    return (Color)((a | b) - (((a ^ b) & 0xF7DEu) >> 1));
}

typedef struct LargeRowStep {
    int start_x;
    int start_rem;
    int step_x;
    int step_rem;
    int span;
} LargeRowStep;

static void draw_large_row_enlarged(Color *target, const Color *source, int count,
                                    LargeRowStep step)
{
    int sx = step.start_x;
    int rem = step.start_rem;
    for (int col = 0; col < count; col++) {
        target[col] = source[sx];
        sx += step.step_x;
        rem += step.step_rem;
        if (rem >= step.span) {
            rem -= step.span;
            sx++;
        }
    }
}

static void draw_large_row_shrunk(Color *target, const Color *source, int count, LargeRowStep step)
{
    int sx = step.start_x;
    int rem = step.start_rem;
    for (int col = 0; col < count; col++) {
        const Color *near = source + sx;
        target[col] = mixed(mixed(near[0], near[1]),
                            mixed(near[COVER_LARGE_SIZE], near[COVER_LARGE_SIZE + 1]));
        sx += step.step_x;
        rem += step.step_rem;
        if (rem >= step.span) {
            rem -= step.span;
            sx++;
        }
    }
}

static bool load_large_rows(const CoverCache *covers, int source_y, int *first, Color *rows)
{
    *first = source_y;
    int take = COVER_LARGE_SIZE - source_y;
    return covers_read_rows(&covers->covers, covers->full_record, (uint32_t)source_y,
                            (uint32_t)(take < LARGE_ROW_CHUNK ? take : LARGE_ROW_CHUNK), rows);
}

static bool draw_large_cover_scaled(const CoverCache *covers, Canvas *canvas, Rect art,
                                    Rect visible)
{
    Color rows[LARGE_ROW_CHUNK * COVER_LARGE_SIZE];
    int first = -LARGE_ROW_CHUNK;
    bool shrunk = art.width < COVER_LARGE_SIZE;
    int offset_n = (visible.x - art.x) * COVER_LARGE_SIZE;
    LargeRowStep step = {offset_n / art.width, offset_n % art.width, COVER_LARGE_SIZE / art.width,
                         COVER_LARGE_SIZE % art.width, art.width};
    for (int y = visible.y; y < visible.y + visible.height; y++) {
        int source_y = (y - art.y) * COVER_LARGE_SIZE / art.width;
        if (source_y + shrunk >= first + LARGE_ROW_CHUNK &&
            !load_large_rows(covers, source_y, &first, rows)) {
            return false;
        }
        const Color *source = rows + (source_y - first) * COVER_LARGE_SIZE;
        Color *target = canvas->pixels + (y - canvas->bounds.y) * canvas->bounds.width + visible.x -
                        canvas->bounds.x;
        if (shrunk) {
            draw_large_row_shrunk(target, source, visible.width, step);
        } else {
            draw_large_row_enlarged(target, source, visible.width, step);
        }
    }
    return true;
}
#endif

static bool draw_large_cover_native(const CoverCache *covers, Canvas *canvas, Rect art,
                                    Rect visible)
{
    int stride = canvas->bounds.width;
    if (visible.x == art.x && visible.width == COVER_LARGE_SIZE && canvas->bounds.x == art.x &&
        stride == COVER_LARGE_SIZE) {
        Color *target = canvas->pixels + (visible.y - canvas->bounds.y) * stride;
        return covers_read_rows(&covers->covers, covers->full_record, (uint32_t)(visible.y - art.y),
                                (uint32_t)visible.height, target);
    }
    Color rows[LARGE_ROW_CHUNK * COVER_LARGE_SIZE];
    int end_y = visible.y + visible.height;
    int offset_x = visible.x - art.x;
    for (int y = visible.y; y < end_y; y += LARGE_ROW_CHUNK) {
        int take = end_y - y < LARGE_ROW_CHUNK ? end_y - y : LARGE_ROW_CHUNK;
        if (!covers_read_rows(&covers->covers, covers->full_record, (uint32_t)(y - art.y),
                              (uint32_t)take, rows)) {
            return false;
        }
        Color *target =
            canvas->pixels + (y - canvas->bounds.y) * stride + (visible.x - canvas->bounds.x);
        for (int row = 0; row < take; row++, target += stride) {
            const Color *source = rows + row * COVER_LARGE_SIZE + offset_x;
            for (int col = 0; col < visible.width; col++) {
                target[col] = source[col];
            }
        }
    }
    return true;
}

static bool draw_large_cover(const CoverCache *covers, Canvas *canvas, Rect art)
{
    Rect visible = rect_intersection(canvas->clip, art);
    if (rect_is_empty(visible)) {
        return true;
    }
#if BOARD_OPEN_REEL
    if (art.width != COVER_LARGE_SIZE || art.height > COVER_LARGE_SIZE) {
        return draw_large_cover_scaled(covers, canvas, art, visible);
    }
#endif
    return draw_large_cover_native(covers, canvas, art, visible);
}

__attribute__((noinline)) void now_playing_cover_draw_art(const NowPlayingScreen *now_playing,
                                                          Canvas *canvas, Rect art)
{
    Image cover;
    const Theme *theme = now_playing->config.theme;
    bool bleed = BOARD_OPEN_REEL || now_playing_edge_to_edge(now_playing);
    if (!bleed) {
        draw_frame(now_playing, canvas, art);
    }
    if (now_playing_current_cover(now_playing, &cover)) {
        if (bleed && (BOARD_OPEN_REEL || (int)HAL_DISPLAY_SHORT_SIDE == (int)COVER_LARGE_SIZE)) {
            const CoverCache *covers = now_playing->config.covers;
            if (covers != NULL && covers->available &&
                covers->covers.full_size == COVER_LARGE_SIZE &&
                (BOARD_OPEN_REEL ||
                 (art.width == HAL_DISPLAY_SHORT_SIDE && art.height == HAL_DISPLAY_SHORT_SIDE)) &&
                draw_large_cover(covers, canvas, art)) {
                return;
            }
        }
        if (now_playing->config.cover_draw != NULL) {
            now_playing->config.cover_draw(canvas, cover, art, bleed);
            return;
        }
        Quad square = {art.x, art.width, art.y, art.height, art.y, art.height};
        image_draw_quad(canvas, cover, square);
        return;
    }
#if BOARD_OPEN_REEL
    bool edge = now_playing_edge_to_edge(now_playing);
    Color fill = edge ? stage_backdrop(&theme->colors)
                      : color_between(theme->colors.background, theme->colors.divider, 1, 2);
    canvas_fill_rect(canvas, art, fill);
    if (!edge) {
        canvas_outline_rect(canvas, art, theme->colors.divider);
    }
#else
    canvas_fill_rect(canvas, art, theme->colors.backdrop_bottom);
#endif
    int inset = art.width / NOW_PLAYING_ART_INSET_PARTS;
    record_art_draw(
        canvas, (Rect){art.x + inset, art.y + inset, art.width - 2 * inset, art.height - 2 * inset},
        &theme->colors);
}

NowPlayingFrame now_playing_edge_to_edge_frame(const Theme *theme, bool no_cue)
{
    int wide = theme->metrics.screen_width;
    int high = theme->metrics.screen_height;
    bool portrait = theme_is_portrait(theme);
    int pad = BOARD_OPEN_REEL && !portrait ? 5 : theme->metrics.padding;
    int side = portrait ? wide : high;
    int x = (portrait ? 0 : side) + pad;
    int width = wide - x - pad;
    if (BOARD_OPEN_REEL && portrait) {
        int header = theme->metrics.header_height;
        int top = header + side + 3;
        int end = high - 10;
        return (NowPlayingFrame){
            {0, header, side, side},
            {x, top, width, end - 3 - top},
            {x, end, width, 4},
            {wide - pad - NOW_PLAYING_ELAPSED_WIDTH, end - 23, NOW_PLAYING_ELAPSED_WIDTH, 20},
            {x + 48, 0, width - 80, no_cue ? 0 : header}};
    }
    int top = (portrait ? side : 0) + 26;
    int cue = no_cue ? 0 : 20;
    int progress = high - cue - 29;
    return (NowPlayingFrame){{0, 0, side, side},
                             {x, top, width, progress - top - 5},
                             {x, progress, width, 4},
                             {x, progress + 7, width, 20},
                             {x, high - cue, width, cue}};
}

#if BOARD_OPEN_REEL
void now_playing_cover_fit_title(const NowPlayingScreen *now_playing, NowPlayingFrame *frame)
{
    const Theme *theme = now_playing->config.theme;
    const Font *title = board_cover_title(theme);
    if (!theme_is_portrait(theme)) {
        // With a wrapped title the bitrate and output must share one line.
        if (text_width(title, now_playing->title) > frame->column.width) {
            int extra = 160 - frame->column.width;
            frame->art.width -= extra;
            frame->art.height -= extra;
            frame->column.x -= extra;
            frame->column.width += extra;
        }
        return;
    }
    if (board_text_size(theme) != TEXT_SIZE_LARGE ||
        label_wrap_count(title, now_playing->title, frame->column.width) < 2) {
        return;
    }
    int line = font_line_height(title);
    int lift = line + 4;
    int shrink = (line + 9) & ~1;
    frame->art.x += shrink / 2;
    frame->art.width -= shrink;
    frame->art.height -= shrink;
    frame->column.y -= lift;
    frame->column.height += line + 2;
}

#endif

void now_playing_cover_draw_stage(const NowPlayingScreen *now_playing, Canvas *canvas, Rect art)
{
    bool portrait = theme_is_portrait(now_playing->config.theme);
    Rect seam = portrait ? (Rect){art.x, art.y + art.height, art.width, 1}
                         : (Rect){art.x + art.width, art.y, 1, art.height};
    canvas_fill_rect(canvas, seam, now_playing_cover_accent(now_playing, false));
    seam.x += !portrait;
    seam.y += portrait;
    canvas_fill_rect(canvas, seam, now_playing_cover_accent(now_playing, true));
}

static void draw_full_icons(const NowPlayingScreen *screen, Canvas *canvas, Rect strip)
{
    bool paused = screen->status.state != PLAYER_PLAYING;
    Color ink = now_playing_cover_accent(screen, paused);
    Rect icon = {strip.x, strip.y + (strip.height - 12) / 2, 12, 12};
    icon_draw(canvas, paused ? ICON_PAUSE : ICON_PLAY, icon, (IconInk){ink, ink});
    const Settings *settings = screen->config.settings;
    if (!settings || !(settings->status_items & SETTINGS_STATUS_REPEAT) ||
        screen->status.repeat == REPEAT_OFF) {
        return;
    }
    ink = now_playing_cover_accent(screen, false);
    icon.x += 15;
    icon_draw(canvas, ICON_REPEAT, icon, (IconInk){ink, ink});
    if (screen->status.repeat == REPEAT_ONE) {
        icon.x += 13;
        icon.width = 8;
        icon_draw(canvas, ICON_SONG_SMALL, icon, (IconInk){ink, ink});
    }
}

void now_playing_cover_draw_bleed_header(const NowPlayingScreen *now_playing, Canvas *canvas,
                                         NowPlayingFrame frame)
{
    const Theme *theme = now_playing->config.theme;
    Rect strip = {frame.column.x, frame.column.y - 23, frame.column.width, 20};
    if (BOARD_OPEN_REEL && theme_is_portrait(theme)) {
        strip.y = 0;
        strip.height = frame.art.y;
    }
    if (!now_playing_touches(canvas, strip)) {
        return;
    }
    draw_full_icons(now_playing, canvas, strip);
    HalBattery battery = hal_power_battery();
    Rect gauge = {strip.x + strip.width - 25, strip.y + (strip.height - 10) / 2, 23, 10};
    canvas_outline_rect(canvas, gauge, theme->colors.text_secondary);
    canvas_fill_rect(canvas, (Rect){gauge.x + 23, gauge.y + 3, 2, 4}, theme->colors.text_secondary);
    gauge = (Rect){gauge.x + 2, gauge.y + 2, battery.known ? battery.percent * 19 / 100 : 0, 6};
    canvas_fill_rect(canvas, gauge, battery.charging ? theme->colors.success : theme->colors.text);
}

void now_playing_cover_draw_time(const NowPlayingScreen *screen, Canvas *canvas, Rect area)
{
    const Theme *theme = screen->config.theme;
    NowPlayingTimesText times;
    now_playing_times_text(screen, &times);
    now_playing_watch_position(screen, MARQUEE_BAND_TIME, area);
    TextStyle style = {theme->fonts.small, theme->colors.text, true};
    int pair = text_style_width(style, times.left) + text_style_width(style, times.right);
    if (!BOARD_OPEN_REEL && pair + NOW_PLAYING_TRANSPORT_GAP <= area.width) {
        label_draw(canvas, style, (Label){area, times.left});
        style.color = times.preview ? theme->colors.accent : style.color;
        now_playing_draw_aligned(canvas, style, area, times.right, 2);
        return;
    }
    const char *value = times.volume ? times.right : times.left;
    style.color = times.volume || times.preview ? theme->colors.accent : style.color;
    int space = area.width - text_style_width(style, value);
    int inset = space < 0 ? 0 : theme_is_portrait(theme) ? space : space / 2;
    area.x += inset;
    area.width -= inset;
    label_draw(canvas, style, (Label){area, value});
}
