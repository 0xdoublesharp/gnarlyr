#include <string.h>

#include "check.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "hal/display.h"
#include "screen_snapshot.h"
#include "screens/meter_now_playing.h"
#include "screens/playing_work.h"
#include "screens/scope_now_playing.h"
#include "screens/scope_trace.h"
#include "ui/toast.h"

enum {
    RING_FRAMES = 8192,
    LOUD = 20000,
    QUIET = 1000,
    FACE_WIDTH = 120,
    FACE_HEIGHT = 90
};

static Theme theme;
static Settings settings;
static NowPlayingScreen screen;
static Toast toast;
static Color pixels[480 * 480];
static uint32_t ring[RING_FRAMES * 2];
static const Rect FACE = {0, 0, FACE_WIDTH, FACE_HEIGHT};

static void fill_ring(int32_t left, int32_t right)
{
    for (int frame = 0; frame < RING_FRAMES; frame++) {
        ring[frame * 2] = (uint32_t)left << 16;
        ring[frame * 2 + 1] = (uint32_t)right << 16;
    }
}

static int32_t triangle(int frame, int period)
{
    int phase = frame % period;
    int distance = phase < period / 2 ? phase : period - phase;
    return (int32_t)(4 * LOUD * distance / period - LOUD);
}

static void synthesize(int tick)
{
    for (int frame = 0; frame < RING_FRAMES; frame++) {
        ring[frame * 2] = (uint32_t)triangle(frame + tick * 37, 97) << 16;
        ring[frame * 2 + 1] = (uint32_t)triangle(frame + tick * 11, 61) << 16;
    }
}

static AudioVisualBuffer buffer_at(uint32_t first, uint32_t count, uint32_t rate)
{
    return (AudioVisualBuffer){ring, RING_FRAMES, first, count, rate};
}

