#include "scope_now_playing.h"

#include "app_render.h"
#include "hal/display.h"
#include "meter_now_playing.h"
#include "neon_art.h"

enum {
    SCOPE_RATE_STEP = 11025,
    SCOPE_KNEE = 32768,
    SCOPE_LIFT = 6,
    SCOPE_COLUMNS = 8,
    SCOPE_ROWS = 6,
    SCOPE_TICKS = 5,
    SCOPE_BEZEL = BOARD_COMPACT_DISPLAY ? 4 : 6,
    SCOPE_FACE_HEIGHT = BOARD_COMPACT_DISPLAY ? 72 : 90,
    SCOPE_MARGIN = 2,
    SCOPE_GLASS_LIGHT = 14,
    SCOPE_GRID_LIGHT = 44,
    SCOPE_AXIS_LIGHT = 84,
    SCOPE_HALO_LIGHT = 104,
    SCOPE_AFTERGLOW = 300
};

_Static_assert(SCOPE_FACE_HEIGHT * SCOPE_FACE_HEIGHT * 4 / 3 <=
                   HAL_DISPLAY_LONG_SIDE * BOARD_STRIP_HEIGHT,
               "the scope face fits one strip");

typedef struct ScopeArt {
    Rect face;
    Color phosphor;
    const ScopeTrails *trails;
} ScopeArt;

static ScopeTrails *trails(void)
{
    return &playing_work_styles()->neon.scope;
}

static Rect inset(Rect area, int by)
{
    return (Rect){area.x + by, area.y + by, area.width - 2 * by, area.height - 2 * by};
}

Rect scope_now_playing_face(const Theme *theme)
{
    Rect stage = inset(meter_now_playing_layout(theme).stage, SCOPE_BEZEL);
    int height = stage.height < SCOPE_FACE_HEIGHT ? stage.height : SCOPE_FACE_HEIGHT;
    int width = height * 4 / 3 < stage.width ? height * 4 / 3 : stage.width;
    return (Rect){stage.x + (stage.width - width) / 2, stage.y + (stage.height - height) / 2, width,
                  height};
}

static ScopeArt art_of(const Theme *theme)
{
    bool tinted = theme->visual_style != NULL || theme->appearance == APPEARANCE_NEON_NOIR ||
                  theme->appearance == APPEARANCE_SUNSET;
    bool live = playing_work_styles()->meter.style == NOW_PLAYING_SCOPE;
    return (ScopeArt){scope_now_playing_face(theme),
                      tinted ? theme->colors.accent : COLOR_RGB(96, 255, 136),
                      live ? trails() : NULL};
}

static int axis(int32_t value, int half)
{
    int32_t magnitude = value < 0 ? -value : value;
    return (int)(value * half * SCOPE_LIFT / ((SCOPE_LIFT - 1) * magnitude + SCOPE_KNEE));
}

static uint32_t stride_of(uint32_t rate)
{
    return rate / SCOPE_RATE_STEP + 1;
}

Point scope_now_playing_point(const AudioVisualBuffer *buffer, uint32_t first, Rect face)
{
    uint32_t stride = stride_of(buffer->rate);
    int32_t sum[2] = {0};
    for (uint32_t word = 0; word < stride * 2; word++) {
        uint32_t frame = (first + word / 2) % buffer->frames;
        sum[word & 1] += (int32_t)buffer->words[frame * 2 + (word & 1)] >> 16;
    }
    int x = axis(sum[0] / (int32_t)stride, face.width / 2 - SCOPE_MARGIN);
    int y = axis(sum[1] / (int32_t)stride, face.height / 2 - SCOPE_MARGIN);
    return (Point){face.width / 2 + x, face.height / 2 - y};
}

void scope_now_playing_capture(ScopeTrails *trails, Rect face, AudioVisualBuffer buffer)
{
    int head = (trails->head + 1) % SCOPE_TRAILS;
    uint32_t stride = stride_of(buffer.rate);
    uint32_t count = buffer.count < buffer.frames ? buffer.count : buffer.frames;
    count = count / stride < SCOPE_POINTS ? count / stride : SCOPE_POINTS;
    for (uint32_t point = 0; point < count; point++) {
        Point at = scope_now_playing_point(&buffer, buffer.first + point * stride, face);
        trails->points[head][point][0] = (uint8_t)at.x;
        trails->points[head][point][1] = (uint8_t)at.y;
    }
    trails->counts[head] = (uint8_t)count;
    trails->head = (uint8_t)head;
}

bool scope_now_playing_settled(void)
{
    const ScopeTrails *shown = trails();
    uint32_t count = 0;
    for (int index = 0; index < SCOPE_TRAILS; index++) {
        count |= shown->counts[index];
    }
    return count == 0;
}

