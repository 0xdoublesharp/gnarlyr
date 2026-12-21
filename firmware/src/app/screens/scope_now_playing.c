#include "scope_now_playing.h"

#include "app_render.h"
#include "meter_now_playing.h"
#include "neon_art.h"

enum {
    SCOPE_RATE_STEP = 10000,
    SCOPE_DELAY = 9,
    SCOPE_DELAY_SCALE = 10000,
    SCOPE_FLOOR = 8192,
    SCOPE_RELEASE = 8,
    SCOPE_OLD_STEP = 2,
    SCOPE_SLOW = BOARD_COMPACT_DISPLAY ? 6 : 12,
    SCOPE_FAST = BOARD_COMPACT_DISPLAY ? 16 : 32,
    SCOPE_SPEEDS = 3,
    SCOPE_COLUMNS = 8,
    SCOPE_ROWS = 6,
    SCOPE_BEZEL = BOARD_COMPACT_DISPLAY ? 4 : 6,
    SCOPE_ROUND = BOARD_COMPACT_DISPLAY ? 8 : 12,
    SCOPE_GLASS_ROUND = BOARD_COMPACT_DISPLAY ? 5 : 8,
    SCOPE_MARGIN = 2,
    SCOPE_GLASS_LIGHT = 3,
    SCOPE_GRID_LIGHT = 2
};

typedef struct ScopeArt {
    Rect face;
    Color phosphor;
    Color glass;
    Color surround;
    const ScopeTrails *trails;
} ScopeArt;

typedef struct ScopeBeam {
    Color inks[SCOPE_SPEEDS];
    int reach;
    int top;
    int bottom;
} ScopeBeam;

static ScopeTrails *trails(void)
{
    return &playing_work_styles()->neon.scope;
}

static Rect face_in(Rect stage)
{
    int width = stage.width < stage.height * 2 ? stage.width : stage.height * 2;
    stage.x += (stage.width - width) / 2;
    stage.width = width;
    return rect_inset(stage, SCOPE_BEZEL);
}

Rect scope_now_playing_face(const Theme *theme)
{
    return face_in(meter_now_playing_layout(theme).stage);
}

static ScopeArt art_of(const NowPlayingScreen *screen)
{
    const Theme *theme = screen->config.theme;
    bool tinted = theme->visual_style != NULL || theme->appearance == APPEARANCE_NEON_NOIR ||
                  theme->appearance == APPEARANCE_SUNSET ||
                  theme->appearance == APPEARANCE_INSTRUMENT;
    bool live = playing_work_styles()->meter.style == NOW_PLAYING_SCOPE;
    Color phosphor = tinted ? theme->colors.accent : COLOR_RGB(96, 255, 136);
    Color teal = color_between(phosphor, COLOR_RGB(0, 120, 255), 1, 2);
    return (ScopeArt){
        face_in(now_playing_stage_art(screen)), phosphor, color_blend(0, teal, SCOPE_GLASS_LIGHT),
        color_between(theme->colors.background, theme->colors.text, 1, 4), live ? trails() : NULL};
}

__attribute__((noinline)) static int axis(int32_t value, int half, uint32_t level)
{
    int32_t linear = value * half / (int32_t)level;
    int32_t magnitude = linear < 0 ? -linear : linear;
    int32_t knee = half * 3 / 4;
    int32_t room = half - knee;
    int32_t over = magnitude - knee;
    if (over > 0) {
        magnitude = knee + over * room / (over + room);
    }
    return (int)(linear < 0 ? -magnitude : magnitude);
}

static int32_t sample_at(const AudioVisualBuffer *buffer, uint32_t frame, int channel)
{
    return (int32_t)buffer->words[frame % buffer->frames * 2 + (uint32_t)channel] >> 16;
}

static int32_t mean_at(const AudioVisualBuffer *buffer, uint32_t frame, uint32_t stride,
                       int channel)
{
    int32_t sum = 0;
    for (uint32_t step = 0; step < stride; step++) {
        sum += sample_at(buffer, frame + step, channel);
    }
    return sum / (int32_t)stride;
}

static int32_t magnitude_of(int32_t value)
{
    return value < 0 ? -value : value;
}

static uint32_t follow(uint32_t level, const AudioVisualBuffer *buffer, uint32_t stride,
                       uint32_t count)
{
    uint32_t sum = 0;
    for (uint32_t point = 0; point < count * 2; point++) {
        sum += (uint32_t)magnitude_of(
            sample_at(buffer, buffer->first + point / 2 * stride, (int)(point & 1)));
    }
    uint32_t target = sum / (count + 1);
    target = target > SCOPE_FLOOR ? target : SCOPE_FLOOR;
    return target > level ? target : level - (level - target) / SCOPE_RELEASE;
}