static Canvas start(int orientation, int size, int appearance)
{
    fake_hal_reset();
    hal_display_set_rotation((HalDisplayRotation)orientation);
    meter_now_playing_reset();
    theme = BOARD_THEME;
    default_theme_set_appearance(&theme, (AppearanceTheme)appearance);
    default_theme_set_text_size(&theme, (TextSize)size);
    default_theme_set_orientation(&theme, (Orientation)orientation);
    settings = settings_defaults();
    settings_set_now_playing_style(&settings, NOW_PLAYING_SCOPE);
    toast = (Toast){0};
    now_playing_screen_init(
        &screen, (NowPlayingConfig){.theme = &theme, .settings = &settings, .toast = &toast});
    screen.status =
        (PlayerStatus){.has_track = true, .state = PLAYER_PLAYING, .duration_ms = 60000};
    synthesize(0);
    fake_hal_set_visual_buffer(buffer_at(0, RING_FRAMES, 44100));
    return canvas_make(pixels,
                       (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
}

static void draw_fresh(Canvas *canvas)
{
    canvas_clear(canvas, theme.colors.background);
    scope_now_playing_draw(&screen, canvas);
}

static void animate_frames(int frames)
{
    FrameDiff diff = {0};
    for (int frame = 0; frame < frames; frame++) {
        screen.now_ms += SCOPE_FRAME_MS;
        synthesize((int)(screen.now_ms / SCOPE_FRAME_MS));
        meter_now_playing_animate(&screen, &diff, true);
    }
}

static int mismatches(Canvas *canvas, Rect area)
{
    draw_fresh(canvas);
    int count = 0;
    for (int y = area.y; y < area.y + area.height; y++) {
        for (int x = area.x; x < area.x + area.width; x++) {
            count += fake_hal_pixel(x, y) != canvas_pixel_at(canvas, x, y) ? 1 : 0;
        }
    }
    return count;
}

static Color phosphor_of(void)
{
    bool tinted =
        theme.appearance == APPEARANCE_NEON_NOIR || theme.appearance == APPEARANCE_SUNSET ||
        theme.appearance == APPEARANCE_INSTRUMENT || theme.appearance == APPEARANCE_SLEEVE;
    return tinted ? theme.colors.accent : COLOR_RGB(96, 255, 136);
}

static ScopeTrails captured(uint32_t first, uint32_t count, uint32_t rate)
{
    ScopeTrails trails = {0};
    scope_trace_capture(&trails, FACE, buffer_at(first, count, rate));
    return trails;
}

static Point point_of(const ScopeTrails *trails, int index)
{
    const uint8_t *point = trails->points[trails->head][index];
    return (Point){point[0], point[1]};
}

static void silence_sits_in_the_middle_and_full_scale_stays_inside_the_tube(void)
{
    fill_ring(0, 0);
    ScopeTrails trails = captured(0, RING_FRAMES, 44100);
    CHECK_EQUAL(FACE_WIDTH / 2, point_of(&trails, 0).x);
    CHECK_EQUAL(FACE_HEIGHT / 2, point_of(&trails, SCOPE_POINTS - 1).y);
    for (int32_t level = -32768; level <= 32767; level += 4096) {
        fill_ring(level < 0 ? -32768 : 32767, level);
        trails = captured(0, RING_FRAMES, 44100);
        Point at = point_of(&trails, 0);
        CHECK(at.x > 0 && at.x < FACE_WIDTH - 1);
        CHECK(at.y > 0 && at.y < FACE_HEIGHT - 1);
    }
}

static void left_runs_across_and_right_runs_up(void)
{
    fill_ring(LOUD, 0);
    ScopeTrails trails = captured(0, RING_FRAMES, 44100);
    CHECK(point_of(&trails, 0).x > FACE_WIDTH / 2 + 26);
    CHECK_EQUAL(FACE_HEIGHT / 2, point_of(&trails, 0).y);
    fill_ring(0, LOUD);
    trails = captured(0, RING_FRAMES, 44100);
    CHECK_EQUAL(FACE_WIDTH / 2, point_of(&trails, 0).x);
    CHECK(point_of(&trails, 0).y < FACE_HEIGHT / 2 - 20);
}

static int reach_after(ScopeTrails *trails, int32_t level)
{
    fill_ring(level, 0);
    scope_trace_capture(trails, FACE, buffer_at(0, RING_FRAMES, 44100));
    return point_of(trails, 0).x - FACE_WIDTH / 2;
}

static void the_gain_rises_at_once_and_settles_back_over_a_few_frames(void)
{
    ScopeTrails trails = {0};
    int loud = reach_after(&trails, LOUD);
    CHECK(loud > 26);
    CHECK(loud < FACE_WIDTH * 3 / 8);
    CHECK(reach_after(&trails, LOUD * 3 / 2) <= loud + 1);
    int quiet = reach_after(&trails, LOUD / 2);
    CHECK(quiet < loud * 2 / 3);
    int settled = quiet;
    for (int frame = 0; frame < 20; frame++) {
        settled = reach_after(&trails, LOUD / 2);
    }
    CHECK(settled > quiet + 4);
    CHECK(settled >= loud - 4);
    CHECK(reach_after(&trails, QUIET) < 8);
}

static void a_left_click_shows_with_the_right_click_from_just_before_it(void)
{
    static const uint32_t RATES[] = {32000, 44100, 48000, 88200, 96000, 176400, 192000};
    for (unsigned index = 0; index < sizeof RATES / sizeof RATES[0]; index++) {
        uint32_t millisecond = RATES[index] / 1000;
        uint32_t lag = RATES[index] * 9 / 10000;
        fill_ring(0, 0);
        for (uint32_t frame = 0; frame < millisecond; frame++) {
            ring[(lag + frame) * 2] = (uint32_t)LOUD << 16;
            ring[frame * 2 + 1] = (uint32_t)LOUD << 16;
        }
        ScopeTrails trails = captured(0, RING_FRAMES, RATES[index]);
        CHECK(point_of(&trails, 0).x > FACE_WIDTH / 2 + 20);
        CHECK(point_of(&trails, 0).y < FACE_HEIGHT / 2 - 10);
    }
}

static void the_trace_starts_at_the_frame_being_played_and_wraps_the_ring(void)
{
    fill_ring(0, 0);
    uint32_t first = RING_FRAMES - 3;
    for (uint32_t frame = 0; frame < 5; frame++) {
        ring[(first + frame) % RING_FRAMES * 2 + 1] = (uint32_t)LOUD << 16;
    }
    ScopeTrails trails = captured(first, RING_FRAMES, 44100);
    CHECK_EQUAL(SCOPE_POINTS, trails.counts[trails.head]);
    CHECK(point_of(&trails, 0).y < FACE_HEIGHT / 2 - 20);
    CHECK_EQUAL(FACE_HEIGHT / 2, point_of(&trails, 1).y);
}

static void every_rate_spans_about_the_same_time(void)
{
    static const uint32_t RATES[] = {32000, 44100, 48000, 88200, 96000, 176400, 192000};
    fill_ring(LOUD, LOUD);
    for (unsigned index = 0; index < sizeof RATES / sizeof RATES[0]; index++) {
        ScopeTrails full = captured(0, RING_FRAMES, RATES[index]);
        CHECK_EQUAL(SCOPE_POINTS, full.counts[full.head]);
        ScopeTrails trails = captured(0, RATES[index] * 15 / 1000, RATES[index]);
        CHECK(trails.counts[trails.head] >= SCOPE_POINTS * 2 / 5);
        CHECK(trails.counts[trails.head] <= SCOPE_POINTS * 3 / 5);
    }
}

static void an_empty_tap_fades_the_trails_until_the_scope_settles(void)
{
    start(0, TEXT_SIZE_MEDIUM, APPEARANCE_GRAPHITE);
    ScopeTrails *trails = &playing_work_styles()->neon.scope;
    *trails = (ScopeTrails){0};
    CHECK(scope_now_playing_settled());
    scope_trace_capture(trails, FACE, buffer_at(0, RING_FRAMES, 44100));
    for (int step = 0; step < SCOPE_TRAILS - 1; step++) {
        scope_trace_capture(trails, FACE, (AudioVisualBuffer){0});
        CHECK(!scope_now_playing_settled());
    }
    scope_trace_capture(trails, FACE, (AudioVisualBuffer){0});
    CHECK(scope_now_playing_settled());
}

static void stereo_traces_keep_the_channels_in_separate_lanes(void)
{
    ScopeTrails trails = {0};
    fill_ring(LOUD, -LOUD);
    scope_trace_stereo(&trails, FACE, buffer_at(RING_FRAMES - 2, RING_FRAMES, 44100));
    int split = trails.counts[trails.head] / 2;
    CHECK_EQUAL(SCOPE_POINTS / 2, split);
    for (int i = 0; i < split; i++) {
        Point left = point_of(&trails, i);
        Point right = point_of(&trails, i + split);
        CHECK_EQUAL(left.x, right.x);
        CHECK(left.y > 0 && left.y < FACE_HEIGHT / 4);
        CHECK(right.y > 3 * FACE_HEIGHT / 4 && right.y < FACE_HEIGHT);
    }
    CHECK(point_of(&trails, 0).x < point_of(&trails, split - 1).x);
    scope_trace_stereo(&trails, FACE, buffer_at(0, 5, 44100));
    CHECK_EQUAL(0, trails.counts[trails.head]);
}

static void check_tube_fits(void)
{
    NowPlayingFrame layout = now_playing_screen_frame(&screen, true);
    Rect face = scope_now_playing_face(&screen);
    if (theme_is_portrait(&theme)) {
        CHECK_EQUAL(0, face.x);
        CHECK_EQUAL(theme.metrics.screen_width, face.width);
    } else {
        CHECK(face.x - layout.art.x >= 4);
        CHECK(layout.art.x + layout.art.width - face.x - face.width >= 4);
    }
    CHECK(face.y - layout.art.y >= 4);
    CHECK(layout.art.y + layout.art.height - face.y - face.height >= 4);
    CHECK(face.height >= 64 && face.height < 256);
    CHECK(face.width >= face.height && face.width < 256);
    CHECK(rect_is_empty(rect_intersection(face, layout.column)));
}

static void the_tube_fits_its_stage_beside_the_track_text_in_every_layout(void)
{
    for (int appearance = 0; appearance < APPEARANCE_THEME_COUNT; appearance++) {
        for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
            for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
                Canvas canvas = start(orientation, size, appearance);
                check_tube_fits();
                screen.now_ms = 1000;
                animate_frames(3);
                draw_fresh(&canvas);
                screen_snapshot_write(
                    &canvas, "scope",
                    (appearance * ORIENTATION_COUNT + orientation) * TEXT_SIZE_COUNT + size);
            }
        }
    }
}

