#include "meter_now_playing.h"

#include "app_render.h"
#include "core/deadline.h"
#include "core/hash.h"
#include "core/seam.h"
#include "gfx/strip_renderer.h"
#include "hal/audio.h"
#include "hal/display.h"
#include "neon_art.h"
#include "playing_work.h"
#include "scope_now_playing.h"
#include "sunset_art.h"
#include "ui/label.h"
#include "ui/toast.h"

enum {
    METER_PEAK_LEVEL = 30000,
    METER_PEAK_HOLD_MS = 500,
    METER_CAP_HOLD_MS = 400,
    METER_LONGEST_STEP_MS = 240
};

typedef struct MeterTick {
    uint8_t shown[2];
    bool lit[2];
    uint8_t bars[AUDIO_VISUAL_BANDS];
    uint8_t caps[AUDIO_VISUAL_BANDS];
    uint8_t pulse;
} MeterTick;

MeterNowPlayingLayout meter_now_playing_layout(const Theme *theme)
{
    NowPlayingFrame frame = now_playing_frame(theme, true);
    return (MeterNowPlayingLayout){.stage = frame.art, .text = frame.column};
}

static MeterState *meter(void)
{
    return &playing_module_work.as.styles.meter;
}

void meter_now_playing_reset(void)
{
    *meter() = (MeterState){.frame = UINT32_MAX};
}

static SunsetArt art_of(const NowPlayingScreen *screen)
{
    const Theme *theme = screen->config.theme;
    bool vu = settings_now_playing_style(screen->config.settings) == NOW_PLAYING_VU;
    SunsetArt art = sunset_art_make(theme, now_playing_stage_art(screen), meter(), vu);
    const Toast *toast = screen->config.toast;
    art.now_ms = screen->now_ms;
    art.hole = toast != NULL && toast->visible ? toast_area(toast, theme) : (Rect){0};
    return art;
}

void meter_now_playing_draw(const NowPlayingScreen *screen, Canvas *canvas)
{
    playing_work_styles();
    SunsetArt art = art_of(screen);
    sunset_art_draw(&art, canvas);
}

static void draw_motion(void *context, Canvas *canvas)
{
    sunset_art_draw(context, canvas);
}

static void render_strips(SunsetArt *art, Rect visible)
{
    if (rect_is_empty(visible)) {
        return;
    }
    StripRenderer renderer = {.strip_pixels = playing_work_styles()->neon.pixels,
                              .area = visible,
                              .strip_height = PLAYING_NEON_PIXELS / visible.width,
                              .drawer_paints_everything = true};
    strip_renderer_render(&renderer, (FrameDrawer){draw_motion, art},
                          (FrameSink){app_render_send_pixels, NULL});
}

static void render(SunsetArt *art, Rect area)
{
    Rect visible = rect_intersection(area, art->scene.stage);
    Rect hole = rect_intersection(visible, art->hole);
    if (rect_is_empty(hole)) {
        render_strips(art, visible);
        return;
    }
    int right = hole.x + hole.width;
    int bottom = hole.y + hole.height;
    render_strips(art, (Rect){visible.x, visible.y, visible.width, hole.y - visible.y});
    render_strips(art,
                  (Rect){visible.x, bottom, visible.width, visible.y + visible.height - bottom});
    render_strips(art, (Rect){visible.x, hole.y, hole.x - visible.x, hole.height});
    render_strips(art, (Rect){right, hole.y, visible.x + visible.width - right, hole.height});
}

static Rect rows_between(int x, int width, int first, int second)
{
    int top = first < second ? first : second;
    int bottom = first > second ? first : second;
    return (Rect){x, top, width, bottom - top};
}

static MeterTick tick_of(const MeterState *state)
{
    MeterTick tick = {.pulse = state->pulse};
    for (int side = 0; side < 2; side++) {
        tick.shown[side] = state->shown[side];
        tick.lit[side] = sunset_art_peak_lit(state, side, state->updated_ms);
    }
    for (int band = 0; band < AUDIO_VISUAL_BANDS; band++) {
        tick.bars[band] = state->bars[band];
        tick.caps[band] = state->caps[band];
    }
    return tick;
}

