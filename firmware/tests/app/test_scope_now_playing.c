#include <string.h>

#include "check.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "hal/display.h"
#include "screen_snapshot.h"
#include "screens/meter_now_playing.h"
#include "screens/playing_work.h"
#include "screens/scope_now_playing.h"
#include "ui/toast.h"

enum {
    RING_FRAMES = 4096,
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
    bool tinted = theme.appearance == APPEARANCE_NEON_NOIR || theme.appearance == APPEARANCE_SUNSET;
    return tinted ? theme.colors.accent : COLOR_RGB(96, 255, 136);
}

static void silence_sits_in_the_middle_and_full_scale_reaches_the_edges(void)
{
    AudioVisualBuffer buffer = buffer_at(0, RING_FRAMES, 44100);
    fill_ring(0, 0);
    Point middle = scope_now_playing_point(&buffer, 0, FACE);
    CHECK_EQUAL(FACE_WIDTH / 2, middle.x);
    CHECK_EQUAL(FACE_HEIGHT / 2, middle.y);
    fill_ring(32767, 32767);
    Point corner = scope_now_playing_point(&buffer, 0, FACE);
    CHECK(corner.x >= FACE_WIDTH - 6 && corner.x < FACE_WIDTH);
    CHECK(corner.y >= 0 && corner.y <= 5);
    fill_ring(-32768, -32768);
    corner = scope_now_playing_point(&buffer, 0, FACE);
    CHECK(corner.x >= 0 && corner.x <= 5);
    CHECK(corner.y >= FACE_HEIGHT - 6 && corner.y < FACE_HEIGHT);
}

static void left_runs_across_and_right_runs_up(void)
{
    AudioVisualBuffer buffer = buffer_at(0, RING_FRAMES, 44100);
    fill_ring(LOUD, 0);
    Point left = scope_now_playing_point(&buffer, 0, FACE);
    CHECK(left.x > FACE_WIDTH / 2 + 20);
    CHECK_EQUAL(FACE_HEIGHT / 2, left.y);
    fill_ring(0, LOUD);
    Point right = scope_now_playing_point(&buffer, 0, FACE);
    CHECK_EQUAL(FACE_WIDTH / 2, right.x);
    CHECK(right.y < FACE_HEIGHT / 2 - 15);
}

static void quiet_music_is_lifted_and_loud_music_never_leaves_the_tube(void)
{
    AudioVisualBuffer buffer = buffer_at(0, RING_FRAMES, 44100);
    fill_ring(QUIET, 0);
    int quiet = scope_now_playing_point(&buffer, 0, FACE).x - FACE_WIDTH / 2;
    int linear = QUIET * (FACE_WIDTH / 2) / 32768;
    CHECK(quiet >= linear * 5 / 2);
    int previous = 0;
    for (int32_t level = 0; level <= 32767; level += 4096) {
        fill_ring(level, -level);
        Point at = scope_now_playing_point(&buffer, 0, FACE);
        CHECK(at.x - FACE_WIDTH / 2 >= previous);
        CHECK(at.x < FACE_WIDTH && at.y < FACE_HEIGHT);
        previous = at.x - FACE_WIDTH / 2;
    }
}

static void the_trace_starts_at_the_frame_being_played_and_wraps_the_ring(void)
{
    fill_ring(0, 0);
    uint32_t first = RING_FRAMES - 3;
    for (uint32_t frame = 0; frame < 5; frame++) {
        ring[(first + frame) % RING_FRAMES * 2] = (uint32_t)LOUD << 16;
    }
    ScopeTrails trails = {0};
    scope_now_playing_capture(&trails, FACE, buffer_at(first, RING_FRAMES, 44100));
    CHECK_EQUAL(SCOPE_POINTS, trails.counts[trails.head]);
    CHECK(trails.points[trails.head][0][0] > FACE_WIDTH / 2 + 20);
    CHECK_EQUAL(FACE_WIDTH / 2, trails.points[trails.head][1][0]);
}

static void every_rate_spans_about_the_same_time(void)
{
    static const uint32_t RATES[] = {32000, 44100, 48000, 88200, 96000, 176400, 192000};
    fill_ring(LOUD, LOUD);
    for (unsigned index = 0; index < sizeof RATES / sizeof RATES[0]; index++) {
        ScopeTrails trails = {0};
        uint32_t six_ms = RATES[index] * 6 / 1000;
        scope_now_playing_capture(&trails, FACE, buffer_at(0, six_ms, RATES[index]));
        CHECK(trails.counts[trails.head] >= SCOPE_POINTS * 3 / 8);
        CHECK(trails.counts[trails.head] <= SCOPE_POINTS * 5 / 8);
    }
}