static void rules(Canvas *canvas, Rect area, int count, Color ink)
{
    int across = count < 0 ? -count : count;
    for (int index = 1; index < across; index++) {
        Rect rule = count > 0
                        ? (Rect){area.x + area.width * index / count, area.y, 1, area.height}
                        : (Rect){area.x, area.y + area.height * index / across, area.width, 1};
        canvas_fill_rect(canvas, rule, ink);
    }
}

static void graticule(const ScopeArt *art, Canvas *canvas)
{
    Rect face = art->face;
    Color faint = color_scale(art->phosphor, SCOPE_GRID_LIGHT);
    Color bright = color_scale(art->phosphor, SCOPE_AXIS_LIGHT);
    canvas_fill_rect(canvas, face, color_scale(art->phosphor, SCOPE_GLASS_LIGHT));
    rules(canvas, face, SCOPE_COLUMNS, faint);
    rules(canvas, face, -SCOPE_ROWS, faint);
    rules(canvas, face, 2, bright);
    rules(canvas, face, -2, bright);
    rules(canvas, (Rect){face.x, face.y + face.height / 2 - 1, face.width, 3},
          SCOPE_COLUMNS * SCOPE_TICKS, bright);
    rules(canvas, (Rect){face.x + face.width / 2 - 1, face.y, 3, face.height},
          -SCOPE_ROWS * SCOPE_TICKS, bright);
}

static void trail(const ScopeArt *art, Canvas *canvas, int index, NeonInk ink)
{
    const ScopeTrails *shown = art->trails;
    const uint8_t (*points)[2] = shown->points[index];
    for (int point = 1; point < shown->counts[index]; point++) {
        Point from = {art->face.x + points[point - 1][0], art->face.y + points[point - 1][1]};
        Point to = {art->face.x + points[point][0], art->face.y + points[point][1]};
        if (ink.bright == ink.halo) {
            neon_art_stroke(canvas, from, to, ink);
        } else {
            neon_art_line(canvas, from, to, ink);
        }
    }
}

static void draw_face(void *context, Canvas *canvas)
{
    const ScopeArt *art = context;
    graticule(art, canvas);
    if (art->trails == NULL) {
        return;
    }
    Canvas glass = canvas_clipped(canvas, art->face);
    int head = art->trails->head;
    for (int age = SCOPE_TRAILS - 1; age > 0; age--) {
        Color ink = color_scale(art->phosphor, SCOPE_AFTERGLOW >> age);
        trail(art, &glass, (head + SCOPE_TRAILS - age) % SCOPE_TRAILS, (NeonInk){ink, ink});
    }
    Color core = color_between(art->phosphor, COLOR_RGB(255, 255, 255), 1, 3);
    trail(art, &glass, head, (NeonInk){core, color_scale(art->phosphor, SCOPE_HALO_LIGHT)});
}

void scope_now_playing_draw(const NowPlayingScreen *screen, Canvas *canvas)
{
    const Theme *theme = screen->config.theme;
    ScopeArt art = art_of(theme);
    Rect tube = inset(art.face, -SCOPE_BEZEL);
    Color frame = color_between(theme->colors.background, theme->colors.text, 1, 5);
    canvas_fill_rect(canvas, (Rect){tube.x + 1, tube.y, tube.width - 2, tube.height}, frame);
    canvas_fill_rect(canvas, (Rect){tube.x, tube.y + 1, tube.width, tube.height - 2}, frame);
    canvas_fill_rect(canvas, inset(art.face, -1), color_scale(frame, 128));
    draw_face(&art, canvas);
}

static Rect above_toast(const NowPlayingScreen *screen, Rect area)
{
    const Toast *toast = screen->config.toast;
    int top = toast != NULL && toast->visible ? toast_area(toast, screen->config.theme).y
                                              : area.y + area.height;
    area.height = top < area.y + area.height ? top - area.y : area.height;
    return area;
}

void scope_now_playing_step(const NowPlayingScreen *screen, bool repaint)
{
    ScopeTrails *shown = trails();
    ScopeArt art = art_of(screen->config.theme);
    if (repaint) {
        *shown = (ScopeTrails){0};
    }
    AudioVisualBuffer buffer = {0};
    if (screen->status.state == PLAYER_PLAYING) {
        buffer = hal_audio_visual_buffer();
    }
    scope_now_playing_capture(shown, art.face, buffer);
    art.trails = shown;
    Rect area = above_toast(screen, art.face);
    if (area.height > 0) {
        app_render_area(area, (FrameDrawer){draw_face, &art});
    }
}
