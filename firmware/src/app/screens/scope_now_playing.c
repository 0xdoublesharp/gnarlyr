#include "scope_now_playing.h"

#include "app_render.h"
#include "meter_now_playing.h"
#include "neon_art.h"

enum {
    SCOPE_RATE_STEP = 4410,
    SCOPE_KNEE = 32768,
    SCOPE_LIFT = 3,
    SCOPE_COLUMNS = 8,
    SCOPE_ROWS = 6,
    SCOPE_BEZEL = BOARD_COMPACT_DISPLAY ? 4 : 6,
    SCOPE_ROUND = BOARD_COMPACT_DISPLAY ? 8 : 12,
    SCOPE_GLASS_ROUND = BOARD_COMPACT_DISPLAY ? 5 : 8,
    SCOPE_MARGIN = 4,
    SCOPE_GLOW = 3,
    SCOPE_TICKS = 5,
    SCOPE_GLASS_LIGHT = 1,
    SCOPE_GRID_LIGHT = 2,
    SCOPE_AXIS_LIGHT = 4,
    SCOPE_SURROUND_LIGHT = 2,
    SCOPE_EMPTY = 255
};

typedef struct ScopeArt {
    Rect face;
    Color phosphor;
    Color surround;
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
    Rect stage = meter_now_playing_layout(theme).stage;
    int width = stage.width < stage.height * 2 ? stage.width : stage.height * 2;
    stage.x += (stage.width - width) / 2;
    stage.width = width;
    return inset(stage, SCOPE_BEZEL);
}

static ScopeArt art_of(const Theme *theme)
{
    bool tinted = theme->visual_style != NULL || theme->appearance == APPEARANCE_NEON_NOIR ||
                  theme->appearance == APPEARANCE_SUNSET;
    bool live = playing_work_styles()->meter.style == NOW_PLAYING_SCOPE;
    return (ScopeArt){
        scope_now_playing_face(theme), tinted ? theme->colors.accent : COLOR_RGB(96, 255, 136),
        color_blend(0, theme->colors.background, SCOPE_SURROUND_LIGHT), live ? trails() : NULL};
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
    const uint32_t *words = buffer->words + first % buffer->frames * 2;
    int x = axis((int32_t)words[0] >> 16, face.width / 2 - SCOPE_MARGIN);
    int y = axis((int32_t)words[1] >> 16, face.height / 2 - SCOPE_MARGIN);
    return (Point){face.width / 2 + x, face.height / 2 - y};
}

__attribute__((noinline)) static void widen(uint8_t *rows, const ScopeTrails *shown)
{
    for (int index = 0; index < SCOPE_TRAILS; index++) {
        for (int point = 0; point < shown->counts[index]; point++) {
            uint8_t y = shown->points[index][point][1];
            rows[0] = y < rows[0] ? y : rows[0];
            rows[1] = y > rows[1] ? y : rows[1];
        }
    }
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

static const int8_t SCOPE_GRID[][3] = {
    {SCOPE_COLUMNS, SCOPE_GRID_LIGHT, 0},
    {-SCOPE_ROWS, SCOPE_GRID_LIGHT, 0},
    {2, SCOPE_AXIS_LIGHT, 0},
    {-2, SCOPE_AXIS_LIGHT, 0},
    {SCOPE_COLUMNS * SCOPE_TICKS, SCOPE_GRID_LIGHT, 2},
    {-SCOPE_ROWS * SCOPE_TICKS, SCOPE_GRID_LIGHT, 2},
};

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
    for (int side = 0; side < 2; side++) {
        canvas_fill_rect(canvas,
                         (Rect){face.x, face.y + side * (face.height - SCOPE_GLASS_ROUND),
                                face.width, SCOPE_GLASS_ROUND},
                         art->surround);
    }
    Color glass = color_blend(0, art->phosphor, SCOPE_GLASS_LIGHT);
    neon_art_round(canvas, face, SCOPE_GLASS_ROUND, (NeonFill){glass, glass});
    for (size_t index = 0; index < sizeof SCOPE_GRID / sizeof SCOPE_GRID[0]; index++) {
        const int8_t *grid = SCOPE_GRID[index];
        Rect area = art->face;
        if (grid[2] != 0 && grid[0] > 0) {
            area = (Rect){area.x, area.y + area.height / 2 - grid[2], area.width, 2 * grid[2] + 1};
        } else if (grid[2] != 0) {
            area = (Rect){area.x + area.width / 2 - grid[2], area.y, 2 * grid[2] + 1, area.height};
        }
        rules(canvas, area, grid[0], color_blend(0, art->phosphor, (uint8_t)grid[1]));
    }
}

