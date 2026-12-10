#include <string.h>

#include "check.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "player.h"
#include "screens/discman_now_playing.h"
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

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(disc_pregap_is_two_seconds_and_manual_skip_is_immediate),
        TEST_CASE(the_discman_rotor_stops_while_a_pregap_is_paused),
        TEST_CASE(dao_and_repeat_keep_the_standard_next_track_handoff),
        TEST_CASE(intro_advances_at_ten_seconds_and_play_can_stay_on_current_track),
        TEST_CASE(shuffled_disc_persists_track_numbers_and_all_timer_modes),
        TEST_CASE(saving_a_finished_handoff_preserves_the_repeated_track_occurrence),
        TEST_CASE(continuing_intro_adopts_a_finished_handoff_before_queuing),
        TEST_CASE(discman_hud_scrolls_a_long_track_title),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
