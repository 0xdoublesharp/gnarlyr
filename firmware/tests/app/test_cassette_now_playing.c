#include <string.h>

#include "check.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "hal/display.h"
#include "screen_snapshot.h"
#include "screens/cassette_now_playing.h"
#include "text_spy.h"
#include "ui/marquee.h"

static void tape_area_moves_between_empty_and_full_without_overflow(void)
{
    CHECK_EQUAL(8, cassette_now_playing_radius(0, 100, 24));
    CHECK_EQUAL(24, cassette_now_playing_radius(100, 100, 24));
    CHECK_EQUAL(24, cassette_now_playing_radius(UINT32_MAX, 100, 24));
    CHECK_EQUAL(8, cassette_now_playing_radius(10, 0, 24));
    int previous = 8;
    for (uint32_t position = 0; position <= 100; position++) {
        int radius = cassette_now_playing_radius(position, 100, 24);
        CHECK(radius >= previous && radius <= 24);
        previous = radius;
    }
    CHECK_EQUAL(cassette_now_playing_radius(50, 100, 24),
                cassette_now_playing_radius(UINT32_MAX / 2, UINT32_MAX, 24));
}

static void check_mini_layout(CassetteNowPlayingLayout layout, NowPlayingFrame frame)
{
    CHECK(layout.body.width > 100);
    CHECK(layout.window.x >= layout.body.x);
    CHECK(layout.window.y >= layout.body.y);
    CHECK(layout.window.x + layout.window.width <= layout.body.x + layout.body.width);
    CHECK(layout.window.y + layout.window.height <= layout.body.y + layout.body.height);
    CHECK(layout.body.y + layout.body.height <= frame.progress.y);
    if (!rect_is_empty(layout.label)) {
        Rect text = cassette_landscape_metadata(layout.body);
        CHECK(text.width > 100);
        CHECK(text.y >= layout.body.y);
        CHECK(text.y + text.height <= layout.body.y + layout.body.height);
        CHECK(rect_is_empty(rect_intersection(text, layout.window)));
        CHECK(rect_is_empty(rect_intersection(text, layout.label)));
    }
}

static void labels_and_reels_fit_all_sizes_and_orientations(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = BOARD_THEME;
            default_theme_set_text_size(&theme, (TextSize)size);
            default_theme_set_orientation(&theme, (Orientation)orientation);
            CassetteNowPlayingLayout layout = cassette_now_playing_layout(&theme);
            NowPlayingFrame frame = now_playing_frame(&theme, true);
            CHECK(rect_is_empty(rect_intersection(layout.reels[0], layout.reels[1])));
            if (BOARD_COMPACT_DISPLAY) {
                if (BOARD_OPEN_REEL || orientation_is_portrait((Orientation)orientation)) {
                    CHECK(layout.body.y >= theme.metrics.header_height);
                    if (!BOARD_OPEN_REEL) {
                        CHECK(layout.reels[0].width >= 50);
                        CHECK_EQUAL(2 * layout.body.x + layout.body.width,
                                    2 * layout.window.x + layout.window.width);
                    }
                } else {
                    CHECK(layout.body.y < theme.metrics.header_height);
                    CHECK(layout.reels[0].width >= 40);
                    CHECK(layout.label.y + layout.label.height < layout.window.y);
                }
                check_mini_layout(layout, frame);
                if (BOARD_OPEN_REEL) {
                    CHECK(rect_is_empty(layout.label));
                    CHECK(layout.reels[0].width >= 70);
                    CHECK_EQUAL(layout.body.x * 2 + layout.body.width,
                                layout.window.x * 2 + layout.window.width);
                    CHECK(layout.window.y + layout.window.height + 12 <=
                          layout.body.y + layout.body.height);
                    CHECK(rect_is_empty(
                        rect_intersection(layout.body, open_reel_frame(&theme, frame).column)));
                }
                continue;
            }
            CHECK(layout.body.width > 160);
            if (!orientation_is_portrait((Orientation)orientation)) {
                Rect metadata = cassette_landscape_metadata(layout.body);
                CHECK(rect_is_empty(rect_intersection(metadata, layout.window)));
                CHECK(rect_is_empty(rect_intersection(metadata, layout.label)));
                CHECK_EQUAL(theme.metrics.screen_width - theme.metrics.padding, layout.body.width);
                CHECK(layout.body.y < theme.metrics.header_height);
            } else {
                CHECK_EQUAL(frame.art.width, layout.body.width);
                CHECK(layout.body.y >= theme.metrics.header_height);
                CHECK(rect_is_empty(rect_intersection(layout.body, frame.column)));
            }
            CHECK(layout.window.y + layout.window.height <=
                  layout.body.y + layout.body.height - 18);
            CHECK_EQUAL(56, layout.reels[0].width);
            CHECK(layout.body.y + layout.body.height < frame.progress.y);
        }
    }
}