static int segment_mark(const MeterTick *tick, int side)
{
    int lit = sunset_scene_lit(tick->shown[side]);
    int hold = sunset_scene_lit(tick->caps[side]);
    return lit * SUNSET_SEGMENTS * 2 + hold * 2 + (tick->lit[side] ? 1 : 0);
}

static void render_row(SunsetArt *art, const MeterTick *before, const MeterTick *now, int side)
{
    int was = segment_mark(before, side);
    int is = segment_mark(now, side);
    if (was == is) {
        return;
    }
    int low = SUNSET_SEGMENTS;
    int high = 0;
    int marks[] = {sunset_scene_lit(before->shown[side]), sunset_scene_lit(now->shown[side]),
                   sunset_scene_lit(before->caps[side]) - 1, sunset_scene_lit(now->caps[side]) - 1};
    for (int index = 0; index < 4; index++) {
        int mark = marks[index] < 0 ? 0 : marks[index];
        low = mark < low ? mark : low;
        high = mark > high ? mark : high;
    }
    if (before->lit[side] != now->lit[side]) {
        high = SUNSET_SEGMENTS - 1;
    }
    high = high < SUNSET_SEGMENTS ? high : SUNSET_SEGMENTS - 1;
    low = low > 0 ? low - 1 : 0;
    Rect first = sunset_scene_segment(&art->scene, side, low);
    Rect last = sunset_scene_segment(&art->scene, side, high);
    render(art, (Rect){first.x, first.y, last.x + last.width - first.x, first.height});
}

static void render_caps(SunsetArt *art, Rect column, uint8_t was, uint8_t now)
{
    int first = sunset_scene_bar_top(&art->scene, was) - 3;
    int second = sunset_scene_bar_top(&art->scene, now) - 3;
    int distance = first > second ? first - second : second - first;
    if (distance < 4) {
        render(art, rows_between(column.x, column.width, first < second ? first : second,
                                 (first > second ? first : second) + 2));
        return;
    }
    render(art, (Rect){column.x, first, column.width, 2});
    render(art, (Rect){column.x, second, column.width, 2});
}

static void render_band(SunsetArt *art, const MeterTick *before, int band)
{
    const SunsetScene *scene = &art->scene;
    Rect column = sunset_scene_bar(scene, band);
    uint8_t level = art->meter->bars[band];
    int was = sunset_scene_bar_top(scene, before->bars[band]);
    int now = sunset_scene_bar_top(scene, level);
    if (was != now) {
        render(art, rows_between(column.x - 1, column.width + 2, (was < now ? was : now) - 1,
                                 (was > now ? was : now) + 1));
        int deep = sunset_scene_reflection(scene, before->bars[band]);
        int depth = sunset_scene_reflection(scene, level);
        if (deep != depth) {
            render(art, rows_between(column.x, column.width, scene->horizon + deep,
                                     scene->horizon + depth));
        }
    }
    if (before->caps[band] != art->meter->caps[band]) {
        render_caps(art, column, before->caps[band], art->meter->caps[band]);
    }
}

static void render_floor(SunsetArt *art)
{
    Rect floor = sunset_scene_floor(&art->scene);
    for (int line = 0; line < art->scene.floor_lines; line++) {
        render(art, (Rect){floor.x, sunset_scene_floor_line(&art->scene, line), floor.width, 1});
    }
}

static void render_changes(SunsetArt *art, const MeterTick *before)
{
    if (before->pulse != art->meter->pulse) {
        render_floor(art);
    }
    if (art->sun_meter) {
        MeterTick now = tick_of(art->meter);
        for (int side = 0; side < 2; side++) {
            now.lit[side] = sunset_art_peak_lit(art->meter, side, art->now_ms);
        }
        render_row(art, before, &now, 0);
        render_row(art, before, &now, 1);
        return;
    }
    for (int band = 0; band < AUDIO_VISUAL_BANDS; band++) {
        render_band(art, before, band);
    }
}

static uint8_t falling(uint8_t value, unsigned fall)
{
    return value > fall ? (uint8_t)(value - fall) : 0;
}

