#include "meter_now_playing.h"

#include "app_render.h"
#include "core/hash.h"
#include "core/seam.h"
#include "gfx/strip_renderer.h"
#include "hal/audio.h"
#include "hal/display.h"
#include "meter_ballistics.h"
#include "neon_art.h"
#include "playing_work.h"
#include "scope_now_playing.h"
#include "sunset_art.h"
#include "ui/label.h"
#include "ui/toast.h"

enum {
    DIRTY_RECT_CAPACITY = 24,
    DIRTY_EAGER_MERGE_BUDGET = 64,
    DIRTY_MERGE_BUDGET = 256,
    DMA_EVEN_MIN_PIXELS = 192
};

typedef struct DirtyBox {
    int16_t left;
    int16_t top;
    int16_t right;
    int16_t bottom;
} DirtyBox;

typedef struct DirtyRects {
    DirtyBox items[DIRTY_RECT_CAPACITY];
    int count;
} DirtyRects;

typedef struct MeterTick {
    uint8_t shown[2];
    bool lit[2];
    uint8_t bars[AUDIO_VISUAL_BANDS];
    uint8_t caps[AUDIO_VISUAL_BANDS];
    uint8_t pulse;
} MeterTick;

static int min_int(int first, int second)
{
    return first < second ? first : second;
}

static int max_int(int first, int second)
{
    return first > second ? first : second;
}

static int strip_height_for(int width, int height)
{
    int strip = PLAYING_NEON_PIXELS / width;
    if ((width & 1) != 0 && height > strip && strip > 1 && (strip & 1) != 0) {
        strip--;
    }
    return strip;
}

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
                              .strip_height = strip_height_for(visible.width, visible.height),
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

static DirtyBox box_union(DirtyBox first, DirtyBox second)
{
    return (DirtyBox){.left = (int16_t)min_int(first.left, second.left),
                      .top = (int16_t)min_int(first.top, second.top),
                      .right = (int16_t)max_int(first.right, second.right),
                      .bottom = (int16_t)max_int(first.bottom, second.bottom)};
}

static int box_area(DirtyBox box)
{
    return (int)(box.right - box.left) * (int)(box.bottom - box.top);
}

static int box_strips(DirtyBox box)
{
    int width = (int)(box.right - box.left);
    int height = (int)(box.bottom - box.top);
    int strip = strip_height_for(width, height);
    return (height + strip - 1) / strip;
}

/*
 * Merge two dirty boxes when coalescing cuts strip/display transfers without
 * adding more than `budget` extra pixels per saved strip (or when overlap
 * makes the union no larger than drawing both separately).
 */
static bool merge_pays_off(DirtyBox first, DirtyBox second, int budget, int *extra_out)
{
    DirtyBox joined = box_union(first, second);
    int area = box_area(joined);
    int extra = area - box_area(first) - box_area(second);
    *extra_out = extra;
    if (area <= PLAYING_NEON_PIXELS) {
        return extra <= budget;
    }
    if (extra > budget * 4) {
        return false;
    }
    int saved = box_strips(first) + box_strips(second) - box_strips(joined);
    if (extra <= 0 && saved >= 0) {
        return true;
    }
    return saved > 0 && extra <= saved * budget;
}

static bool merge_best_pair(DirtyRects *dirty, int budget)
{
    int first = -1;
    int second = -1;
    int best_extra = INT32_MAX;
    for (int left = 0; left < dirty->count; left++) {
        for (int right = left + 1; right < dirty->count; right++) {
            int extra;
            if (merge_pays_off(dirty->items[left], dirty->items[right], budget, &extra) &&
                extra < best_extra) {
                first = left;
                second = right;
                best_extra = extra;
            }
        }
    }
    if (first < 0) {
        return false;
    }
    dirty->items[first] = box_union(dirty->items[first], dirty->items[second]);
    dirty->items[second] = dirty->items[--dirty->count];
    return true;
}

static void dirty_merge_least_waste(DirtyRects *dirty, DirtyBox box)
{
    int best = 0;
    int best_extra = INT32_MAX;
    for (int index = 0; index < dirty->count; index++) {
        int extra = box_area(box_union(dirty->items[index], box)) - box_area(dirty->items[index]) -
                    box_area(box);
        if (extra < best_extra) {
            best = index;
            best_extra = extra;
        }
    }
    dirty->items[best] = box_union(dirty->items[best], box);
}

static void dirty_add(DirtyRects *dirty, Rect area, Rect stage)
{
    Rect visible = rect_intersection(area, stage);
    if (rect_is_empty(visible)) {
        return;
    }
    DirtyBox box = {(int16_t)visible.x, (int16_t)visible.y, (int16_t)(visible.x + visible.width),
                    (int16_t)(visible.y + visible.height)};
    int best = -1;
    int best_extra = INT32_MAX;
    for (int index = 0; index < dirty->count; index++) {
        int extra;
        if (merge_pays_off(dirty->items[index], box, DIRTY_EAGER_MERGE_BUDGET, &extra) &&
            extra < best_extra) {
            best = index;
            best_extra = extra;
        }
    }
    if (best >= 0) {
        dirty->items[best] = box_union(dirty->items[best], box);
    } else if (dirty->count < DIRTY_RECT_CAPACITY || merge_best_pair(dirty, DIRTY_MERGE_BUDGET)) {
        dirty->items[dirty->count++] = box;
    } else {
        dirty_merge_least_waste(dirty, box);
    }
}