static void an_empty_tap_fades_the_trails_until_the_scope_settles(void)
{
    start(0, TEXT_SIZE_MEDIUM, APPEARANCE_GRAPHITE);
    ScopeTrails *trails = &playing_work_styles()->neon.scope;
    *trails = (ScopeTrails){0};
    CHECK(scope_now_playing_settled());
    scope_now_playing_capture(trails, FACE, buffer_at(0, RING_FRAMES, 44100));
    for (int step = 0; step < SCOPE_TRAILS - 1; step++) {
        scope_now_playing_capture(trails, FACE, (AudioVisualBuffer){0});
        CHECK(!scope_now_playing_settled());
    }
    scope_now_playing_capture(trails, FACE, (AudioVisualBuffer){0});
    CHECK(scope_now_playing_settled());
}

static void check_tube_fits(void)
{
    MeterNowPlayingLayout layout = meter_now_playing_layout(&theme);
    Rect face = scope_now_playing_face(&theme);
    CHECK(face.x - layout.stage.x >= 4 && face.y - layout.stage.y >= 4);
    CHECK(layout.stage.x + layout.stage.width - face.x - face.width >= 4);
    CHECK(layout.stage.y + layout.stage.height - face.y - face.height >= 4);
    CHECK(face.height >= 64 && face.height < 256);
    CHECK(face.width >= face.height && face.width < 256);
    CHECK(rect_is_empty(rect_intersection(face, layout.text)));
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

static void the_bezel_is_rounded_and_stands_apart_from_the_screen(void)
{
    for (int appearance = 0; appearance < APPEARANCE_THEME_COUNT; appearance++) {
        Canvas canvas = start(0, TEXT_SIZE_MEDIUM, appearance);
        draw_fresh(&canvas);
        Rect face = scope_now_playing_face(&theme);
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
        Rect face = scope_now_playing_face(&theme);
        Color glass = canvas_pixel_at(&canvas, face.x + face.width / 16, face.y + face.height / 12);
        Color axis = canvas_pixel_at(&canvas, face.x + face.width / 2, face.y + 1);
        Color core = color_between(phosphor_of(), COLOR_RGB(255, 255, 255), 1, 2);
        CHECK(color_luma(glass) < 40);
        CHECK(color_luma(axis) > color_luma(glass));
        CHECK(color_luma(core) - color_luma(glass) >= 100);
        CHECK_EQUAL(color_blend(0, phosphor_of(), 1), glass);
    }
    start(0, TEXT_SIZE_MEDIUM, APPEARANCE_GRAPHITE);
    Color green = phosphor_of();
    CHECK((green >> 5 & 63) * 31 > (green >> 11) * 63 * 2);
}

static void animated_frames_match_a_full_redraw_and_stop_once_paused(void)
{
    for (int appearance = 0; appearance < APPEARANCE_THEME_COUNT; appearance++) {
        for (int orientation = 0; orientation < 2; orientation++) {
            Canvas canvas = start(orientation, TEXT_SIZE_LARGE, appearance);
            Rect face = scope_now_playing_face(&theme);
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
    return rect_is_empty(rect_intersection(area, scope_now_playing_face(&theme))) ? 0 : 1;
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
        TEST_CASE(silence_sits_in_the_middle_and_full_scale_reaches_the_edges),
        TEST_CASE(left_runs_across_and_right_runs_up),
        TEST_CASE(quiet_music_is_lifted_and_loud_music_never_leaves_the_tube),
        TEST_CASE(the_trace_starts_at_the_frame_being_played_and_wraps_the_ring),
        TEST_CASE(every_rate_spans_about_the_same_time),
        TEST_CASE(an_empty_tap_fades_the_trails_until_the_scope_settles),
        TEST_CASE(the_tube_fits_its_stage_beside_the_track_text_in_every_layout),
        TEST_CASE(the_bezel_is_rounded_and_stands_apart_from_the_screen),
        TEST_CASE(classic_looks_glow_green_and_tinted_looks_glow_in_their_accent),
        TEST_CASE(animated_frames_match_a_full_redraw_and_stop_once_paused),
        TEST_CASE(each_frame_reads_the_tap_once_and_a_hidden_scope_never_reads),
        TEST_CASE(a_toast_over_the_tube_keeps_its_pixels),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