static void trace(const ScopeArt *art, Canvas *canvas, int age, NeonInk ink)
{
    int index = (art->trails->head + SCOPE_TRAILS - age) % SCOPE_TRAILS;
    const uint8_t (*points)[2] = art->trails->points[index];
    int top = canvas->clip.y - art->face.y - SCOPE_GLOW;
    int bottom = top + canvas->clip.height + 2 * SCOPE_GLOW;
    int step = age == 0 ? 1 : 2;
    for (int point = step; point < art->trails->counts[index]; point += step) {
        const uint8_t *from = points[point - step];
        const uint8_t *to = points[point];
        int low = to[1] < from[1] ? to[1] : from[1];
        if ((to[1] ^ from[1] ^ low) < top || low > bottom) {
            continue;
        }
        Point start = {art->face.x + from[0], art->face.y + from[1]};
        Point end = {art->face.x + to[0], art->face.y + to[1]};
        if (age == 0) {
            neon_art_line(canvas, start, end, ink);
        } else {
            neon_art_stroke(canvas, start, end, ink);
        }
    }
}

static const uint8_t SCOPE_AGES[SCOPE_TRAILS] = {7, 6, 3};

static void trails_draw(const ScopeArt *art, Canvas *canvas)
{
    for (int age = SCOPE_TRAILS - 1; age >= 0; age--) {
        Color glow = color_blend(0, art->phosphor, SCOPE_AGES[age]);
        Color core = age == 0 ? color_between(art->phosphor, COLOR_RGB(255, 255, 255), 1, 2) : glow;
        trace(art, canvas, age, (NeonInk){core, glow});
    }
}

static void draw_face(void *context, Canvas *canvas)
{
    const ScopeArt *art = context;
    graticule(art, canvas);
    if (art->trails != NULL) {
        Canvas clipped = canvas_clipped(canvas, inset(art->face, 1));
        trails_draw(art, &clipped);
    }
}

void scope_now_playing_draw(const NowPlayingScreen *screen, Canvas *canvas)
{
    const Theme *theme = screen->config.theme;
    ScopeArt art = art_of(theme);
    Rect tube = inset(art.face, -SCOPE_BEZEL);
    Color rim = color_between(art.surround, theme->colors.text, 1, 4);
    neon_art_round(canvas, tube, SCOPE_ROUND, (NeonFill){rim, rim});
    neon_art_round(canvas, inset(tube, 1), SCOPE_ROUND - 1, (NeonFill){art.surround, art.surround});
    draw_face(&art, canvas);
}

static Rect band_of(const NowPlayingScreen *screen, Rect face, const uint8_t *rows)
{
    Rect band = {face.x, face.y + rows[0] - SCOPE_GLOW, face.width,
                 rows[1] - rows[0] + 1 + 2 * SCOPE_GLOW};
    const Toast *toast = screen->config.toast;
    if (toast != NULL && toast->visible) {
        int top = toast_area(toast, screen->config.theme).y;
        face.height = top - face.y < face.height ? top - face.y : face.height;
    }
    return rect_intersection(band, face);
}

void scope_now_playing_step(const NowPlayingScreen *screen, bool repaint)
{
    ScopeTrails *shown = trails();
    ScopeArt art = art_of(screen->config.theme);
    uint8_t rows[2] = {SCOPE_EMPTY, 0};
    if (repaint) {
        *shown = (ScopeTrails){0};
        rows[0] = 0;
        rows[1] = SCOPE_EMPTY;
    }
    widen(rows, shown);
    AudioVisualBuffer buffer =
        screen->status.state == PLAYER_PLAYING ? hal_audio_visual_buffer() : (AudioVisualBuffer){0};
    scope_now_playing_capture(shown, art.face, buffer);
    widen(rows, shown);
    art.trails = shown;
    Rect band = band_of(screen, art.face, rows);
    if (!rect_is_empty(band)) {
        app_render_area(band, (FrameDrawer){draw_face, &art});
    }
}