void scope_now_playing_capture(ScopeTrails *trails, Rect face, AudioVisualBuffer buffer)
{
    int head = (trails->head + 1) % SCOPE_TRAILS;
    uint32_t stride = buffer.rate / SCOPE_RATE_STEP + 1;
    uint32_t lag = buffer.rate * SCOPE_DELAY / SCOPE_DELAY_SCALE;
    uint32_t count = buffer.count < buffer.frames ? buffer.count : buffer.frames;
    count = count > lag ? (count - lag) / stride : 0;
    count = count < SCOPE_POINTS ? count : SCOPE_POINTS;
    uint32_t level = trails->level = follow(trails->level, &buffer, stride, count);
    for (uint32_t point = 0; point < count; point++) {
        uint32_t at = buffer.first + point * stride;
        int x = axis(mean_at(&buffer, at + lag, stride, 0), face.width / 2 - SCOPE_MARGIN, level);
        int y = axis(mean_at(&buffer, at, stride, 1), face.height / 2 - SCOPE_MARGIN, level);
        trails->points[head][point][0] = (uint8_t)(face.width / 2 + x);
        trails->points[head][point][1] = (uint8_t)(face.height / 2 - y);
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
    canvas_fill_rect(canvas, (Rect){face.x, face.y, face.width, SCOPE_GLASS_ROUND}, art->surround);
    canvas_fill_rect(
        canvas,
        (Rect){face.x, face.y + face.height - SCOPE_GLASS_ROUND, face.width, SCOPE_GLASS_ROUND},
        art->surround);
    neon_art_round(canvas, face, SCOPE_GLASS_ROUND, (NeonFill){art->glass, art->glass});
    Color grid = color_blend(art->glass, COLOR_RGB(150, 220, 220), SCOPE_GRID_LIGHT);
    rules(canvas, face, SCOPE_COLUMNS, grid);
    rules(canvas, face, -SCOPE_ROWS, grid);
}

static int speed_of(const uint8_t *from, const uint8_t *to, const ScopeBeam *beam)
{
    int low = from[1] < to[1] ? from[1] : to[1];
    if ((from[1] ^ to[1] ^ low) < beam->top || low > beam->bottom) {
        return SCOPE_SPEEDS;
    }
    int distance = (from[0] > to[0] ? from[0] - to[0] : to[0] - from[0]) +
                   (from[1] > to[1] ? from[1] - to[1] : to[1] - from[1]);
    return distance <= SCOPE_SLOW ? 0 : distance <= SCOPE_FAST ? 1 : 2;
}

static void trace(const ScopeArt *art, Canvas *canvas, int age, const ScopeBeam *beam)
{
    int index = (art->trails->head + SCOPE_TRAILS - age) % SCOPE_TRAILS;
    const uint8_t (*points)[2] = art->trails->points[index];
    int step = age == 0 ? 1 : SCOPE_OLD_STEP;
    for (int point = step; point < art->trails->counts[index]; point += step) {
        const uint8_t *from = points[point - step];
        const uint8_t *to = points[point];
        int speed = speed_of(from, to, beam);
        if (speed < beam->reach) {
            Color ink = beam->inks[speed];
            neon_art_stroke(canvas, (Point){art->face.x + from[0], art->face.y + from[1]},
                            (Point){art->face.x + to[0], art->face.y + to[1]}, (NeonInk){ink, ink});
        }
    }
}

static const uint8_t SCOPE_AGES[SCOPE_TRAILS] = {16, 9, 5};
static const uint8_t SCOPE_BRIGHTS[SCOPE_SPEEDS] = {15, 9, 4};

static void trails_draw(const ScopeArt *art, Canvas *canvas)
{
    for (int age = SCOPE_TRAILS - 1; age >= 0; age--) {
        ScopeBeam beam = {{0}, 0, canvas->clip.y - art->face.y - 1, 0};
        beam.bottom = beam.top + canvas->clip.height + 2;
        for (int speed = 0; speed < SCOPE_SPEEDS; speed++) {
            int light = SCOPE_AGES[age] * SCOPE_BRIGHTS[speed] / 16;
            beam.inks[speed] = color_blend(art->glass, art->phosphor, (uint8_t)light);
            beam.reach += light > 2 ? 1 : 0;
        }
        if (age == 0) {
            beam.inks[0] = color_between(art->phosphor, COLOR_RGB(255, 255, 255), 1, 2);
        }
        trace(art, canvas, age, &beam);
    }
}

static void draw_face(void *context, Canvas *canvas)
{
    const ScopeArt *art = context;
    graticule(art, canvas);
    if (art->trails != NULL) {
        Canvas clipped = canvas_clipped(canvas, rect_inset(art->face, 1));
        trails_draw(art, &clipped);
    }
}

void scope_now_playing_draw(const NowPlayingScreen *screen, Canvas *canvas)
{
    ScopeArt art = art_of(screen);
    Rect tube = rect_inset(art.face, -SCOPE_BEZEL);
    neon_art_round(canvas, tube, SCOPE_ROUND, (NeonFill){art.surround, art.surround});
    draw_face(&art, canvas);
}

static Rect band_of(const NowPlayingScreen *screen, Rect face)
{
    const Toast *toast = screen->config.toast;
    if (toast != NULL && toast->visible) {
        int top = toast_area(toast, screen->config.theme).y;
        face.height = top - face.y < face.height ? top - face.y : face.height;
    }
    return face;
}

void scope_now_playing_step(const NowPlayingScreen *screen, bool repaint)
{
    ScopeTrails *shown = trails();
    ScopeArt art = art_of(screen);
    if (repaint) {
        *shown = (ScopeTrails){0};
    }
    AudioVisualBuffer buffer =
        screen->status.state == PLAYER_PLAYING ? hal_audio_visual_buffer() : (AudioVisualBuffer){0};
    scope_now_playing_capture(shown, art.face, buffer);
    art.trails = shown;
    Rect band = band_of(screen, art.face);
    if (!rect_is_empty(band)) {
        app_render_area(band, (FrameDrawer){draw_face, &art});
    }
}