static Color pixels[480 * 480];
static Color before[480 * 480];
static NowPlayingScreen screen;
static Theme theme;
static Settings settings;

static bool claim_label_art(const Theme *active, Canvas *canvas, int slot, Rect area)
{
    (void)active;
    (void)area;
    return slot == THEME_ART_CASSETTE_LABEL && rect_is_empty(canvas->clip);
}

static Canvas start_view(int orientation, int size)
{
    fake_hal_reset();
    theme = BOARD_THEME;
    default_theme_set_text_size(&theme, (TextSize)size);
    default_theme_set_orientation(&theme, (Orientation)orientation);
    theme.draw_art = BOARD_OPEN_REEL ? NULL : claim_label_art;
    settings = settings_defaults();
    settings_set_now_playing_style(&settings, NOW_PLAYING_CASSETTE);
    now_playing_screen_init(&screen,
                            (NowPlayingConfig){.theme = &theme,
                                               .settings = &settings,
                                               .cassette_draw = cassette_now_playing_draw});
    screen.now_ms = 0;
    screen.status =
        (PlayerStatus){.has_track = true, .state = PLAYER_PLAYING, .duration_ms = 20000};
    strcpy(screen.title, "Night Transmission / Midnight on the endless violet horizon");
    strcpy(screen.artist, "The Midnight Transmission Orchestra / live in the clouds");
    strcpy(screen.album, "Parallel Dreams / the complete extended cassette collection");
    return canvas_make(pixels,
                       (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
}

static bool inside(Rect area, int x, int y)
{
    return x >= area.x && x < area.x + area.width && y >= area.y && y < area.y + area.height;
}

static Rect label_art;
static bool art_fails;

static bool draw_label_art(const Theme *active, Canvas *canvas, int slot, Rect area)
{
    CHECK_EQUAL(THEME_ART_CASSETTE_LABEL, slot);
    if (rect_is_empty(canvas->clip)) {
        return true;
    }
    label_art = area;
    canvas_fill_rect(canvas, area, active->colors.danger);
    return !art_fails;
}

static void pack_label_art_fits_and_a_failed_draw_restores_the_plain_label(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Canvas canvas = start_view(orientation, size);
            CHECK_EQUAL(!BOARD_OPEN_REEL && !orientation_is_portrait((Orientation)orientation),
                        screen.screen.full_screen);
            canvas_clear(&canvas, theme.colors.background);
            cassette_now_playing_draw(&screen, &canvas);
            memcpy(before, pixels, sizeof pixels);
            theme.draw_art = draw_label_art;
            label_art = (Rect){0};
            art_fails = false;
            canvas_clear(&canvas, theme.colors.background);
            cassette_now_playing_draw(&screen, &canvas);
            CassetteNowPlayingLayout layout = cassette_now_playing_layout(&theme);
            if (BOARD_OPEN_REEL ||
                (BOARD_COMPACT_DISPLAY && orientation_is_portrait((Orientation)orientation))) {
                CHECK(rect_is_empty(label_art));
                CHECK(memcmp(before, pixels, sizeof pixels) == 0);
                continue;
            }
            CHECK_EQUAL(160, label_art.width);
            CHECK_EQUAL(48, label_art.height);
            CHECK(inside(layout.body, label_art.x, label_art.y));
            if (BOARD_COMPACT_DISPLAY) {
                CHECK(inside(layout.body, label_art.x + 159, label_art.y + 47));
                CHECK(rect_is_empty(rect_intersection(label_art, layout.window)));
            } else {
                int expected_x = !orientation_is_portrait((Orientation)orientation)
                                     ? layout.body.x + layout.body.width - 24 - label_art.width
                                     : layout.body.x + (layout.body.width - label_art.width) / 2;
                CHECK_EQUAL(expected_x, label_art.x);
                CHECK(label_art.y + label_art.height <= layout.window.y - 2);
            }
            CHECK_EQUAL(theme.colors.danger,
                        canvas_pixel_at(&canvas, label_art.x + 159, label_art.y + 47));
            for (int y = 0; y < canvas.bounds.height; y++) {
                for (int x = 0; x < canvas.bounds.width; x++) {
                    if (!inside(label_art, x, y)) {
                        CHECK_EQUAL(before[y * canvas.bounds.width + x],
                                    canvas_pixel_at(&canvas, x, y));
                    }
                }
            }
            art_fails = true;
            canvas_clear(&canvas, theme.colors.background);
            cassette_now_playing_draw(&screen, &canvas);
            CHECK(memcmp(before, pixels, sizeof pixels) == 0);
        }
    }
}