static void both_scopes_draw_and_animate_across_the_entire_portrait_width(void)
{
    static const NowPlayingStyle styles[] = {NOW_PLAYING_SCOPE, NOW_PLAYING_STEREO_WAVE};
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        if (!orientation_is_portrait((Orientation)orientation)) {
            continue;
        }
        for (size_t i = 0; i < sizeof styles / sizeof styles[0]; i++) {
            Canvas canvas = start(orientation, TEXT_SIZE_LARGE, APPEARANCE_GRAPHITE);
            settings_set_now_playing_style(&settings, styles[i]);
            FrameDiff diff = {0};
            screen.now_ms = 1000;
            CHECK(meter_now_playing_animate(&screen, &diff, true));
            CHECK_EQUAL(0, diff.masked.x);
            CHECK_EQUAL(canvas.bounds.width, diff.masked.width);
            Rect face = scope_now_playing_face(&screen);
            CHECK_EQUAL(0, mismatches(&canvas, face));
            int y = face.y + face.height / 2;
            CHECK(fake_hal_pixel(0, y) != theme.colors.background);
            CHECK_EQUAL(fake_hal_pixel(0, y), fake_hal_pixel(canvas.bounds.width - 1, y));
        }
    }
}

static void the_bezel_is_rounded_and_stands_apart_from_the_screen(void)
{
    for (int appearance = 0; appearance < APPEARANCE_THEME_COUNT; appearance++) {
        Canvas canvas = start(0, TEXT_SIZE_MEDIUM, appearance);
        draw_fresh(&canvas);
        Rect face = scope_now_playing_face(&screen);
        int rim = BOARD_COMPACT_DISPLAY ? 4 : 6;
        int left = face.x - rim;
        int top = face.y - rim;
        CHECK_EQUAL(theme.colors.background, canvas_pixel_at(&canvas, left + 1, top + 1));
        Color bezel = canvas_pixel_at(&canvas, face.x + face.width / 2, top + 2);
        CHECK(bezel != theme.colors.background);
        CHECK(bezel !=
              canvas_pixel_at(&canvas, face.x + face.width / 16, face.y + face.height / 12));
        CHECK_EQUAL(bezel, canvas_pixel_at(&canvas, face.x + 1, face.y + 1));
    }
}

