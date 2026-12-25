#include <stdio.h>
#include <string.h>

#include "check.h"
#include "core/i18n.h"
#include "core/string_builder.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "gfx/text.h"
#include "player.h"
#include "screen_snapshot.h"
#include "screens/discman_now_playing.h"
#include "test_pack.h"
#include "text_spy.h"
#include "theme_sweep.h"
#include "ui/marquee.h"

static FixtureLibrary fixture;
static Player player;
static const uint16_t TRACKS[] = {0, 0, 1, 2};

static bool read_tracks(void *context, uint16_t first, uint16_t count, uint16_t *output)
{
    (void)context;
    if ((uint32_t)first + count > sizeof TRACKS / sizeof TRACKS[0]) {
        return false;
    }
    memcpy(output, TRACKS + first, (size_t)count * sizeof output[0]);
    return true;
}

static void start_disc(bool shuffle, bool intro, bool pregap)
{
    fake_hal_reset();
    fake_hal_set_reserve_result(HAL_RESERVE_CREATED);
    player_init(&player, fixture_library_open(&fixture));
    CHECK(player_play_list(&player, browse_root_query(BROWSE_ALL_SONGS), 0, 0));
    TrackOrder order;
    CHECK_EQUAL(STORE_EMPTY, player_storage_order(&player.storage, &order, NULL));
    TrackOrderJob writer = {0};
    CHECK(track_order_job_begin(&writer, &order, (TrackOrderSource){read_tracks, NULL, 4},
                                (TrackOrderEdit){.operation = TRACK_ORDER_COPY}));
    while (track_order_job_step(&writer) == STORE_WORKING) {
    }
    CHECK_EQUAL(STORE_DONE, writer.write.result);
    MixEntry disc = {.name = "Weekend",
                     .generation = 5,
                     .active = true,
                     .count = 4,
                     .side_minutes = 74,
                     .flags = pregap ? MIX_DISC_PREGAP : 0};
    fake_hal_set_milliseconds(437);
    CHECK(player_use_disc(&player, &order, &disc, 7, shuffle, intro));
    player_toggle_pause(&player);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
}

static void advance_clock(uint32_t now)
{
    fake_hal_set_milliseconds(now);
    player_update(&player, now);
}

static void disc_pregap_is_two_seconds_and_manual_skip_is_immediate(void)
{
    start_disc(false, false, true);
    CHECK(fake_hal_audio_queued_path() != NULL);
    fake_hal_audio_finish_track();
    advance_clock(500);
    DiscPlayback status = player_disc_status(&player);
    CHECK(status.active && status.in_pregap && status.negative);
    CHECK_EQUAL(2000u, status.time_ms);
    CHECK_EQUAL(2u, status.track_number);
    int started = fake_hal_audio_play_count();
    fake_hal_audio_set_pregap_ms(1);
    CHECK_EQUAL(1u, player_disc_status(&player).time_ms);
    CHECK_EQUAL(started, fake_hal_audio_play_count());
    fake_hal_audio_finish_track();
    advance_clock(2500);
    CHECK_EQUAL(started, fake_hal_audio_play_count());
    CHECK_EQUAL(TRACKS[1], player.track);
    CHECK(!player_disc_status(&player).in_pregap);
    player_skip(&player, 1);
    CHECK_EQUAL(started + 1, fake_hal_audio_play_count());
    CHECK_EQUAL(3u, player_disc_status(&player).track_number);
    player_set_repeat(&player, REPEAT_ONE);
    fake_hal_audio_finish_track();
    advance_clock(2600);
    CHECK(!player_disc_status(&player).in_pregap);
    CHECK_EQUAL(3u, player_disc_status(&player).track_number);
}

static void dao_and_repeat_keep_the_standard_next_track_handoff(void)
{
    start_disc(false, false, false);
    CHECK(fake_hal_audio_queued_path() != NULL);
    CHECK_EQUAL(0, fake_hal_audio_queued_fade_ms());
    player_set_repeat(&player, REPEAT_ONE);
    CHECK_EQUAL(0, strcmp(fake_hal_audio_playing_path(), fake_hal_audio_queued_path()));
    player_set_repeat(&player, REPEAT_ALL);
    player_skip(&player, -1);
    CHECK_EQUAL(4, player_disc_status(&player).track_number);
    CHECK(fake_hal_audio_queued_path() != NULL);
}

