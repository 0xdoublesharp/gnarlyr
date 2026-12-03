#include "cassette_now_playing.h"

#include "core/seam.h"
#include "gfx/strip_renderer.h"
#include "hal/audio.h"
#include "hal/bluetooth.h"
#include "hal/display.h"
#include "neon_art.h"

enum {
    PHASE_STEPS = 16,
    SPOKES = 3,
    SINE_SCALE = 16,
    LABEL_WIDTH = 160,
    LABEL_HEIGHT = 48,
    REEL_SIZE = 56,
    TAPE_PATH_OFFSET = 24,
    RGB565_QUARTER_MASK = 0xe79c
};

static const int8_t SINE[PHASE_STEPS] = {0, 6,  11,  15,  16,  15,  11,  6,
                                         0, -6, -11, -15, -16, -15, -11, -6};
static const NeonInk TAPE_INK = {.bright = COLOR_RGB(201, 145, 93), .halo = COLOR_RGB(128, 78, 49)};
static const CassetteNowPlayingLayout PACKED_LAYOUT = {
    .body = {0, 0, 480, 222},
    .reels = {{76, 28, THEME_CASSETTE_REEL_SIZE, THEME_CASSETTE_REEL_SIZE},
              {282, 28, THEME_CASSETTE_REEL_SIZE, THEME_CASSETTE_REEL_SIZE}},
    .window = {76, 28, 330, THEME_CASSETTE_REEL_SIZE},
};

CassetteNowPlayingLayout cassette_now_playing_layout(const Theme *theme)
{
    bool portrait = theme_is_portrait(theme);
    Rect body = cassette_landscape_body(theme);
    if (portrait) {
        body = now_playing_frame(theme, true).art;
        body.y += (body.height - 144) / 2;
        body.height = 144;
    }
    int reel_y = body.y + (portrait ? 64 : 88);
    int gap = portrait ? 26 : 148;
    int center = body.x + body.width / 2;
    Rect first = {center - gap / 2 - REEL_SIZE, reel_y, REEL_SIZE, REEL_SIZE};
    Rect second = {center + gap / 2, reel_y, REEL_SIZE, REEL_SIZE};
    int label_right = body.x + body.width - 24;
    return (CassetteNowPlayingLayout){
        .body = body,
        .label = {portrait ? center - LABEL_WIDTH / 2 : label_right - LABEL_WIDTH,
                  body.y + (portrait ? 11 : 13), LABEL_WIDTH, LABEL_HEIGHT},
        .reels = {first, second},
        .window = {first.x - 5, first.y - 2, 2 * REEL_SIZE + gap + 10, REEL_SIZE + 4},
    };
}

int cassette_now_playing_radius(uint32_t position_ms, uint32_t duration_ms, int maximum)
{
    int minimum = maximum / 3;
    if (duration_ms == 0) {
        return minimum;
    }
    uint32_t played = position_ms < duration_ms ? position_ms : duration_ms;
    int area =
        minimum * minimum +
        (int)((uint64_t)played * (unsigned)(maximum * maximum - minimum * minimum) / duration_ms);
    int radius = minimum;
    while ((radius + 1) * (radius + 1) <= area && radius < maximum) {
        radius++;
    }
    return radius;
}

static void disc(Canvas *canvas, Point center, int radius, Color color)
{
    int reach = radius;
    for (int row = 0; row <= radius; row++) {
        while (reach * reach + row * row > radius * radius) {
            reach--;
        }
        Rect span = {center.x - reach, center.y + row, reach * 2 + 1, 1};
        canvas_fill_rect(canvas, span, color);
        if (row != 0) {
            span.y = center.y - row;
            canvas_fill_rect(canvas, span, color);
        }
    }
}

static uint32_t tape_position(const NowPlayingScreen *screen)
{
    return screen->status.state == PLAYER_PLAYING ? screen->reel_position_ms
                                                  : screen->status.position_ms;
}

static Color window_ink(const ThemeColors *colors)
{
    return color_blend(colors->background, colors->header_background, 10);
}

static void draw_teeth(Canvas *canvas, Point center, int radius, uint32_t position, Color ink)
{
    int phase = (int)(position / 60 % PHASE_STEPS);
    for (int spoke = 0; spoke < SPOKES; spoke++) {
        int angle = (phase + spoke * PHASE_STEPS / SPOKES) % PHASE_STEPS;
        Point tooth = {
            center.x + SINE[angle] * radius / SINE_SCALE,
            center.y + SINE[(angle + PHASE_STEPS / 4) % PHASE_STEPS] * radius / SINE_SCALE,
        };
        disc(canvas, tooth, 2, ink);
    }
}