static bool draw_cassette_backdrop(const Theme *active, Canvas *canvas, int slot, Rect area)
{
    if (slot != THEME_ART_NOW_PLAYING) {
        return claim_label_art(active, canvas, slot, area);
    }
    canvas_fill_rect(canvas, area, active->colors.success);
    return true;
}

static void the_shell_tints_the_backdrop_and_the_reel_window_stays_opaque(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        Canvas canvas = start_view(orientation, TEXT_SIZE_MEDIUM);
        CassetteNowPlayingLayout layout = cassette_now_playing_layout(&theme);
        Point shell = {layout.body.x + 5, layout.body.y + 40};
        Point window = {layout.window.x + layout.window.width / 2, layout.window.y + 8};
        screen.screen.draw(&screen, &canvas);
        Color plain = canvas_pixel_at(&canvas, shell.x, shell.y);
        Color well = canvas_pixel_at(&canvas, window.x, window.y);
        theme.draw_art = draw_cassette_backdrop;
        screen.screen.draw(&screen, &canvas);
        Color tinted = canvas_pixel_at(&canvas, shell.x, shell.y);
        if (BOARD_OPEN_REEL) {
            CHECK_EQUAL(plain, tinted);
        } else {
            CHECK(tinted != plain && tinted != theme.colors.success);
        }
        CHECK_EQUAL(well, canvas_pixel_at(&canvas, window.x, window.y));
    }
}

static void reel_frames_change_only_the_two_reel_rectangles(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        Canvas canvas = start_view(orientation, TEXT_SIZE_LARGE);
        screen.screen.draw(&screen, &canvas);
        memcpy(before, pixels, sizeof pixels);
        screen.reel_position_ms = 10000;
        screen.screen.draw(&screen, &canvas);
        CHECK(memcmp(before, pixels, sizeof pixels) != 0);
        CassetteNowPlayingLayout layout = cassette_now_playing_layout(&theme);
        for (int y = 0; y < canvas.bounds.height; y++) {
            for (int x = 0; x < canvas.bounds.width; x++) {
                if (!inside(layout.reels[0], x, y) && !inside(layout.reels[1], x, y)) {
                    CHECK_EQUAL(before[y * canvas.bounds.width + x],
                                pixels[y * canvas.bounds.width + x]);
                }
            }
        }
    }
}

static int wound_pixels(Canvas *canvas, Rect reel)
{
    int count = 0;
    for (int y = reel.y; y < reel.y + reel.height; y++) {
        for (int x = reel.x; x < reel.x + reel.width; x++) {
            count += canvas_pixel_at(canvas, x, y) == COLOR_RGB(128, 78, 49);
        }
    }
    return count;
}