static void classic_looks_glow_green_and_tinted_looks_glow_in_their_accent(void)
{
    for (int appearance = 0; appearance < APPEARANCE_THEME_COUNT; appearance++) {
        Canvas canvas = start(0, TEXT_SIZE_MEDIUM, appearance);
        draw_fresh(&canvas);
        Rect face = scope_now_playing_face(&screen);
        Color glass = canvas_pixel_at(&canvas, face.x + face.width / 16, face.y + face.height / 12);
        Color axis = canvas_pixel_at(&canvas, face.x + face.width / 2, face.y + 1);
        Color core = color_between(phosphor_of(), COLOR_RGB(255, 255, 255), 1, 2);
        CHECK(color_luma(glass) < 40);
        CHECK(color_luma(axis) > color_luma(glass));
        CHECK(color_luma(core) - color_luma(glass) >= 100);
        Color teal = color_between(phosphor_of(), COLOR_RGB(0, 120, 255), 1, 2);
        CHECK_EQUAL(color_blend(0, teal, 3), glass);
        CHECK((glass & 31) * 2 >= (glass >> 11));
    }
    start(0, TEXT_SIZE_MEDIUM, APPEARANCE_GRAPHITE);
    Color green = phosphor_of();
    CHECK((green >> 5 & 63) * 31 > (green >> 11) * 63 * 2);
}

static void the_chosen_trace_is_independent_of_the_theme(void)
{
    for (int appearance = 0; appearance < APPEARANCE_THEME_COUNT; appearance++) {
        start(0, TEXT_SIZE_MEDIUM, appearance);
        Rect face = scope_now_playing_face(&screen);
        ScopeTrails *trails = &playing_work_styles()->neon.scope;
        settings_set_now_playing_style(&settings, NOW_PLAYING_STEREO_WAVE);
        animate_frames(1);
        int split = trails->counts[trails->head] / 2;
        CHECK_EQUAL(SCOPE_POINTS / 2, split);
        CHECK(point_of(trails, 0).y < face.height / 2);
        CHECK(point_of(trails, split).y >= face.height / 2);
        CHECK_EQUAL(point_of(trails, 0).x, point_of(trails, split).x);
        settings_set_now_playing_style(&settings, NOW_PLAYING_SCOPE);
        animate_frames(1);
        CHECK(point_of(trails, 0).x != point_of(trails, split).x);
    }
}