static void update_bars(MeterState *state, const AudioVisualLevels *levels, uint32_t elapsed,
                        uint32_t now)
{
    for (int band = 0; band < AUDIO_VISUAL_BANDS; band++) {
        uint8_t next = levels->band[band];
        uint8_t lower = falling(state->bars[band], elapsed / 4);
        state->bars[band] = next > lower ? next : lower;
        if (next >= state->caps[band] && next > 0) {
            state->caps[band] = next;
            state->cap_until[band] = now + METER_CAP_HOLD_MS;
        } else if (deadline_reached(now, state->cap_until[band])) {
            state->caps[band] = falling(state->caps[band], elapsed / 12);
        }
    }
}

static void update_needles(MeterState *state, const AudioVisualLevels *levels, uint32_t elapsed,
                           uint32_t now)
{
    for (int channel = 0; channel < 2; channel++) {
        audio_visual_needle(&state->needles[channel], levels->mean[channel], elapsed);
        state->shown[channel] = audio_visual_db((uint32_t)state->needles[channel].position / 256);
        if (levels->peak[channel] >= METER_PEAK_LEVEL) {
            state->peak_until[channel] = now + METER_PEAK_HOLD_MS;
        }
        if (state->shown[channel] >= state->caps[channel]) {
            state->caps[channel] = state->shown[channel];
            state->cap_until[channel] = now + METER_CAP_HOLD_MS;
        } else if (deadline_reached(now, state->cap_until[channel])) {
            state->caps[channel] = falling(state->caps[channel], elapsed / 12);
        }
    }
}

static uint8_t energy_of(const AudioVisualLevels *levels, bool vu)
{
    if (vu) {
        return audio_visual_db(levels->bass);
    }
    uint8_t energy = levels->band[0] > levels->band[1] ? levels->band[0] : levels->band[1];
    return energy > levels->band[2] ? energy : levels->band[2];
}

static void update(const NowPlayingScreen *screen, const AudioVisualLevels *levels,
                   uint32_t elapsed, const SunsetArt *art)
{
    MeterState *state = meter();
    if (art->sun_meter) {
        update_needles(state, levels, elapsed, screen->now_ms);
    } else {
        update_bars(state, levels, elapsed, screen->now_ms);
    }
    if (art->scene.pulse) {
        uint8_t pulse = sunset_scene_pulse(state->pulse, energy_of(levels, art->sun_meter));
        state->pulse = pulse < state->pulse && state->frame % 2 != 0 ? state->pulse : pulse;
    } else {
        state->pulse = 0;
    }
}

static bool rest(MeterState *state, FrameDiff *diff)
{
    state->active = false;
    return frame_diff_set_mask(diff, (Rect){0});
}

static uint32_t look_of(const NowPlayingScreen *screen)
{
    const Theme *theme = screen->config.theme;
    bool no_cue = now_playing_hides_cue(screen);
    uint32_t look = hash_update(HASH_START, &theme->colors, sizeof theme->colors);
    look = hash_update(look, &theme->metrics.screen_width, sizeof theme->metrics.screen_width);
    look = hash_update(look, &no_cue, sizeof no_cue);
    if (theme->visual_style != NULL) {
        look = hash_update(look, theme->visual_style, sizeof *theme->visual_style);
    }
    return hash_update(look, &theme->fonts.title, sizeof theme->fonts.title);
}

static void follow(MeterState *state, const NowPlayingScreen *screen, NowPlayingStyle style)
{
    uint32_t look = look_of(screen);
    if (state->style != style || state->track != screen->status.track ||
        state->text_changed_ms != screen->text_changed_ms || state->look != look) {
        meter_now_playing_reset();
        state->style = style;
        state->track = screen->status.track;
        state->text_changed_ms = screen->text_changed_ms;
        state->look = look;
        state->repaint = true;
    }
}

static bool mask_stage(const NowPlayingScreen *screen, FrameDiff *diff)
{
    return frame_diff_set_mask(diff, now_playing_stage_art(screen));
}