static void tape_runs_below_the_hubs_and_the_wound_pack_has_a_rim(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        Canvas canvas = start_view(orientation, TEXT_SIZE_MEDIUM);
        screen.reel_position_ms = 5000;
        screen.screen.draw(&screen, &canvas);
        CassetteNowPlayingLayout layout = cassette_now_playing_layout(&theme);
        Rect left = layout.reels[0];
        Rect right = layout.reels[1];
        int center_y = left.y + left.height / 2;
        int center_x = left.x + left.width / 2;
        int middle = (left.x + left.width + right.x) / 2;
        if (BOARD_OPEN_REEL) {
            int path = left.y + left.height + 9;
            CHECK_EQUAL(COLOR_RGB(201, 145, 93), canvas_pixel_at(&canvas, middle, path));
            CHECK_EQUAL(COLOR_RGB(128, 78, 49), canvas_pixel_at(&canvas, middle, path + 1));
            CHECK_EQUAL(theme.colors.accent, canvas_pixel_at(&canvas, center_x + 4, center_y));
            CHECK(wound_pixels(&canvas, left) > wound_pixels(&canvas, right));
            screen.reel_position_ms = 15000;
            screen.screen.draw(&screen, &canvas);
            CHECK(wound_pixels(&canvas, left) < wound_pixels(&canvas, right));
            continue;
        }
        int path_y = center_y + (BOARD_COMPACT_DISPLAY ? left.width * 24 / 56 : 24);
        int outer = BOARD_COMPACT_DISPLAY
                        ? cassette_now_playing_radius(15000, 20000, left.width / 2 - 3)
                        : 22;
        int inner = BOARD_COMPACT_DISPLAY ? outer - 2 : 18;
        Color tape = canvas_pixel_at(&canvas, middle, path_y);
        Color oxide = canvas_pixel_at(&canvas, middle, path_y - 1);
        Color well = canvas_pixel_at(&canvas, middle, center_y);
        CHECK(tape != well && oxide != well && tape != oxide);
        CHECK_EQUAL(tape, canvas_pixel_at(&canvas, right.x, path_y));
        CHECK_EQUAL(tape, canvas_pixel_at(&canvas, center_x, center_y - outer));
        CHECK_EQUAL(oxide, canvas_pixel_at(&canvas, center_x, center_y - inner));
        screen.reel_position_ms = 15000;
        screen.screen.draw(&screen, &canvas);
        CHECK(oxide != canvas_pixel_at(&canvas, center_x, center_y - inner));
        CHECK_EQUAL(oxide, canvas_pixel_at(&canvas, right.x + right.width / 2, center_y - inner));
    }
}

static void long_labels_scroll_across_every_orientation_and_size(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Canvas canvas = start_view(orientation, size);
            CassetteNowPlayingLayout layout = cassette_now_playing_layout(&theme);
            marquee_watch_start();
            screen.now_ms = 0;
            screen.screen.draw(&screen, &canvas);
            CHECK(marquee_watch_wait_ms() != MARQUEE_STILL);
            Rect band = marquee_watch_band(MARQUEE_BAND_TEXT);
            CHECK(!rect_is_empty(band));
            CHECK(rect_is_empty(rect_intersection(band, layout.window)));
            memcpy(before, pixels, sizeof pixels);
            screen.now_ms = 3000;
            screen.screen.draw(&screen, &canvas);
            CHECK(memcmp(before, pixels, sizeof pixels) != 0);
            theme.marquee.once = true;
            marquee_watch_start();
            screen.now_ms = 120000;
            screen.screen.draw(&screen, &canvas);
            CHECK_EQUAL(MARQUEE_STILL, marquee_watch_wait_ms());
            CHECK(rect_is_empty(marquee_watch_band(MARQUEE_BAND_TEXT)));
            screen_snapshot_write(&canvas, "cassette-now-playing",
                                  orientation * TEXT_SIZE_COUNT + size);
        }
    }
}

static void a_full_frame_leaves_masked_reels_to_the_motion(void)
{
    Canvas canvas = start_view(0, TEXT_SIZE_MEDIUM);
    uint32_t hashes[480];
    FrameDiff diff;
    frame_diff_init(&diff, hashes, 480);
    canvas_clear(&canvas, theme.colors.background);
    cassette_now_playing_draw(&screen, &canvas);
    memcpy(before, pixels, sizeof pixels);
    cassette_now_playing_animate(&screen, &diff, true);
    CHECK(screen.reels_masked);
    canvas_clear(&canvas, theme.colors.background);
    cassette_now_playing_draw(&screen, &canvas);
    CHECK(memcmp(before, pixels, sizeof pixels) != 0);
    screen.status.state = PLAYER_PAUSED;
    cassette_now_playing_animate(&screen, &diff, true);
    CHECK(!screen.reels_masked);
    canvas_clear(&canvas, theme.colors.background);
    cassette_now_playing_draw(&screen, &canvas);
    CHECK(memcmp(before, pixels, sizeof pixels) == 0);
}