static void the_discman_rotor_stops_while_a_pregap_is_paused(void)
{
    start_disc(false, false, true);
    fake_hal_audio_finish_track();
    player_toggle_pause(&player);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    CHECK(player_disc_status(&player).in_pregap);
    NowPlayingScreen screen = {.config = {.theme = &BOARD_THEME, .player = &player},
                               .status = player_status(&player),
                               .now_ms = 800};
    FrameDiff diff = {0};
    long before = fake_hal_pixels_written();
    discman_now_playing_animate(&screen, &diff, true);
    CHECK_EQUAL(0, fake_hal_pixels_written() - before);

    player_toggle_pause(&player);
    screen.status = player_status(&player);
    screen.now_ms += 80;
    discman_now_playing_animate(&screen, &diff, true);
    CHECK_EQUAL(44 * 44, fake_hal_pixels_written() - before);
}

static void intro_advances_at_ten_seconds_and_play_can_stay_on_current_track(void)
{
    start_disc(false, true, false);
    fake_hal_audio_set_position(9999);
    advance_clock(1000);
    CHECK_EQUAL(1, player_disc_status(&player).track_number);
    fake_hal_audio_set_position(10000);
    advance_clock(1100);
    CHECK_EQUAL(2, player_disc_status(&player).track_number);
    CHECK(player_disc_status(&player).intro);
    fake_hal_audio_set_position(5000);
    CHECK(player_disc_continue(&player));
    CHECK(!player_disc_status(&player).intro);
    CHECK_EQUAL(5000u, player_disc_status(&player).time_ms);
    fake_hal_audio_set_position(10000);
    advance_clock(1200);
    CHECK_EQUAL(2, player_disc_status(&player).track_number);
    CHECK(!player_disc_continue(&player));
}

static void shuffled_disc_persists_track_numbers_and_all_timer_modes(void)
{
    start_disc(true, false, false);
    uint32_t seen = 0;
    for (uint16_t at = 0; at < 4; at++) {
        DiscPlayback status = player_disc_status(&player);
        CHECK(status.shuffled);
        CHECK_EQUAL(4, status.track_count);
        CHECK_EQUAL(74, status.minutes);
        CHECK_EQUAL(0, strcmp(status.title, "Weekend"));
        uint32_t bit = 1u << (status.track_number - 1);
        CHECK((seen & bit) == 0);
        seen |= bit;
        CHECK_EQUAL(TRACKS[status.track_number - 1], player.track);
        if (at != 3) {
            player_skip(&player, 1);
        }
    }
    CHECK_EQUAL(15u, seen);
    uint16_t physical = player_disc_status(&player).track_number;
    fake_hal_audio_set_position(1500);
    for (int timer = DISC_TRACK_REMAINING; timer <= DISC_REMAINING; timer++) {
        player_disc_cycle_time(&player);
        CHECK_EQUAL(timer, player_disc_status(&player).timer);
    }
    CHECK(player_disc_status(&player).negative);
    player_init(&player, &fixture.library);
    CHECK(player_restore(&player, true));
    CHECK_EQUAL(physical, player_disc_status(&player).track_number);
    CHECK_EQUAL(DISC_REMAINING, player_disc_status(&player).timer);
    CHECK(player_disc_status(&player).shuffled);
    CHECK_EQUAL(1500u, player_status(&player).position_ms);
    player_disc_cycle_time(&player);
    CHECK_EQUAL(DISC_TRACK_ELAPSED, player_disc_status(&player).timer);
    CHECK_EQUAL(1500u, player_disc_status(&player).time_ms);
}

static void saving_a_finished_handoff_preserves_the_repeated_track_occurrence(void)
{
    start_disc(false, false, false);
    fake_hal_audio_finish_track();
    fake_hal_audio_set_position(750);
    CHECK_EQUAL(0, player.queue.cursor.position);
    player_disc_cycle_time(&player);
    player_init(&player, &fixture.library);
    CHECK(player_restore(&player, true));
    CHECK_EQUAL(TRACKS[1], player.track);
    CHECK_EQUAL(2, player_disc_status(&player).track_number);
    CHECK_EQUAL(750, player_status(&player).position_ms);
}

