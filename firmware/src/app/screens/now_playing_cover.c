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
    int padding = theme->metrics.padding;
    bool portrait = theme_is_portrait(theme);
#if BOARD_OPEN_REEL
    int header = theme->metrics.header_height;
    int width = wide - 2 * padding;
    int track = high - (!no_cue ? 55 : portrait ? 30 : 40);
    int times = track + (!no_cue ? 7 : portrait ? 7 : 9);
    int size = no_cue ? 162 : 156;
    Rect square = {0, header, size, size};
    int gutter = padding;
    Rect column = {size + gutter, header, wide - size - gutter - padding, size};
    if (portrait) {
        int lines = font_line_height(board_cover_title(theme)) +
                    font_line_height(board_cover_artist(theme));
        size = (track - header - lines - 14) & ~1;
        square = (Rect){(wide - size) / 2, header, size, size};
        column = (Rect){padding, header + size + 6, width, lines};
    }
    return (NowPlayingFrame){square,
                             column,
                             {padding, track, width, 4},
                             {padding, times, width, 20},
                             {padding, no_cue ? high : high - 25, width, no_cue ? 0 : 20}};
#else
    int side = HAL_DISPLAY_SHORT_SIDE;
    Rect art = portrait ? (Rect){(wide - side) / 2, 0, side, side}
                        : (Rect){0, (high - side) / 2, side, side};
    int x = (portrait ? 0 : side) + padding;
    int width = wide - x - padding;
    int top = (portrait ? side : 0) + (BOARD_COMPACT_DISPLAY && !portrait ? 24 : 26);
    if (!BOARD_COMPACT_DISPLAY && portrait) {
        top += 8;
    }
    int cue_height = no_cue ? 0 : 20;
    int progress = high - cue_height - 26;
    return (NowPlayingFrame){
        art,
        {x, top, width, progress - (!BOARD_COMPACT_DISPLAY && !portrait ? 2 : 4) - top},
        {x, progress, width, 4},
        {x, progress + 6, width, 20},
        {x, high - cue_height, width, cue_height}};
#endif
}