static void motion_is_capped_and_stops_when_paused_hidden_or_seeking(void)
{
    start_view(0, TEXT_SIZE_MEDIUM);
    uint32_t hashes[480];
    FrameDiff diff;
    frame_diff_init(&diff, hashes, 480);
    cassette_now_playing_animate(&screen, &diff, false);
    CHECK_EQUAL(0, fake_hal_pixels_written());
    for (uint32_t now = 0; now < 1000; now += 4) {
        screen.now_ms = now;
        screen.status.position_ms = now;
        cassette_now_playing_animate(&screen, &diff, true);
    }
    CassetteNowPlayingLayout layout = cassette_now_playing_layout(&theme);
    long per_frame = 2 * layout.reels[0].width * layout.reels[0].height;
    CHECK_EQUAL(13 * per_frame, fake_hal_pixels_written());
    long written = fake_hal_pixels_written();
    screen.status.state = PLAYER_PAUSED;
    screen.now_ms += 1000;
    cassette_now_playing_animate(&screen, &diff, true);
    CHECK(rect_is_empty(diff.masked));
    screen.status.state = PLAYER_PLAYING;
    cassette_now_playing_animate(&screen, &diff, false);
    CHECK_EQUAL(written, fake_hal_pixels_written());
}

static size_t capture_reel(Rect reel, Color *buffer)
{
    for (int y = 0; y < reel.height; y++) {
        for (int x = 0; x < reel.width; x++) {
            *buffer++ = fake_hal_pixel(reel.x + x, reel.y + y);
        }
    }
    return (size_t)(reel.width * reel.height);
}

static void both_reels_turn_when_the_song_clock_restarts(void)
{
    start_view(0, TEXT_SIZE_MEDIUM);
    uint32_t hashes[480];
    FrameDiff diff;
    frame_diff_init(&diff, hashes, 480);
    cassette_now_playing_animate(&screen, &diff, true);
    CassetteNowPlayingLayout layout = cassette_now_playing_layout(&theme);
    size_t left = capture_reel(layout.reels[0], before);
    size_t right = capture_reel(layout.reels[1], before + left);
    screen.status.track++;
    screen.now_ms = CASSETTE_NOW_PLAYING_FRAME_MS;
    cassette_now_playing_animate(&screen, &diff, true);
    capture_reel(layout.reels[0], pixels);
    CHECK(memcmp(before, pixels, left * sizeof(Color)) != 0);
    capture_reel(layout.reels[1], pixels);
    CHECK(memcmp(before + left, pixels, right * sizeof(Color)) != 0);
}

static void paused_reels_ignore_elapsed_wall_time(void)
{
    Canvas canvas = start_view(0, TEXT_SIZE_LARGE);
    CassetteNowPlayingLayout layout = cassette_now_playing_layout(&theme);
    screen.status.state = PLAYER_PAUSED;
    screen.status.position_ms = 12000;
    screen.screen.draw(&screen, &canvas);
    memcpy(before, pixels, sizeof pixels);
    screen.now_ms = 95000;
    screen.screen.draw(&screen, &canvas);
    for (int y = layout.window.y; y < layout.window.y + layout.window.height; y++) {
        for (int x = layout.window.x; x < layout.window.x + layout.window.width; x++) {
            CHECK_EQUAL(before[y * canvas.bounds.width + x], pixels[y * canvas.bounds.width + x]);
        }
    }
}