static void continuing_intro_adopts_a_finished_handoff_before_queuing(void)
{
    start_disc(false, true, true);
    fake_hal_audio_finish_track();
    CHECK_EQUAL(0, player.queue.cursor.position);
    CHECK(player_disc_continue(&player));
    CHECK_EQUAL(1, player.queue.cursor.position);
    CHECK_EQUAL(2, player.pending.cursor.position);
    fake_hal_audio_finish_track();
    CHECK_EQUAL(2000, player_disc_status(&player).time_ms);
}

static void discman_hud_scrolls_a_long_track_title(void)
{
    start_disc(false, false, false);
    Theme theme = BOARD_THEME;
    static Color pixels[480 * 480];
    static Color earlier[480 * 480];
    NowPlayingScreen screen = {.config = {.theme = &theme, .player = &player},
                               .status = player_status(&player),
                               .text_changed_ms = 0,
                               .now_ms = 0};
    strcpy(screen.title,
           "A Very Long Compact Disc Track Title That Exceeds The Discman LCD Display Width");
    Canvas canvas =
        canvas_make(pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
    marquee_watch_start();
    discman_now_playing_draw(&screen, &canvas);
    CHECK(marquee_watch_wait_ms() != MARQUEE_STILL);
    CHECK(!rect_is_empty(marquee_watch_band(MARQUEE_BAND_TEXT)));
    memcpy(earlier, pixels, sizeof pixels);
    screen.now_ms = 2500;
    discman_now_playing_draw(&screen, &canvas);
    CHECK(memcmp(earlier, pixels, sizeof pixels) != 0);
}

static const uint8_t RTL_DISC_BITMAP[] = {0xFF, 0xFF, 0xFF, 0xFF};

static const Glyph RTL_DISC_GLYPHS[] = {
    {' ', 0, 0, 0, 0, 0, 2},    {'-', 0, 2, 2, 0, 5, 4},    {'0', 0, 2, 2, 0, 5, 4},
    {'1', 0, 2, 2, 0, 5, 4},    {'2', 0, 2, 2, 0, 5, 4},    {'3', 0, 2, 2, 0, 5, 4},
    {'4', 0, 2, 2, 0, 5, 4},    {'5', 0, 2, 2, 0, 5, 4},    {'6', 0, 2, 2, 0, 5, 4},
    {'7', 0, 2, 2, 0, 5, 4},    {'8', 0, 2, 2, 0, 5, 4},    {'9', 0, 2, 2, 0, 5, 4},
    {':', 0, 1, 2, 0, 5, 3},    {'m', 0, 2, 2, 0, 5, 4},    {'s', 0, 2, 2, 0, 5, 4},
    {0x05D1, 0, 3, 2, 0, 5, 5}, {0x05DC, 0, 3, 2, 0, 5, 5}, {0x05DD, 0, 3, 2, 0, 5, 5},
    {0x05E9, 0, 3, 2, 0, 5, 5}, {0x2026, 0, 2, 1, 0, 1, 3},
};

static const Font RTL_DISC_FONT = {
    .glyphs = RTL_DISC_GLYPHS,
    .bitmap = RTL_DISC_BITMAP,
    .glyph_count = sizeof RTL_DISC_GLYPHS / sizeof RTL_DISC_GLYPHS[0],
    .bitmap_size = sizeof RTL_DISC_BITMAP,
    .ascent = 7,
    .descent = 3,
};

static void hebrew_buffer_text(const char *english, char *text, size_t capacity)
{
    if (strstr(english, "{0}") != NULL) {
        snprintf(text, capacity, "\xD7\xA9\xD7\x9C\xD7\x9D {0}");
        return;
    }
    snprintf(text, capacity, "%s", english);
}

static void rtl_discman_buffer_label_never_overlaps_its_bars(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    uint32_t size = test_pack_build(pack, (TestPackLanguage){"he", "Hebrew", hebrew_buffer_text});
    pack[TEST_PACK_FLAGS_FIELD] = I18N_RTL;
    test_pack_seal(pack, size);
    CHECK(i18n_attach(pack, size));

    start_disc(false, false, false);
    Theme theme = BOARD_THEME;
    theme.fonts.small = &RTL_DISC_FONT;
    theme.colors.text_secondary = COLOR_RGB(255, 0, 255);
    theme.colors.accent = COLOR_RGB(0, 255, 255);
    static Color pixels[480 * 480];
    NowPlayingScreen screen = {.config = {.theme = &theme, .player = &player},
                               .status = player_status(&player),
                               .disc_buffered_ms = 200};
    Canvas canvas =
        canvas_make(pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
    discman_now_playing_draw(&screen, &canvas);

    Rect body = theme_content_area(&theme);
    int pad = theme.metrics.padding;
    int disc_size = body.height - 2 * pad;
    if (disc_size > 164) {
        disc_size = 164;
    }
    int hud_x = body.x + pad + disc_size + pad + pad;
    int hud_y = body.y + pad + pad;
    int line = font_line_height(theme.fonts.small);
    int body_h = font_line_height(theme.fonts.body);
    int timer_h = font_line_height(theme.fonts.title);
    int buf_y = hud_y + line + 2 + body_h + 3 + timer_h + line + 4 + line + 4;

    char buf_text[32];
    StringBuilder builder = string_builder_make(buf_text, sizeof buf_text);
    i18n_format_counts(&builder, STR_DISC_HUD_BUFFER, 200, 0);
    int label_w = text_width(theme.fonts.small, buf_text);
    int bar_x = hud_x + label_w + 8;

    bool label_has_text = false;
    bool label_has_bar = false;
    bool bar_has_accent = false;
    bool bar_has_text = false;
    for (int y = buf_y; y < buf_y + line; y++) {
        for (int x = hud_x; x < hud_x + label_w; x++) {
            Color c = canvas_pixel_at(&canvas, x, y);
            label_has_text |= c == theme.colors.text_secondary;
            label_has_bar |= c == theme.colors.accent;
        }
        for (int x = bar_x; x < bar_x + 30; x++) {
            Color c = canvas_pixel_at(&canvas, x, y);
            bar_has_accent |= c == theme.colors.accent;
            bar_has_text |= c == theme.colors.text_secondary;
        }
    }
    CHECK(label_has_text);
    CHECK(!label_has_bar);
    CHECK(bar_has_accent);
    CHECK(!bar_has_text);

    i18n_detach();
}

/* The screen is drawn in strips while the song plays on, so the buffer is never the same twice. */
static void the_buffer_reading_is_the_same_in_every_strip_of_a_picture(void)
{
    start_disc(false, false, false);
    static Color whole[480 * 480];
    static Color strips[480 * 480];
    Theme theme = BOARD_THEME;
    NowPlayingScreen screen = {.config = {.theme = &theme, .player = &player},
                               .status = player_status(&player)};
    Rect bounds = {0, 0, theme.metrics.screen_width, theme.metrics.screen_height};
    FrameDiff diff = {0};
    fake_hal_set_audio_stats((HalAudioStats){.buffered_ms = 188});
    CHECK(discman_now_playing_animate(&screen, &diff, true));
    Canvas canvas = canvas_make(whole, bounds);
    discman_now_playing_draw(&screen, &canvas);
    canvas = canvas_make(strips, bounds);
    for (int y = 0; y < bounds.height; y += 16) {
        fake_hal_set_audio_stats((HalAudioStats){.buffered_ms = 187 - (uint32_t)y / 16});
        canvas.clip = (Rect){0, y, bounds.width, 16};
        discman_now_playing_draw(&screen, &canvas);
    }
    CHECK(memcmp(whole, strips, sizeof whole) == 0);
}

static void a_buffer_beyond_the_last_bar_does_not_ask_for_a_new_picture(void)
{
    start_disc(false, false, false);
    NowPlayingScreen screen = {.config = {.theme = &BOARD_THEME, .player = &player},
                               .status = player_status(&player)};
    FrameDiff diff = {0};
    fake_hal_set_audio_stats((HalAudioStats){.buffered_ms = 230});
    CHECK(discman_now_playing_animate(&screen, &diff, true));
    fake_hal_set_audio_stats((HalAudioStats){.buffered_ms = 317});
    CHECK(!discman_now_playing_animate(&screen, &diff, true));
    fake_hal_set_audio_stats((HalAudioStats){.buffered_ms = 150});
    CHECK(discman_now_playing_animate(&screen, &diff, true));
}

static void draw_hud_in_every_theme(Theme *theme, int variant)
{
    static Color pixels[480 * 480];
    NowPlayingScreen screen = {.config = {.theme = theme, .player = &player},
                               .status = player_status(&player),
                               .disc_buffered_ms = 200};
    strcpy(screen.title, "Night Shift");
    for (int index = 0; index < theme_sweep_count(); index++) {
        theme_sweep_apply(theme, index);
        Canvas canvas = canvas_make(
            pixels, (Rect){0, 0, theme->metrics.screen_width, theme->metrics.screen_height});
        canvas_fill_rect(&canvas, canvas.bounds, theme->colors.background);
        text_spy_reset();
        discman_now_playing_draw(&screen, &canvas);
        char name[96];
        snprintf(name, sizeof name, "discman-%s", theme_sweep_name(index));
        screen_snapshot_write(&canvas, name, variant);
        ThemeSweepShot shot = {"discman", index, variant};
        CHECK(theme_sweep_synthetic(index) ? theme_sweep_text_roles_readable(shot, theme)
                                           : theme_sweep_readable(shot));
    }
}

static void the_discman_hud_is_readable_in_every_theme(void)
{
    text_spy_sample_backgrounds(true);
    for (int variant = 0; variant < 2 * TEXT_SIZE_COUNT; variant++) {
        start_disc(true, true, false);
        Theme theme = BOARD_THEME;
        default_theme_set_text_size(&theme, (TextSize)(variant % TEXT_SIZE_COUNT));
        default_theme_set_orientation(&theme, (Orientation)(variant / TEXT_SIZE_COUNT));
        draw_hud_in_every_theme(&theme, variant);
    }
    text_spy_sample_backgrounds(false);
}

static void every_hud_line_lands_on_screen(Theme *theme)
{
    static Color pixels[480 * 480];
    NowPlayingScreen screen = {.config = {.theme = theme, .player = &player},
                               .status = player_status(&player),
                               .disc_buffered_ms = 200};
    strcpy(screen.title, "Night Shift");
    Canvas canvas = canvas_make(
        pixels, (Rect){0, 0, theme->metrics.screen_width, theme->metrics.screen_height});
    text_spy_reset();
    discman_now_playing_draw(&screen, &canvas);
    for (int index = 0; index < text_spy_count(); index++) {
        const TextSpyEntry *entry = text_spy_entry(index);
        int bottom = entry->baseline + ((const Font *)entry->font)->descent;
        if (bottom > theme->metrics.screen_height) {
            printf("\"%s\" ends at %d, below %d\n", entry->shown, bottom,
                   theme->metrics.screen_height);
        }
        CHECK(bottom <= theme->metrics.screen_height);
    }
}

static void the_discman_hud_fits_at_every_text_size(void)
{
    for (int variant = 0; variant < 2 * TEXT_SIZE_COUNT; variant++) {
        start_disc(true, true, false);
        Theme theme = BOARD_THEME;
        default_theme_set_text_size(&theme, (TextSize)(variant % TEXT_SIZE_COUNT));
        default_theme_set_orientation(&theme, (Orientation)(variant / TEXT_SIZE_COUNT));
        every_hud_line_lands_on_screen(&theme);
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(rtl_discman_buffer_label_never_overlaps_its_bars),
        TEST_CASE(disc_pregap_is_two_seconds_and_manual_skip_is_immediate),
        TEST_CASE(the_discman_rotor_stops_while_a_pregap_is_paused),
        TEST_CASE(dao_and_repeat_keep_the_standard_next_track_handoff),
        TEST_CASE(intro_advances_at_ten_seconds_and_play_can_stay_on_current_track),
        TEST_CASE(shuffled_disc_persists_track_numbers_and_all_timer_modes),
        TEST_CASE(saving_a_finished_handoff_preserves_the_repeated_track_occurrence),
        TEST_CASE(continuing_intro_adopts_a_finished_handoff_before_queuing),
        TEST_CASE(discman_hud_scrolls_a_long_track_title),
        TEST_CASE(the_buffer_reading_is_the_same_in_every_strip_of_a_picture),
        TEST_CASE(a_buffer_beyond_the_last_bar_does_not_ask_for_a_new_picture),
        TEST_CASE(the_discman_hud_is_readable_in_every_theme),
        TEST_CASE(the_discman_hud_fits_at_every_text_size),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