static void draw_reel(Canvas *canvas, Rect reel, const NowPlayingScreen *screen, int pack)
{
    const Theme *theme = screen->config.theme;
    const ThemeColors *colors = &theme->colors;
    Color well = window_ink(colors);
    Color hub = color_blend(well, colors->header_text, 11);
    int half = reel.width / 2;
    Point center = {reel.x + half, reel.y + half};
    canvas_fill_rect(canvas, reel, well);
    disc(canvas, center, half - 2, color_blend(well, colors->header_text, 3));
    int end = center.x < theme->metrics.screen_width / 2 ? reel.x + reel.width : reel.x;
    neon_art_line(canvas, (Point){center.x, center.y + pack - 1},
                  (Point){end, center.y + TAPE_PATH_OFFSET}, TAPE_INK);
    disc(canvas, center, pack, TAPE_INK.bright);
    disc(canvas, center, pack - 2, TAPE_INK.halo);
    disc(canvas, center, half / 2 - 3, hub);
    int radius = half / 2 - 6;
    disc(canvas, center, radius, well);
    draw_teeth(canvas, center, radius, tape_position(screen), hub);
}

static int reel_slot(uint32_t position, int index)
{
    uint32_t phase = position / (index == 0 ? 160u : 240u) % THEME_ART_CASSETTE_REEL_FRAMES;
    return THEME_ART_CASSETTE_REEL_FIRST + index * THEME_ART_CASSETTE_REEL_FRAMES + (int)phase;
}

static void draw_reels(const NowPlayingScreen *screen, Canvas *canvas,
                       const CassetteNowPlayingLayout *layout, bool packed)
{
    uint32_t played = tape_position(screen);
    uint32_t duration = screen->status.duration_ms;
    uint32_t position = played > duration ? duration : played;
    for (int index = 0; index < 2; index++) {
        Rect reel = layout->reels[index];
        Canvas clipped = canvas_clipped(canvas, reel);
        if (rect_is_empty(clipped.clip)) {
            continue;
        }
        if (packed &&
            theme_art_draw(screen->config.theme, &clipped, reel_slot(played, index), reel)) {
            continue;
        }
        int radius = cassette_now_playing_radius(index == 0 ? duration - position : position,
                                                 duration, reel.width / 2 - 3);
        draw_reel(&clipped, reel, screen, radius);
    }
}

static Rect inset(Rect area, int pixels)
{
    return (Rect){area.x + pixels, area.y + pixels, area.width - pixels * 2,
                  area.height - pixels * 2};
}

static void cut_rect(Canvas *canvas, Rect area, Color ink)
{
    canvas_fill_rect(canvas, (Rect){area.x + 2, area.y, area.width - 4, area.height}, ink);
    canvas_fill_rect(canvas, (Rect){area.x, area.y + 2, area.width, area.height - 4}, ink);
}

static void tint_shell(Canvas *canvas, Rect area, Color face)
{
    Rect visible = rect_intersection(canvas->clip, area);
    if (rect_is_empty(visible)) {
        return;
    }
    int stride = canvas->bounds.width;
    int column = visible.x - canvas->bounds.x;
    Color tint = face - ((face & RGB565_QUARTER_MASK) >> 2);
    for (int y = visible.y; y < visible.y + visible.height; y++) {
        Color *row = canvas->pixels + (y - canvas->bounds.y) * stride + column;
        for (int x = 0; x < visible.width; x++) {
            row[x] = tint + ((row[x] & RGB565_QUARTER_MASK) >> 2);
        }
    }
}

static void draw_decal(Canvas *canvas, Rect area, const Theme *theme)
{
    const ThemeColors *colors = &theme->colors;
    canvas_fill_rect(canvas, area, colors->backdrop_top);
    if (theme_art_draw(theme, canvas, THEME_ART_CASSETTE_LABEL, area)) {
        return;
    }
    Color paper = color_blend(colors->backdrop_top, colors->header_text, 10);
    canvas_fill_rect(canvas, area, paper);
    int stripe = area.y + area.height - 7;
    canvas_fill_rect(canvas, (Rect){area.x, stripe, area.width, 7},
                     color_blend(paper, colors->accent, 8));
    Color rule = color_blend(paper, colors->backdrop_top, 5);
    canvas_fill_rect(canvas, (Rect){area.x + 12, area.y + 24, area.width - 24, 1}, rule);
}

static void draw_window(Canvas *canvas, CassetteNowPlayingLayout layout, const ThemeColors *colors,
                        Color trim)
{
    Color well = window_ink(colors);
    cut_rect(canvas, layout.window, trim);
    cut_rect(canvas, inset(layout.window, 1), well);
    Rect left = layout.reels[0];
    int y = left.y + REEL_SIZE / 2 + TAPE_PATH_OFFSET;
    neon_art_line(canvas, (Point){left.x + REEL_SIZE, y}, (Point){layout.reels[1].x - 1, y},
                  TAPE_INK);
}

