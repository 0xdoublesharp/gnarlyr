#include "scope_now_playing.h"

#include "app_render.h"
#include "neon_art.h"
#include "scope_trace.h"

enum {
    SCOPE_COLUMNS = 8,
    SCOPE_ROWS = 6,
    SCOPE_BEZEL = BOARD_COMPACT_DISPLAY ? 4 : 6,
    SCOPE_ROUND = BOARD_COMPACT_DISPLAY ? 8 : 12,
    SCOPE_GLASS_ROUND = BOARD_COMPACT_DISPLAY ? 5 : 8,
    SCOPE_GLASS_LIGHT = 3,
    SCOPE_GRID_LIGHT = 2
};

static ScopeTrails *trails(void)
{
    return &playing_work_styles()->neon.scope;
}

Rect scope_now_playing_face(const NowPlayingScreen *screen)
{
    const Theme *theme = screen->config.theme;
    Rect stage = now_playing_stage_art(screen);
    if (theme_is_portrait(theme)) {
        return (Rect){0, stage.y + SCOPE_BEZEL, theme->metrics.screen_width,
                      stage.height - 2 * SCOPE_BEZEL};
    }
    int width = stage.width < stage.height * 2 ? stage.width : stage.height * 2;
    stage.x += (stage.width - width) / 2;
    stage.width = width;
    return rect_inset(stage, SCOPE_BEZEL);
}

static ScopeArt art_of(const NowPlayingScreen *screen)
{
    const Theme *theme = screen->config.theme;
    bool tinted = theme->visual_style != NULL || theme->appearance == APPEARANCE_NEON_NOIR ||
                  theme->appearance == APPEARANCE_SUNSET ||
                  theme->appearance == APPEARANCE_INSTRUMENT ||
                  theme->appearance == APPEARANCE_SLEEVE;
    NowPlayingStyle style = settings_now_playing_style(screen->config.settings);
    bool live = playing_work_styles()->meter.style == style;
    Color phosphor = tinted ? theme->colors.accent : COLOR_RGB(96, 255, 136);
    Color teal = color_between(phosphor, COLOR_RGB(0, 120, 255), 1, 2);
    return (ScopeArt){.face = scope_now_playing_face(screen),
                      .phosphor = phosphor,
                      .glass = color_blend(0, teal, SCOPE_GLASS_LIGHT),
                      .surround = color_between(theme->colors.background, theme->colors.text, 1, 4),
                      .hot = color_between(phosphor, COLOR_RGB(255, 255, 255), 1, 2),
                      .stereo = style == NOW_PLAYING_STEREO_WAVE,
                      .trails = live ? trails() : NULL};
}

bool scope_now_playing_settled(void)
{
    return scope_trace_settled(trails());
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

static void draw_face(void *context, Canvas *canvas)
{
    const ScopeArt *art = context;
    graticule(art, canvas);
    if (art->trails != NULL) {
        Canvas clipped = canvas_clipped(canvas, rect_inset(art->face, 1));
        scope_trace_draw(art, &clipped);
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

void scope_now_playing_step(const NowPlayingScreen *screen, const AudioVisualBuffer *buffer,
                            bool repaint)
{
    ScopeTrails *shown = trails();
    ScopeArt art = art_of(screen);
    if (repaint) {
        *shown = (ScopeTrails){0};
    }
    if (art.stereo) {
        scope_trace_stereo(shown, art.face, *buffer);
    } else {
        scope_trace_capture(shown, art.face, *buffer);
    }
    art.trails = shown;
    Rect band = band_of(screen, art.face);
    if (!rect_is_empty(band)) {
        app_render_area(band, (FrameDrawer){draw_face, &art});
    }
}