static void fullscreen_metadata_uses_the_theme_text_ink_and_hides_the_header(void)
{
    Canvas canvas = start_view(0, TEXT_SIZE_MEDIUM);
    default_theme_set_appearance(&theme, APPEARANCE_CLASSIC);
    text_spy_reset();
    screen.screen.draw(&screen, &canvas);
    Rect column = BOARD_OPEN_REEL ? open_reel_frame(&theme, now_playing_frame(&theme, true)).column
                                  : cassette_landscape_metadata(cassette_landscape_body(&theme));
    int ink = 0;
    for (int y = column.y; y < column.y + column.height; y++) {
        for (int x = column.x; x < column.x + column.width; x++) {
            ink += canvas_pixel_at(&canvas, x, y) == theme.colors.text ? 1 : 0;
        }
    }
    CHECK(ink > 10);
    if (!BOARD_OPEN_REEL) {
        for (int index = 0; index < text_spy_count(); index++) {
            CHECK(strcmp(text_spy_entry(index)->rest, "Now Playing") != 0);
        }
    }
    settings_set_now_playing_style(&settings, NOW_PLAYING_COVER);
    now_playing_screen_attach(&screen);
    CHECK(!screen.screen.full_screen);
}

static Color reel_art(int slot)
{
    return (Color)(0x1863 + slot);
}

static bool draw_pack_art(const Theme *active, Canvas *canvas, int slot, Rect area)
{
    if (slot == THEME_ART_CASSETTE_SHELL) {
        canvas_fill_rect(canvas, area, active->colors.danger);
        return true;
    }
    if (!theme_art_is_cassette_reel(slot)) {
        return false;
    }
    canvas_fill_rect(canvas, area, reel_art(slot));
    return true;
}

#if !BOARD_COMPACT_DISPLAY
static void landscape_pack_uses_its_shell_and_independent_reel_frames(void)
{
    const ThemeVisualStyle style = {.scene_mask = THEME_STYLE_CASSETTE_FULLSCREEN};
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        Canvas canvas = start_view(ORIENTATION_LANDSCAPE, size);
        theme.visual_style = &style;
        theme.draw_art = draw_pack_art;
        screen.status.state = PLAYER_PAUSED;
        screen.status.position_ms = 160;
        screen.screen.draw(&screen, &canvas);
        CHECK_EQUAL(theme.colors.danger, canvas_pixel_at(&canvas, 0, 0));
        CHECK_EQUAL(reel_art(THEME_ART_CASSETTE_REEL_FIRST + 1), canvas_pixel_at(&canvas, 100, 48));
        CHECK_EQUAL(reel_art(THEME_ART_CASSETTE_REEL_FIRST + THEME_ART_CASSETTE_REEL_FRAMES),
                    canvas_pixel_at(&canvas, 300, 48));
        screen.status.position_ms = 240;
        screen.screen.draw(&screen, &canvas);
        CHECK_EQUAL(reel_art(THEME_ART_CASSETTE_REEL_FIRST + 1), canvas_pixel_at(&canvas, 100, 48));
        CHECK_EQUAL(reel_art(THEME_ART_CASSETTE_REEL_FIRST + THEME_ART_CASSETTE_REEL_FRAMES + 1),
                    canvas_pixel_at(&canvas, 300, 48));
    }
}

static void packed_reels_repaint_after_a_full_width_write_in_the_same_frame(void)
{
    const ThemeVisualStyle style = {.scene_mask = THEME_STYLE_CASSETTE_FULLSCREEN};
    Canvas canvas = start_view(ORIENTATION_LANDSCAPE, TEXT_SIZE_MEDIUM);
    theme.visual_style = &style;
    theme.draw_art = draw_pack_art;
    uint32_t hashes[222];
    FrameDiff diff;
    frame_diff_init(&diff, hashes, 222);
    CHECK(cassette_now_playing_animate(&screen, &diff, true));
    long written = fake_hal_pixels_written();
    screen.now_ms = 20;
    cassette_now_playing_draw(&screen, &canvas);
    Rect changed;
    CHECK(frame_diff_changed(&diff, canvas.clip, pixels, &changed));
    hal_display_write(changed.x, changed.y, changed.width, changed.height, pixels);
    CHECK_EQUAL(theme.colors.danger, fake_hal_pixel(130, 90));
    long erased = fake_hal_pixels_written();
    cassette_now_playing_animate(&screen, &diff, true);
    CHECK_EQUAL(erased + written, fake_hal_pixels_written());
    CHECK(fake_hal_pixel(130, 90) != theme.colors.danger);
    CHECK(fake_hal_pixel(340, 90) != theme.colors.danger);
    CHECK(!frame_diff_changed(&diff, canvas.clip, pixels, &changed));
    cassette_now_playing_animate(&screen, &diff, true);
    CHECK_EQUAL(erased + written, fake_hal_pixels_written());
}