#if BOARD_OPEN_REEL
void now_playing_cover_fit_title(const NowPlayingScreen *now_playing, NowPlayingFrame *frame)
{
    const Theme *theme = now_playing->config.theme;
    const Font *title = board_cover_title(theme);
    if (!theme_is_portrait(theme)) {
        // With a wrapped title the bitrate and output must share one line.
        if (!now_playing_edge_to_edge(now_playing) &&
            text_width(title, now_playing->title) > frame->column.width) {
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
    int extra = now_playing_edge_to_edge(now_playing) ? 0 : 8;
    int lift = line + (extra ? 4 : 0);
    int shrink = (line + extra + 1) & ~1;
    frame->art.x += shrink / 2;
    frame->art.width -= shrink;
    frame->art.height -= shrink;
    frame->column.y -= lift;
    frame->column.height += line + (extra ? 2 : 0);
}

static void draw_gutters(const NowPlayingScreen *now_playing, Canvas *canvas, Rect art)
{
    const Theme *theme = now_playing->config.theme;
    Rect bay = {0, art.y, theme->metrics.screen_width, art.height};
    Color matte = stage_backdrop(&theme->colors);
    Image cover;
    if (color_luminance(matte) > color_luminance(theme->colors.text) &&
        now_playing_current_cover(now_playing, &cover)) {
        unsigned red = 0, green = 0, blue = 0;
        for (int y = 1; y < 16; y += 2) {
            const Color *row = cover.pixels + (cover.height * y / 16) * cover.width;
            for (int x = 1; x < 16; x += 2) {
                Color pixel = row[cover.width * x / 16];
                red += pixel >> 11;
                green += pixel >> 5 & 63;
                blue += pixel & 31;
            }
        }
        Color average = (Color)(red / 64 << 11 | green / 64 << 5 | blue / 64);
        matte = color_between(matte, average, 7, 8);
    }
    canvas_fill_rect(canvas, bay, matte);
}
#endif

void now_playing_cover_draw_stage(const NowPlayingScreen *now_playing, Canvas *canvas, Rect art)
{
    const Theme *theme = now_playing->config.theme;
    bool portrait = theme_is_portrait(theme);
    int side = art.width;
#if BOARD_OPEN_REEL
    if (!portrait) {
        return;
    }
    draw_gutters(now_playing, canvas, art);
    canvas_fill_rect(
        canvas, (Rect){0, art.y + side, theme->metrics.screen_width, 1},
        color_between(theme->colors.divider, now_playing_cover_accent(now_playing, false), 1, 3));
#else
    Rect bay = {0, 0, portrait ? theme->metrics.screen_width : side,
                portrait ? side : theme->metrics.screen_height};
    Color accent = now_playing_cover_accent(now_playing, false);
    Color alternate = now_playing_cover_accent(now_playing, true);
#if BOARD_COMPACT_DISPLAY
    canvas_fill_rect(canvas, bay, theme->colors.backdrop_bottom);
    if (!portrait && bay.height > side) {
        canvas_fill_rect(canvas, (Rect){0, art.y - 1, side, 1}, accent);
        canvas_fill_rect(canvas, (Rect){0, art.y + side, side, 1}, alternate);
    } else if (portrait && bay.width > side) {
        canvas_fill_rect(canvas, (Rect){art.x - 1, 0, 1, side}, accent);
        canvas_fill_rect(canvas, (Rect){art.x + side, 0, 1, side}, alternate);
    }
#endif
    Rect seam = portrait ? (Rect){0, side, bay.width, 1} : (Rect){side, 0, 1, bay.height};
    canvas_fill_rect(canvas, seam, accent);
    seam.x += !portrait;
    seam.y += portrait;
    canvas_fill_rect(canvas, seam, alternate);
#endif
}

static void draw_full_status(const NowPlayingScreen *now_playing, Canvas *canvas, Rect strip)
{
    const Theme *theme = now_playing->config.theme;
    if (!now_playing_touches(canvas, strip)) {
        return;
    }
#if BOARD_OPEN_REEL
    // The wheel header temporarily replaces this row after input.
    Rect area = {strip.x, strip.y, strip.width - 32, strip.height};
    const char *caption = theme_is_portrait(theme) && now_playing->album[0]
                              ? now_playing->album
                              : i18n_text(now_playing_signal_output(now_playing));
    label_draw(canvas, (TextStyle){theme->fonts.small, theme->colors.text_secondary, false},
               (Label){area, caption});
#else
    bool paused = now_playing->status.state != PLAYER_PLAYING;
    Color ink = now_playing_cover_accent(now_playing, paused);
    const char *status =
        paused ? i18n_text(STR_PAUSED) : now_playing_codec_name(now_playing->status.format.codec);
    icon_draw(canvas, paused ? ICON_PAUSE : ICON_PLAY, (Rect){strip.x, strip.y + 4, 12, 12},
              (IconInk){ink, ink});
#endif
    HalBattery battery = hal_power_battery();
    Rect gauge = {strip.x + strip.width - 25, strip.y + 5, 23, 10};
    canvas_outline_rect(canvas, gauge, theme->colors.text_secondary);
    canvas_fill_rect(canvas, (Rect){gauge.x + 23, gauge.y + 3, 2, 4}, theme->colors.text_secondary);
    gauge = (Rect){gauge.x + 2, gauge.y + 2, battery.known ? battery.percent * 19 / 100 : 0, 6};
    canvas_fill_rect(canvas, gauge, battery.charging ? theme->colors.success : theme->colors.text);
#if !BOARD_OPEN_REEL
    if (status[0] == '\0') {
        return;
    }
    Rect pill = {strip.x + 16, strip.y, strip.width - 47, strip.height};
    const Font *font = theme->fonts.small;
    int pill_width = text_width(font, status) + 10;
    if (pill_width < pill.width) {
        pill.width = pill_width;
    }
    canvas_fill_rect(canvas, pill, theme->colors.header_background);
    canvas_outline_rect(canvas, pill, ink);
    pill.x += 5;
    pill.width -= 10;
    label_draw(canvas, (TextStyle){font, theme->colors.header_text, false}, (Label){pill, status});
#endif
}

void now_playing_cover_draw_bleed_header(const NowPlayingScreen *now_playing, Canvas *canvas,
                                         NowPlayingFrame frame)
{
    const Theme *theme = now_playing->config.theme;
    Rect strip = {frame.column.x, frame.column.y - 22, frame.column.width, 20};
    if (!BOARD_COMPACT_DISPLAY && theme_is_portrait(theme)) {
        strip.y -= 8;
    }
    if (BOARD_OPEN_REEL) {
        int pad = theme->metrics.padding;
        strip = (Rect){pad, 0, theme->metrics.screen_width - 2 * pad, theme->metrics.header_height};
    }
    draw_full_status(now_playing, canvas, strip);
    if (!BOARD_COMPACT_DISPLAY && !theme_is_portrait(theme)) {
        canvas_fill_rect(
            canvas, (Rect){frame.column.x, strip.y - 4, frame.column.width, 1},
            now_playing_cover_accent(now_playing, now_playing->status.state == PLAYER_PAUSED));
    }
}