static void check_animation(int orientation, int appearance, NowPlayingStyle style)
{
    Canvas canvas = start(orientation, TEXT_SIZE_LARGE, appearance);
    settings_set_now_playing_style(&settings, style);
    Rect face = scope_now_playing_face(&screen);
    screen.now_ms = 1000;
    draw_fresh(&canvas);
    hal_display_write(0, 0, canvas.bounds.width, canvas.bounds.height, pixels);
    animate_frames(5);
    CHECK_EQUAL(0, mismatches(&canvas, canvas.bounds));
    screen.status.state = PLAYER_PAUSED;
    animate_frames(SCOPE_TRAILS);
    CHECK(scope_now_playing_settled());
    CHECK_EQUAL(0, mismatches(&canvas, face));
    int presents = fake_hal_present_count();
    animate_frames(20);
    CHECK_EQUAL(presents, fake_hal_present_count());
}

static void animated_frames_match_a_full_redraw_and_stop_once_paused(void)
{
    for (int appearance = 0; appearance < APPEARANCE_THEME_COUNT; appearance++) {
        for (int orientation = 0; orientation < 2; orientation++) {
            check_animation(orientation, appearance, NOW_PLAYING_SCOPE);
            check_animation(orientation, appearance, NOW_PLAYING_STEREO_WAVE);
        }
    }
}

static void each_frame_reads_the_tap_once_and_a_hidden_scope_never_reads(void)
{
    start(0, TEXT_SIZE_MEDIUM, APPEARANCE_NEON_NOIR);
    FrameDiff diff = {0};
    screen.now_ms = 1000;
    int reads = fake_hal_visual_reads();
    int presents = fake_hal_present_count();
    for (int tick = 0; tick < 20; tick++) {
        screen.now_ms += SCOPE_FRAME_MS;
        meter_now_playing_animate(&screen, &diff, false);
    }
    CHECK_EQUAL(reads, fake_hal_visual_reads());
    CHECK_EQUAL(presents, fake_hal_present_count());
    for (int tick = 0; tick < 40; tick++) {
        screen.now_ms += SCOPE_FRAME_MS / 2;
        meter_now_playing_animate(&screen, &diff, true);
    }
    CHECK(fake_hal_visual_reads() - reads >= 19 && fake_hal_visual_reads() - reads <= 21);
}

static int check_toast_kept(int orientation, int size)
{
    static const Color MARK = COLOR_RGB(255, 0, 255);
    static Color marks[480 * 480];
    start(orientation, size, APPEARANCE_SUNSET);
    toast_show(&toast, "A long message that wraps over several lines and reaches up into the tube",
               0);
    Rect area = toast_area(&toast, &theme);
    for (int pixel = 0; pixel < area.width * area.height; pixel++) {
        marks[pixel] = MARK;
    }
    hal_display_write(area.x, area.y, area.width, area.height, marks);
    screen.now_ms = 1000;
    animate_frames(6);
    for (int y = area.y; y < area.y + area.height; y++) {
        for (int x = area.x; x < area.x + area.width; x++) {
            CHECK_EQUAL(MARK, fake_hal_pixel(x, y));
        }
    }
    return rect_is_empty(rect_intersection(area, scope_now_playing_face(&screen))) ? 0 : 1;
}

static void a_toast_over_the_tube_keeps_its_pixels(void)
{
    int covered = 0;
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            covered += check_toast_kept(orientation, size);
        }
    }
    CHECK(covered > 0 || BOARD_OPEN_REEL);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(silence_sits_in_the_middle_and_full_scale_stays_inside_the_tube),
        TEST_CASE(left_runs_across_and_right_runs_up),
        TEST_CASE(the_gain_rises_at_once_and_settles_back_over_a_few_frames),
        TEST_CASE(a_left_click_shows_with_the_right_click_from_just_before_it),
        TEST_CASE(the_trace_starts_at_the_frame_being_played_and_wraps_the_ring),
        TEST_CASE(every_rate_spans_about_the_same_time),
        TEST_CASE(stereo_traces_keep_the_channels_in_separate_lanes),
        TEST_CASE(an_empty_tap_fades_the_trails_until_the_scope_settles),
        TEST_CASE(the_tube_fits_its_stage_beside_the_track_text_in_every_layout),
        TEST_CASE(both_scopes_draw_and_animate_across_the_entire_portrait_width),
        TEST_CASE(the_bezel_is_rounded_and_stands_apart_from_the_screen),
        TEST_CASE(classic_looks_glow_green_and_tinted_looks_glow_in_their_accent),
        TEST_CASE(the_chosen_trace_is_independent_of_the_theme),
        TEST_CASE(animated_frames_match_a_full_redraw_and_stop_once_paused),
        TEST_CASE(each_frame_reads_the_tap_once_and_a_hidden_scope_never_reads),
        TEST_CASE(a_toast_over_the_tube_keeps_its_pixels),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