static void draw_head(Canvas *canvas, Rect body, const ThemeColors *colors)
{
    int center = body.x + body.width / 2;
    int bottom = body.y + body.height;
    Color well = window_ink(colors);
    Color plate = color_blend(well, colors->accent_alt, 3);
    for (int row = 0; row < 16; row++) {
        int reach = body.width / 8 + row;
        canvas_fill_rect(canvas, (Rect){center - reach, bottom - 20 + row, 2 * reach, 1}, plate);
    }
    int hole = body.width / 10;
    disc(canvas, (Point){center - hole, bottom - 8}, 3, well);
    disc(canvas, (Point){center + hole, bottom - 8}, 3, well);
}

static void draw_shell(Canvas *canvas, CassetteNowPlayingLayout layout, const Theme *theme)
{
    const ThemeColors *colors = &theme->colors;
    Color edge = color_blend(colors->header_top, colors->header_text, 4);
    Color trim = color_blend(colors->header_top, colors->accent_alt, 3);
    Rect body = layout.body;
    Color face = theme_is_portrait(theme)
                     ? color_blend(colors->header_background, colors->header_top, 8)
                     : color_blend(colors->background, colors->header_top, 3);
    tint_shell(canvas, inset(body, 2), face);
    neon_art_frame(canvas, inset(body, 1), (NeonInk){edge, trim});
    canvas_fill_rect(canvas, inset(layout.label, -2), trim);
    draw_decal(canvas, layout.label, theme);
    draw_head(canvas, body, colors);
    draw_window(canvas, layout, colors, trim);
    Color well = window_ink(colors);
    for (int corner = 0; corner < 4; corner++) {
        int x = body.x + ((corner & 1) != 0 ? body.width - 10 : 9);
        int y = body.y + ((corner & 2) != 0 ? body.height - 11 : 10);
        disc(canvas, (Point){x, y}, 3, well);
        canvas_fill_rect(canvas, (Rect){x - 1, y, 3, 1}, edge);
    }
}

void cassette_now_playing_draw(const NowPlayingScreen *screen, Canvas *canvas)
{
    const Theme *theme = screen->config.theme;
    if (cassette_now_playing_has_art(theme)) {
        if (theme_art_draw(theme, canvas, THEME_ART_CASSETTE_SHELL, PACKED_LAYOUT.body)) {
            draw_reels(screen, canvas, &PACKED_LAYOUT, true);
            if (cassette_now_playing_has_art(theme)) {
                return;
            }
        }
        canvas_clear(canvas, theme->colors.background);
    }
    CassetteNowPlayingLayout layout = cassette_now_playing_layout(theme);
    if (rect_is_empty(rect_intersection(canvas->clip, layout.body))) {
        return;
    }
    draw_shell(canvas, layout, theme);
    draw_reels(screen, canvas, &layout, false);
}

typedef struct CassetteMotion {
    const NowPlayingScreen *screen;
    const CassetteNowPlayingLayout *layout;
    bool packed;
} CassetteMotion;

static void draw_motion(void *context, Canvas *canvas)
{
    const CassetteMotion *motion = context;
    draw_reels(motion->screen, canvas, motion->layout, motion->packed);
}

static void send_reels(void *context, Rect area, const Color *pixels)
{
    (void)context;
    hal_audio_service();
    hal_bluetooth_service();
    hal_display_write(area.x, area.y, area.width, area.height, pixels);
}

CORE_SEAM bool cassette_now_playing_animate(NowPlayingScreen *screen, FrameDiff *diff, bool visible)
{
    bool playing = visible && screen->status.has_track && screen->status.state == PLAYER_PLAYING &&
                   !now_playing_feedback_visible(screen->feedback, screen->feedback_started_ms,
                                                 screen->now_ms);
    const Theme *theme = screen->config.theme;
    bool packed = cassette_now_playing_has_art(theme);
    CassetteNowPlayingLayout layout = packed ? PACKED_LAYOUT : cassette_now_playing_layout(theme);
    Rect mask = playing ? layout.window : (Rect){0};
    bool changed = mask.x != diff->masked.x || mask.y != diff->masked.y ||
                   mask.width != diff->masked.width || mask.height != diff->masked.height;
    if (changed) {
        frame_diff_mask(diff, mask);
    }
    uint32_t frame = screen->now_ms / CASSETTE_NOW_PLAYING_FRAME_MS;
    if (!playing || frame == screen->reel_frame) {
        return changed;
    }
    uint32_t previous = screen->reel_position_ms;
    screen->reel_frame = frame;
    screen->reel_position_ms = screen->status.position_ms;
    CassetteMotion motion = {screen, &layout, packed};
    bool painted = false;
    for (int index = 0; index < 2; index++) {
        if (packed && !changed &&
            reel_slot(previous, index) == reel_slot(screen->reel_position_ms, index)) {
            continue;
        }
        neon_art_render(layout.reels[index], theme->colors.background,
                        (FrameDrawer){draw_motion, &motion}, (FrameSink){send_reels, NULL});
        painted = true;
    }
    if (painted) {
        hal_display_present();
    }
    return changed;
}