static Rect box_to_rect(DirtyBox box, Rect stage)
{
    int left = box.left;
    int width = (int)box.right - left;
    int height = (int)box.bottom - box.top;
    int area = width * height;
    /* Widen odd-by-odd DMA-sized boxes by 1 px within stage so VOP keeps DMA
       instead of falling back to PIO on an odd pixel count. */
    if ((width & 1) != 0 && (height & 1) != 0 && area >= DMA_EVEN_MIN_PIXELS &&
        (area > PLAYING_NEON_PIXELS || (width + 1) * height <= PLAYING_NEON_PIXELS)) {
        if (left + width < stage.x + stage.width) {
            width++;
        } else if (left > stage.x) {
            left--;
            width++;
        }
    }
    return (Rect){left, box.top, width, height};
}

static void dirty_flush(SunsetArt *art, DirtyRects *dirty)
{
    while (dirty->count > 1 && merge_best_pair(dirty, DIRTY_MERGE_BUDGET)) {
    }
    for (int index = 0; index < dirty->count; index++) {
        render(art, box_to_rect(dirty->items[index], art->scene.stage));
    }
}

static Rect rows_between(int x, int width, int first, int second)
{
    int top = min_int(first, second);
    int bottom = max_int(first, second);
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

static Rect row_change(const SunsetScene *scene, const MeterTick *before, const MeterTick *now,
                       int side)
{
    if (segment_mark(before, side) == segment_mark(now, side)) {
        return (Rect){0};
    }
    int low = SUNSET_SEGMENTS;
    int high = 0;
    int marks[] = {sunset_scene_lit(before->shown[side]), sunset_scene_lit(now->shown[side]),
                   sunset_scene_lit(before->caps[side]) - 1, sunset_scene_lit(now->caps[side]) - 1};
    for (int index = 0; index < 4; index++) {
        int mark = marks[index] < 0 ? 0 : marks[index];
        low = min_int(mark, low);
        high = max_int(mark, high);
    }
    if (before->lit[side] != now->lit[side]) {
        high = SUNSET_SEGMENTS - 1;
    }
    high = min_int(high, SUNSET_SEGMENTS - 1);
    low = low > 0 ? low - 1 : 0;
    Rect first = sunset_scene_segment(scene, side, low);
    Rect last = sunset_scene_segment(scene, side, high);
    return (Rect){first.x, first.y, last.x + last.width - first.x, first.height};
}

static void collect_caps(DirtyRects *dirty, const SunsetArt *art, const MeterTick *before, int band)
{
    const SunsetScene *scene = &art->scene;
    int first = sunset_scene_bar_top(scene, before->caps[band]) - 3;
    int second = sunset_scene_bar_top(scene, art->meter->caps[band]) - 3;
    if (first == second) {
        return;
    }
    Rect column = sunset_scene_bar(scene, band);
    int distance = first > second ? first - second : second - first;
    if (distance < 4) {
        dirty_add(dirty,
                  rows_between(column.x, column.width, min_int(first, second),
                               max_int(first, second) + 2),
                  scene->stage);
        return;
    }
    dirty_add(dirty, (Rect){column.x, first, column.width, 2}, scene->stage);
    dirty_add(dirty, (Rect){column.x, second, column.width, 2}, scene->stage);
}

static void collect_band(DirtyRects *dirty, const SunsetArt *art, const MeterTick *before, int band)
{
    const SunsetScene *scene = &art->scene;
    Rect column = sunset_scene_bar(scene, band);
    uint8_t level = art->meter->bars[band];
    int was = sunset_scene_bar_top(scene, before->bars[band]);
    int now = sunset_scene_bar_top(scene, level);
    if (was != now) {
        dirty_add(dirty,
                  rows_between(column.x - 1, column.width + 2, min_int(was, now) - 1,
                               max_int(was, now) + 1),
                  scene->stage);
        int deep = sunset_scene_reflection(scene, before->bars[band]);
        int depth = sunset_scene_reflection(scene, level);
        if (deep != depth) {
            dirty_add(
                dirty,
                rows_between(column.x, column.width, scene->horizon + deep, scene->horizon + depth),
                scene->stage);
        }
    }
    if (before->caps[band] != art->meter->caps[band]) {
        collect_caps(dirty, art, before, band);
    }
}

static void collect_floor(DirtyRects *dirty, const SunsetScene *scene)
{
    Rect floor = sunset_scene_floor(scene);
    for (int line = 0; line < scene->floor_lines; line++) {
        dirty_add(dirty, (Rect){floor.x, sunset_scene_floor_line(scene, line), floor.width, 1},
                  scene->stage);
    }
}

static void render_changes(SunsetArt *art, const MeterTick *before)
{
    DirtyRects dirty = {0};
    if (before->pulse != art->meter->pulse) {
        collect_floor(&dirty, &art->scene);
    }
    if (art->sun_meter) {
        MeterTick now = tick_of(art->meter);
        for (int side = 0; side < 2; side++) {
            now.lit[side] = sunset_art_peak_lit(art->meter, side, art->now_ms);
            dirty_add(&dirty, row_change(&art->scene, before, &now, side), art->scene.stage);
        }
    } else {
        for (int band = 0; band < AUDIO_VISUAL_BANDS; band++) {
            collect_band(&dirty, art, before, band);
        }
    }
    dirty_flush(art, &dirty);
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
        meter_ballistics_needles(state, levels, elapsed, screen->now_ms);
    } else {
        meter_ballistics_bars(state, levels, elapsed, screen->now_ms);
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
    if (settings_now_playing_uses_scope(state->style)) {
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
    bool scope = settings_now_playing_uses_scope(style);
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
    bool scope = settings_now_playing_uses_scope(style);
    bool still = scope ? scope_now_playing_settled() : settled(state);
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
    Rect mask = scope && theme_is_portrait(screen->config.theme) ? scope_now_playing_face(screen)
                                                                 : now_playing_stage_art(screen);
    bool changed = frame_diff_set_mask(diff, mask);
    if (ready) {
        draw_when_fed(screen, interval);
    }
    return changed;
}