static AudioVisualBuffer audio_of(const NowPlayingScreen *screen)
{
    return screen->status.state == PLAYER_PLAYING ? hal_audio_visual_buffer()
                                                  : (AudioVisualBuffer){0};
}

static bool audio_first(const MeterState *state, const NowPlayingScreen *screen,
                        const AudioVisualBuffer *buffer)
{
    return state->active && buffer->count < buffer->frames / 2 &&
           screen->now_ms - state->updated_ms < METER_LONGEST_STEP_MS;
}

static void step_meter(NowPlayingScreen *screen, const AudioVisualBuffer *buffer, uint32_t elapsed,
                       bool repaint)
{
    bool spectrum = meter()->style == NOW_PLAYING_SPECTRUM;
    AudioVisualLevels levels = audio_visual_measure(neon_art_audio_work(), *buffer, spectrum);
    MeterTick before = tick_of(meter());
    SunsetArt art = art_of(screen);
    update(screen, &levels, elapsed, &art);
    if (repaint) {
        render(&art, art.scene.stage);
    } else {
        render_changes(&art, &before);
    }
    hal_display_present();
}

static void step(NowPlayingScreen *screen, const AudioVisualBuffer *buffer, uint32_t interval)
{
    MeterState *state = meter();
    uint32_t elapsed = state->active ? screen->now_ms - state->updated_ms : interval;
    elapsed = elapsed > METER_LONGEST_STEP_MS ? METER_LONGEST_STEP_MS : elapsed;
    bool repaint = state->repaint;
    state->active = true;
    state->repaint = false;
    state->frame = screen->now_ms / interval;
    if (state->style == NOW_PLAYING_SCOPE) {
        scope_now_playing_step(screen, buffer, repaint);
    } else {
        step_meter(screen, buffer, elapsed, repaint);
    }
    state->updated_ms = screen->now_ms;
}

static void draw_when_fed(NowPlayingScreen *screen, uint32_t interval)
{
    AudioVisualBuffer buffer = audio_of(screen);
    if (!audio_first(meter(), screen, &buffer)) {
        step(screen, &buffer, interval);
    }
}

static bool settled(const MeterState *state)
{
    uint32_t shown = state->updated_ms;
    uint32_t level = (uint32_t)state->pulse | state->shown[0] | state->shown[1] |
                     sunset_art_peak_lit(state, 0, shown) | sunset_art_peak_lit(state, 1, shown);
    for (int band = 0; band < AUDIO_VISUAL_BANDS; band++) {
        level |= (uint32_t)state->bars[band] | state->caps[band];
    }
    return level == 0;
}

static bool due(const MeterState *state, const NowPlayingScreen *screen, NowPlayingStyle style,
                uint32_t *interval)
{
    const ThemeVisualStyle *visual = screen->config.theme->visual_style;
    bool scope = style == NOW_PLAYING_SCOPE;
    *interval = visual != NULL && !scope ? visual->wait_frame_ms : 0;
    if (*interval != 0) {
        return !state->active || screen->now_ms - state->updated_ms >= *interval;
    }
    *interval = scope ? SCOPE_FRAME_MS : AUDIO_VISUAL_FRAME_MS;
    return !state->active || state->frame != screen->now_ms / *interval;
}

CORE_SEAM bool meter_now_playing_animate(NowPlayingScreen *screen, FrameDiff *diff, bool visible)
{
    MeterState *state = &playing_work_styles()->meter;
    NowPlayingStyle style = settings_now_playing_style(screen->config.settings);
    bool still = style == NOW_PLAYING_SCOPE ? scope_now_playing_settled() : settled(state);
    bool moving = screen->status.state == PLAYER_PLAYING || !still;
    bool active = visible && screen->status.has_track && moving &&
                  !now_playing_feedback_visible(screen->feedback, screen->feedback_started_ms,
                                                screen->now_ms);
    if (!active) {
        return rest(state, diff);
    }
    uint32_t interval;
    bool ready = due(state, screen, style, &interval);
    if (ready) {
        follow(state, screen, style);
    }
    bool changed = mask_stage(screen, diff);
    if (ready) {
        draw_when_fed(screen, interval);
    }
    return changed;
}