static void packed_motion_paints_only_the_reel_that_advanced(void)
{
    const ThemeVisualStyle style = {.scene_mask = THEME_STYLE_CASSETTE_FULLSCREEN};
    start_view(ORIENTATION_LANDSCAPE, TEXT_SIZE_MEDIUM);
    theme.visual_style = &style;
    theme.draw_art = draw_pack_art;
    uint32_t hashes[222];
    FrameDiff diff;
    frame_diff_init(&diff, hashes, 222);
    const int reel_pixels = THEME_CASSETTE_REEL_SIZE * THEME_CASSETTE_REEL_SIZE;
    CHECK(cassette_now_playing_animate(&screen, &diff, true));
    CHECK_EQUAL(2 * reel_pixels, fake_hal_pixels_written());
    screen.now_ms = screen.status.position_ms = 80;
    cassette_now_playing_animate(&screen, &diff, true);
    CHECK_EQUAL(2 * reel_pixels, fake_hal_pixels_written());
    screen.now_ms = 160;
    screen.status.track++;
    screen.status.position_ms = 0;
    cassette_now_playing_animate(&screen, &diff, true);
    CHECK_EQUAL(3 * reel_pixels, fake_hal_pixels_written());
    screen.now_ms = 240;
    screen.status.position_ms = 80;
    cassette_now_playing_animate(&screen, &diff, true);
    CHECK_EQUAL(4 * reel_pixels, fake_hal_pixels_written());
    screen.now_ms = screen.status.position_ms = 480;
    CHECK(cassette_now_playing_animate(&screen, &diff, false));
    CHECK(rect_is_empty(diff.masked));
    CHECK_EQUAL(4 * reel_pixels, fake_hal_pixels_written());
}
#endif

static void unavailable_pack_uses_the_builtin_cassette(void)
{
    const ThemeVisualStyle style = {.scene_mask = THEME_STYLE_CASSETTE_FULLSCREEN};
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        Canvas canvas = start_view(orientation, TEXT_SIZE_MEDIUM);
        theme.draw_art = BOARD_COMPACT_DISPLAY || orientation_is_portrait((Orientation)orientation)
                             ? draw_pack_art
                             : NULL;
        screen.screen.draw(&screen, &canvas);
        memcpy(before, pixels, sizeof pixels);
        theme.visual_style = &style;
        screen.screen.draw(&screen, &canvas);
        CHECK(memcmp(before, pixels, sizeof pixels) == 0);
    }
}

int main(void)
{
    static const TestCase cases[] = {
#if !BOARD_COMPACT_DISPLAY
        TEST_CASE(landscape_pack_uses_its_shell_and_independent_reel_frames),
        TEST_CASE(packed_reels_repaint_after_a_full_width_write_in_the_same_frame),
        TEST_CASE(packed_motion_paints_only_the_reel_that_advanced),
#endif
        TEST_CASE(unavailable_pack_uses_the_builtin_cassette),
        TEST_CASE(pack_label_art_fits_and_a_failed_draw_restores_the_plain_label),
        TEST_CASE(the_shell_tints_the_backdrop_and_the_reel_window_stays_opaque),
        TEST_CASE(fullscreen_metadata_uses_the_theme_text_ink_and_hides_the_header),
        TEST_CASE(reel_frames_change_only_the_two_reel_rectangles),
        TEST_CASE(tape_runs_below_the_hubs_and_the_wound_pack_has_a_rim),
        TEST_CASE(long_labels_scroll_across_every_orientation_and_size),
        TEST_CASE(a_full_frame_leaves_masked_reels_to_the_motion),
        TEST_CASE(motion_is_capped_and_stops_when_paused_hidden_or_seeking),
        TEST_CASE(both_reels_turn_when_the_song_clock_restarts),
        TEST_CASE(paused_reels_ignore_elapsed_wall_time),
        TEST_CASE(tape_area_moves_between_empty_and_full_without_overflow),
        TEST_CASE(labels_and_reels_fit_all_sizes_and_orientations),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
