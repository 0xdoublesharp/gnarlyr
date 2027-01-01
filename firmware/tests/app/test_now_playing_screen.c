#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "board_layout.h"
#include "check.h"
#include "core/frame_pacer.h"
#include "core/i18n.h"
#include "cover_tint.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "gfx/strip_renderer.h"
#include "gfx/text.h"
#include "hal/display.h"
#include "screen_snapshot.h"
#include "screens/meter_now_playing.h"
#include "screens/now_playing_internal.h"
#include "screens/scope_now_playing.h"
#include "text_spy.h"
#include "ui/marquee.h"

#ifdef ECHO_TEST_GLYPHS
#include "gfx/font_pack.h"
#include "sim_glyphs.h"
#endif

enum {
    TEXT_CAPACITY = 48
};

static const HalAudioFormat HI_RES_FLAC = {.codec = HAL_AUDIO_CODEC_FLAC,
                                           .sample_rate = 96000,
                                           .bits_per_sample = 24,
                                           .channels = 2,
                                           .bitrate_kbps = 2304};
static const HalAudioFormat MP3 = {
    .codec = HAL_AUDIO_CODEC_MP3, .sample_rate = 44100, .channels = 2, .bitrate_kbps = 320};

static bool stream_text_is(HalAudioFormat format, const char *expected)
{
    char buffer[TEXT_CAPACITY];
    now_playing_stream_text(format, buffer, sizeof buffer);
    return strcmp(expected, buffer) == 0;
}

static bool format_text_is(PlayerStatus status, unsigned parts, const char *expected)
{
    char buffer[TEXT_CAPACITY];
    now_playing_format_text(&status, buffer, sizeof buffer, parts);
    return strcmp(expected, buffer) == 0;
}

static NowPlayingCommand command(Key key, KeyGesture gesture)
{
    return now_playing_command_for((KeyEvent){.key = key, .gesture = gesture});
}

static NowPlayingCommand chord_command(Key key, KeyGesture gesture, uint8_t repeats)
{
    return now_playing_command_for(
        (KeyEvent){.key = key, .gesture = gesture, .repeats = repeats, .chord = KEY_CHORD_PLAY});
}

static NowPlayingCommand menu_chord_command(Key key, KeyGesture gesture, uint8_t repeats)
{
    return now_playing_command_for(
        (KeyEvent){.key = key, .gesture = gesture, .repeats = repeats, .chord = KEY_CHORD_MENU});
}

static void volume_keys_alone_only_change_the_volume(void)
{
    static const KeyGesture GESTURES[] = {KEY_GESTURE_PRESS, KEY_GESTURE_LONG_PRESS,
                                          KEY_GESTURE_REPEAT};
    for (size_t index = 0; index < sizeof GESTURES / sizeof GESTURES[0]; index++) {
        CHECK_EQUAL(NOW_PLAYING_VOLUME_UP, command(KEY_VOLUME_UP, GESTURES[index]));
        CHECK_EQUAL(NOW_PLAYING_VOLUME_DOWN, command(KEY_VOLUME_DOWN, GESTURES[index]));
    }
}

static void holding_play_and_tapping_volume_skips(void)
{
    CHECK_EQUAL(NOW_PLAYING_NEXT, chord_command(KEY_VOLUME_UP, KEY_GESTURE_PRESS, 0));
    CHECK_EQUAL(NOW_PLAYING_PREVIOUS, chord_command(KEY_VOLUME_DOWN, KEY_GESTURE_PRESS, 0));
}

static void holding_play_and_holding_volume_skips_once_without_repeating(void)
{
    CHECK_EQUAL(NOW_PLAYING_NEXT, chord_command(KEY_VOLUME_UP, KEY_GESTURE_LONG_PRESS, 0));
    CHECK_EQUAL(NOW_PLAYING_PREVIOUS, chord_command(KEY_VOLUME_DOWN, KEY_GESTURE_LONG_PRESS, 0));
    CHECK_EQUAL(NOW_PLAYING_NONE, chord_command(KEY_VOLUME_UP, KEY_GESTURE_REPEAT, 1));
    CHECK_EQUAL(NOW_PLAYING_NONE, chord_command(KEY_VOLUME_DOWN, KEY_GESTURE_REPEAT, 40));
}

static void holding_menu_and_tapping_volume_moves_ten_seconds(void)
{
    CHECK_EQUAL(NOW_PLAYING_SEEK_FORWARD, menu_chord_command(KEY_VOLUME_UP, KEY_GESTURE_PRESS, 0));
    CHECK_EQUAL(NOW_PLAYING_SEEK_BACK, menu_chord_command(KEY_VOLUME_DOWN, KEY_GESTURE_PRESS, 0));
}

static void holding_menu_and_holding_volume_starts_and_keeps_a_preview(void)
{
    CHECK_EQUAL(NOW_PLAYING_SEEK_FORWARD_START,
                menu_chord_command(KEY_VOLUME_UP, KEY_GESTURE_LONG_PRESS, 0));
    CHECK_EQUAL(NOW_PLAYING_SEEK_BACK_START,
                menu_chord_command(KEY_VOLUME_DOWN, KEY_GESTURE_LONG_PRESS, 0));
    CHECK_EQUAL(NOW_PLAYING_SEEK_FORWARD_HELD,
                menu_chord_command(KEY_VOLUME_UP, KEY_GESTURE_REPEAT, 1));
    CHECK_EQUAL(NOW_PLAYING_SEEK_FORWARD_HELD,
                menu_chord_command(KEY_VOLUME_UP, KEY_GESTURE_REPEAT, 200));
    CHECK_EQUAL(NOW_PLAYING_SEEK_BACK_HELD,
                menu_chord_command(KEY_VOLUME_DOWN, KEY_GESTURE_REPEAT, 2));
}

static void a_gesture_outside_the_known_ones_runs_no_command(void)
{
    for (int gesture = KEY_GESTURE_REPEAT + 1; gesture <= UINT8_MAX; gesture++) {
        for (int key = 0; key < KEY_COUNT; key++) {
            KeyGesture odd = (KeyGesture)gesture;
            CHECK_EQUAL(NOW_PLAYING_NONE, command((Key)key, odd));
            CHECK_EQUAL(NOW_PLAYING_NONE, chord_command((Key)key, odd, 0));
            CHECK_EQUAL(NOW_PLAYING_NONE, menu_chord_command((Key)key, odd, 0));
        }
    }
}

static void the_skip_toasts_name_the_direction(void)
{
    CHECK(strcmp("Next track", i18n_text(STR_SKIPPED_TO_NEXT)) == 0);
    CHECK(strcmp("Previous track", i18n_text(STR_SKIPPED_TO_PREVIOUS)) == 0);
}

static void skip_toasts_say_what_the_skip_did(void)
{
    PlayerStatus before = {.has_track = true, .track = 4, .position_ms = 40000};
    before.place.number = 2;
    PlayerStatus moved = before;
    moved.track = 5;
    moved.place.number = 3;
    moved.position_ms = 0;
    PlayerStatus restarted = before;
    restarted.position_ms = 0;
    CHECK_EQUAL(STR_SKIPPED_TO_NEXT, now_playing_skip_outcome(true, before, moved));
    CHECK_EQUAL(STR_SKIPPED_TO_PREVIOUS, now_playing_skip_outcome(false, before, moved));
    CHECK_EQUAL(STR_SKIPPED_TO_START, now_playing_skip_outcome(false, before, restarted));
    CHECK_EQUAL(STR_SKIPPED_TO_NEXT, now_playing_skip_outcome(true, before, restarted));
    CHECK_EQUAL(STR_SKIPPED_NOTHING, now_playing_skip_outcome(true, before, before));
    PlayerStatus at_start = before;
    at_start.position_ms = 0;
    CHECK_EQUAL(STRING_COUNT, now_playing_skip_outcome(false, at_start, at_start));
    before.spoken = true;
    CHECK_EQUAL(STR_JUMPED_FORWARD, now_playing_skip_outcome(true, before, before));
    CHECK_EQUAL(STR_JUMPED_BACK, now_playing_skip_outcome(false, before, before));
}

static void play_toggles_pause_and_a_long_play_does_nothing_more(void)
{
    CHECK_EQUAL(NOW_PLAYING_TOGGLE_PAUSE, command(KEY_PLAY, KEY_GESTURE_PRESS));
    CHECK_EQUAL(NOW_PLAYING_NONE, command(KEY_PLAY, KEY_GESTURE_LONG_PRESS));
}

static void the_seek_target_stays_inside_the_track(void)
{
    CHECK_EQUAL(65000, now_playing_scrub_target(60000, 200000, 5000));
    CHECK_EQUAL(0, now_playing_scrub_target(3000, 200000, -5000));
    CHECK_EQUAL(199000, now_playing_scrub_target(198000, 200000, 15000));
    CHECK_EQUAL(199000, now_playing_scrub_target(200000, 200000, -1000));
    CHECK_EQUAL(199500, now_playing_scrub_target(199500, 200000, 0));
    CHECK_EQUAL(600, now_playing_scrub_target(600, 800, 100));
    CHECK_EQUAL(500, now_playing_scrub_target(600, 800, -100));
    CHECK_EQUAL(1780, now_playing_scrub_target(1800, 2000, -20));
}

static void the_seek_target_of_an_unknown_length_stays_put(void)
{
    CHECK_EQUAL(3000, now_playing_scrub_target(3000, 0, 2000));
    CHECK_EQUAL(3000, now_playing_scrub_target(3000, 0, -6000));
}

static void a_tap_moves_ten_seconds(void)
{
    CHECK_EQUAL(10000, NOW_PLAYING_SEEK_TAP_MS);
    CHECK_EQUAL(70000, now_playing_scrub_target(60000, 200000, NOW_PLAYING_SEEK_TAP_MS));
    CHECK_EQUAL(50000, now_playing_scrub_target(60000, 200000, -NOW_PLAYING_SEEK_TAP_MS));
    CHECK_EQUAL(0, now_playing_scrub_target(4000, 200000, -NOW_PLAYING_SEEK_TAP_MS));
    CHECK_EQUAL(199000, now_playing_scrub_target(195000, 200000, NOW_PLAYING_SEEK_TAP_MS));
    CHECK_EQUAL(199500, now_playing_scrub_target(199500, 200000, NOW_PLAYING_SEEK_TAP_MS));
}

static void a_held_scrub_crosses_a_three_minute_track_in_ten_seconds_then_three(void)
{
    CHECK_EQUAL(18000, now_playing_scrub_rate(180000, 0));
    CHECK_EQUAL(60000, now_playing_scrub_rate(180000, NOW_PLAYING_SCRUB_FAST_AFTER_MS));
}

static void a_held_scrub_of_an_hour_moves_one_minute_then_ten_minutes_a_second(void)
{
    CHECK_EQUAL(60000, now_playing_scrub_rate(3600000, 0));
    CHECK_EQUAL(600000, now_playing_scrub_rate(3600000, NOW_PLAYING_SCRUB_FAST_AFTER_MS));
}

static void a_held_scrub_of_ten_hours_keeps_the_same_caps(void)
{
    CHECK_EQUAL(60000, now_playing_scrub_rate(36000000, 0));
    CHECK_EQUAL(600000, now_playing_scrub_rate(36000000, 5000));
    CHECK_EQUAL(60000, now_playing_scrub_rate(UINT32_MAX, 0));
    CHECK_EQUAL(600000, now_playing_scrub_rate(UINT32_MAX, UINT32_MAX));
}

static void a_held_scrub_speeds_up_after_about_two_seconds(void)
{
    CHECK_EQUAL(1500, NOW_PLAYING_SCRUB_FAST_AFTER_MS);
    CHECK_EQUAL(18000, now_playing_scrub_rate(180000, NOW_PLAYING_SCRUB_FAST_AFTER_MS - 1));
    CHECK_EQUAL(60000, now_playing_scrub_rate(180000, NOW_PLAYING_SCRUB_FAST_AFTER_MS));
}

static void the_scrub_caps_are_reached_at_ten_and_thirty_minutes(void)
{
    CHECK_EQUAL(59999, now_playing_scrub_rate(599999, 0));
    CHECK_EQUAL(60000, now_playing_scrub_rate(600000, 0));
    CHECK_EQUAL(599999, now_playing_scrub_rate(1799997, NOW_PLAYING_SCRUB_FAST_AFTER_MS));
    CHECK_EQUAL(600000, now_playing_scrub_rate(1800000, NOW_PLAYING_SCRUB_FAST_AFTER_MS));
}

static void the_preview_distance_is_the_rate_times_the_time_held(void)
{
    CHECK_EQUAL(0, now_playing_scrub_distance(180000, 0));
    CHECK_EQUAL(18000, now_playing_scrub_distance(180000, 1000));
    CHECK_EQUAL(27000, now_playing_scrub_distance(180000, NOW_PLAYING_SCRUB_FAST_AFTER_MS));
    CHECK_EQUAL(27000 + 60000, now_playing_scrub_distance(180000, 2500));
    CHECK_EQUAL(90000 + 600000, now_playing_scrub_distance(3600000, 2500));
}

static void the_preview_distance_never_passes_the_length(void)
{
    CHECK_EQUAL(180000, now_playing_scrub_distance(180000, 10000));
    CHECK_EQUAL(36000000, now_playing_scrub_distance(36000000, UINT32_MAX));
    CHECK_EQUAL(UINT32_MAX, now_playing_scrub_distance(UINT32_MAX, UINT32_MAX));
    CHECK_EQUAL(0, now_playing_scrub_distance(0, 5000));
}

static NowPlayingScrub preview_from(uint32_t base_ms, bool back)
{
    return (NowPlayingScrub){.started_ms = 5000,
                             .base_ms = base_ms,
                             .duration_ms = 180000,
                             .active = true,
                             .back = back};
}

static void the_preview_glides_from_where_the_hold_began(void)
{
    NowPlayingScrub forward = preview_from(60000, false);
    NowPlayingScrub back = preview_from(60000, true);
    CHECK_EQUAL(60000, now_playing_scrub_preview(&forward, 5000));
    CHECK_EQUAL(61800, now_playing_scrub_preview(&forward, 5100));
    CHECK_EQUAL(78000, now_playing_scrub_preview(&forward, 6000));
    CHECK_EQUAL(42000, now_playing_scrub_preview(&back, 6000));
    CHECK_EQUAL(147000, now_playing_scrub_preview(&forward, 7500));
}

static void the_preview_stays_inside_the_track(void)
{
    NowPlayingScrub forward = preview_from(170000, false);
    NowPlayingScrub back = preview_from(10000, true);
    CHECK_EQUAL(179000, now_playing_scrub_preview(&forward, 6000));
    CHECK_EQUAL(0, now_playing_scrub_preview(&back, 6000));
    NowPlayingScrub past_end = preview_from(190000, true);
    CHECK_EQUAL(172000, now_playing_scrub_preview(&past_end, 6000));
    NowPlayingScrub at_end = preview_from(179500, false);
    CHECK_EQUAL(179500, now_playing_scrub_preview(&at_end, 6000));
    at_end.back = true;
    CHECK_EQUAL(177700, now_playing_scrub_preview(&at_end, 5100));
}

static void a_backward_preview_leaves_the_last_second_at_the_normal_rate(void)
{
    NowPlayingScrub chapter = {
        .started_ms = 5000, .base_ms = 1800, .duration_ms = 2000, .active = true, .back = true};
    CHECK_EQUAL(1780, now_playing_scrub_preview(&chapter, 5100));
    NowPlayingScrub part = {
        .started_ms = 5000, .base_ms = 600, .duration_ms = 800, .active = true, .back = true};
    CHECK_EQUAL(592, now_playing_scrub_preview(&part, 5100));
}

static void a_release_stamped_before_the_hold_began_stays_at_the_start(void)
{
    NowPlayingScrub forward = preview_from(60000, false);
    CHECK_EQUAL(60000, now_playing_scrub_preview(&forward, 4990));
    CHECK_EQUAL(60000, now_playing_scrub_preview(&forward, 0));
}

static void a_preview_released_where_it_began_moves_nothing(void)
{
    NowPlayingScreen screen = {.scrub = preview_from(60000, false)};
    screen.scrub.shown_ms = 60000;
    now_playing_scrub_commit(&screen);
    CHECK(!screen.scrub.active);
    CHECK_EQUAL(0, fake_hal_audio_seek_count());
}

static void menu_opens_quick_settings(void)
{
    CHECK_EQUAL(NOW_PLAYING_QUICK_SETTINGS, command(KEY_MENU, KEY_GESTURE_PRESS));
    CHECK_EQUAL(NOW_PLAYING_LYRICS, command(KEY_MENU, KEY_GESTURE_LONG_PRESS));
}

static void back_leaves_and_a_long_back_goes_home(void)
{
    CHECK_EQUAL(NOW_PLAYING_LEAVE, command(KEY_BACK, KEY_GESTURE_PRESS));
    CHECK_EQUAL(NOW_PLAYING_HOME, command(KEY_BACK, KEY_GESTURE_LONG_PRESS));
}

static void power_is_left_to_the_system(void)
{
    CHECK_EQUAL(NOW_PLAYING_NONE, command(KEY_POWER, KEY_GESTURE_PRESS));
    CHECK_EQUAL(NOW_PLAYING_NONE, command(KEY_POWER, KEY_GESTURE_LONG_PRESS));
}

static void volume_changes_show_the_volume_bar(void)
{
    CHECK_EQUAL(NOW_PLAYING_FEEDBACK_VOLUME,
                now_playing_feedback_for(NOW_PLAYING_VOLUME_UP, PLAYER_PLAYING));
    CHECK_EQUAL(NOW_PLAYING_FEEDBACK_VOLUME,
                now_playing_feedback_for(NOW_PLAYING_VOLUME_DOWN, PLAYER_PAUSED));
}

static void skips_and_pauses_show_a_badge_for_the_new_state(void)
{
    CHECK_EQUAL(NOW_PLAYING_FEEDBACK_NEXT,
                now_playing_feedback_for(NOW_PLAYING_NEXT, PLAYER_PLAYING));
    CHECK_EQUAL(NOW_PLAYING_FEEDBACK_PREVIOUS,
                now_playing_feedback_for(NOW_PLAYING_PREVIOUS, PLAYER_PLAYING));
    CHECK_EQUAL(NOW_PLAYING_FEEDBACK_PAUSE,
                now_playing_feedback_for(NOW_PLAYING_TOGGLE_PAUSE, PLAYER_PAUSED));
    CHECK_EQUAL(NOW_PLAYING_FEEDBACK_PLAY,
                now_playing_feedback_for(NOW_PLAYING_TOGGLE_PAUSE, PLAYER_PLAYING));
    CHECK_EQUAL(NOW_PLAYING_FEEDBACK_NONE,
                now_playing_feedback_for(NOW_PLAYING_TOGGLE_PAUSE, PLAYER_IDLE));
    CHECK_EQUAL(NOW_PLAYING_FEEDBACK_NONE,
                now_playing_feedback_for(NOW_PLAYING_LEAVE, PLAYER_PLAYING));
    CHECK_EQUAL(NOW_PLAYING_FEEDBACK_NONE,
                now_playing_feedback_for(NOW_PLAYING_SEEK_FORWARD, PLAYER_PLAYING));
}

static void the_volume_bar_stays_longer_than_a_badge(void)
{
    uint32_t end = 1000 + NOW_PLAYING_VOLUME_FEEDBACK_MS;
    CHECK(now_playing_feedback_visible(NOW_PLAYING_FEEDBACK_VOLUME, 1000, end - 1));
    CHECK(!now_playing_feedback_visible(NOW_PLAYING_FEEDBACK_VOLUME, 1000, end));
    CHECK(now_playing_feedback_visible(NOW_PLAYING_FEEDBACK_NEXT, 1000, 1699));
    CHECK(!now_playing_feedback_visible(NOW_PLAYING_FEEDBACK_NEXT, 1000, 1700));
    CHECK(!now_playing_feedback_visible(NOW_PLAYING_FEEDBACK_NONE, 1000, 1000));
}

static void the_volume_bar_fills_in_proportion_to_the_level(void)
{
    CHECK_EQUAL(0, now_playing_volume_width(0, false, 100));
    CHECK_EQUAL(50, now_playing_volume_width(30, false, 100));
    CHECK_EQUAL(61, now_playing_volume_width(30, true, 120));
    CHECK_EQUAL(120, now_playing_volume_width(60, true, 120));
    CHECK_EQUAL(100, now_playing_volume_width(60, false, 100));
    CHECK_EQUAL(100, now_playing_volume_width(80, false, 100));
}

static void progress_fills_in_proportion_to_the_position(void)
{
    CHECK_EQUAL(0, now_playing_progress_width(0, 200000, 300));
    CHECK_EQUAL(150, now_playing_progress_width(100000, 200000, 300));
    CHECK_EQUAL(300, now_playing_progress_width(200000, 200000, 300));
}

static void progress_stays_inside_the_bar(void)
{
    CHECK_EQUAL(300, now_playing_progress_width(250000, 200000, 300));
    CHECK_EQUAL(0, now_playing_progress_width(5000, 0, 300));
}

static void the_codec_has_a_short_name(void)
{
    CHECK(strcmp("FLAC", now_playing_codec_name(HAL_AUDIO_CODEC_FLAC)) == 0);
    CHECK(strcmp("MP3", now_playing_codec_name(HAL_AUDIO_CODEC_MP3)) == 0);
    CHECK(strcmp("WAV", now_playing_codec_name(HAL_AUDIO_CODEC_WAV)) == 0);
    CHECK(strcmp("AAC", now_playing_codec_name(HAL_AUDIO_CODEC_AAC)) == 0);
    CHECK(strcmp("ALAC", now_playing_codec_name(HAL_AUDIO_CODEC_ALAC)) == 0);
    CHECK(strcmp("WavPack", now_playing_codec_name(HAL_AUDIO_CODEC_WAVPACK)) == 0);
    CHECK(strcmp("Vorbis", now_playing_codec_name(HAL_AUDIO_CODEC_VORBIS)) == 0);
    CHECK(strcmp("", now_playing_codec_name(HAL_AUDIO_CODEC_UNKNOWN)) == 0);
}

static void lossless_streams_show_bit_depth_and_rate(void)
{
    CHECK(stream_text_is(HI_RES_FLAC, "24-bit \xC2\xB7 96 kHz"));
}

static void lossy_streams_show_only_the_rate(void)
{
    CHECK(stream_text_is(MP3, "44.1 kHz"));
}

static void an_unknown_stream_shows_nothing(void)
{
    CHECK(stream_text_is((HalAudioFormat){.codec = HAL_AUDIO_CODEC_UNKNOWN}, ""));
}

static void the_format_line_shows_codec_depth_rate_and_bitrate(void)
{
    PlayerStatus status = {.format = HI_RES_FLAC, .place = {3, 10}};
    CHECK(format_text_is(status, NOW_PLAYING_FORMAT_ALL,
                         "FLAC \xC2\xB7 24-bit \xC2\xB7 96 kHz \xC2\xB7 2,304 kbps"));
}

static void the_format_line_splits_into_stream_and_bitrate(void)
{
    PlayerStatus status = {.format = HI_RES_FLAC};
    CHECK(
        format_text_is(status, NOW_PLAYING_FORMAT_STREAM, "FLAC \xC2\xB7 24-bit \xC2\xB7 96 kHz"));
    CHECK(format_text_is(status, NOW_PLAYING_FORMAT_BITRATE, "2,304 kbps"));
}

static void the_format_line_leaves_out_what_is_unknown(void)
{
    CHECK(format_text_is((PlayerStatus){.place = {3, 10}}, NOW_PLAYING_FORMAT_ALL, ""));
    CHECK(format_text_is((PlayerStatus){.format = MP3}, NOW_PLAYING_FORMAT_ALL,
                         "MP3 \xC2\xB7 44.1 kHz \xC2\xB7 320 kbps"));
    CHECK(format_text_is((PlayerStatus){0}, NOW_PLAYING_FORMAT_ALL, ""));
}

static void menu_alone_opens_quick_settings_or_lyrics(void)
{
    CHECK_EQUAL(NOW_PLAYING_LYRICS, command(KEY_MENU, KEY_GESTURE_LONG_PRESS));
    CHECK_EQUAL(NOW_PLAYING_QUICK_SETTINGS, command(KEY_MENU, KEY_GESTURE_PRESS));
}

static Color playback_pixels[HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT];
static Color previous_pixels[HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT];
static NowPlayingScreen playback_view;
static Theme playback_theme;
static Settings playback_settings;

static void start_passive_view(void)
{
    fake_hal_reset();
    playback_theme = BOARD_THEME;
    playback_view = (NowPlayingScreen){0};
    playback_settings = settings_defaults();
    settings_set_now_playing_style(&playback_settings, NOW_PLAYING_COVER);
    now_playing_screen_init(&playback_view, (NowPlayingConfig){.settings = &playback_settings,
                                                               .theme = &playback_theme});
    playback_view.status =
        (PlayerStatus){.has_track = true, .state = PLAYER_PLAYING, .duration_ms = 20000};
}

static void draw_passive_view(uint32_t position_ms, uint32_t now_ms)
{
    playback_view.status.position_ms = position_ms;
    playback_view.now_ms = now_ms;
    Canvas canvas = canvas_make(playback_pixels, (Rect){0, 0, playback_theme.metrics.screen_width,
                                                        playback_theme.metrics.screen_height});
    playback_view.screen.draw(&playback_view, &canvas);
}

static void the_last_track_stops_showing_play_when_the_queue_ends(void)
{
    start_passive_view();
    Rect times = now_playing_screen_frame(&playback_view, false).times;
    playback_view.status.state = PLAYER_PAUSED;
    draw_passive_view(0, 1000);
    memcpy(previous_pixels, playback_pixels, sizeof playback_pixels);
    playback_view.status.state = PLAYER_IDLE;
    draw_passive_view(0, 1000);
    for (int y = times.y; y < times.y + times.height; y++) {
        int at = y * playback_theme.metrics.screen_width + times.x;
        CHECK(memcmp(previous_pixels + at, playback_pixels + at,
                     NOW_PLAYING_TRANSPORT_ICON * sizeof(Color)) == 0);
    }
}

static void the_badge_follows_a_pause_during_a_play_request(void)
{
    start_passive_view();
    playback_view.status.state = PLAYER_PAUSED;
    playback_view.feedback_started_ms = 1000;
    playback_view.feedback = NOW_PLAYING_FEEDBACK_PAUSE;
    draw_passive_view(0, 1100);
    memcpy(previous_pixels, playback_pixels, sizeof playback_pixels);
    playback_view.feedback = NOW_PLAYING_FEEDBACK_PLAY;
    draw_passive_view(0, 1100);
    CHECK(memcmp(previous_pixels, playback_pixels, sizeof playback_pixels) == 0);
}

static void a_paused_resume_shows_its_planned_start_in_every_layout(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            start_passive_view();
            default_theme_set_text_size(&playback_theme, (TextSize)size);
            default_theme_set_orientation(&playback_theme, (Orientation)orientation);
            Player paused = {.state = PLAYER_PAUSED,
                             .paused_position_ms = 42000,
                             .rewind_pause = RESUME_REWIND_COLD,
                             .rewind_on_resume = true};
            playback_view.status = player_status(&paused);
            CHECK_EQUAL(22000, playback_view.status.position_ms);
            playback_view.status.has_track = true;
            playback_view.status.duration_ms = 60000;
            playback_view.has_text = true;
            strcpy(playback_view.title, "Resume preview");
            Canvas canvas =
                canvas_make(playback_pixels, (Rect){0, 0, playback_theme.metrics.screen_width,
                                                    playback_theme.metrics.screen_height});
            canvas_fill_rect(&canvas, canvas.bounds, playback_theme.colors.background);
            playback_view.screen.draw(&playback_view, &canvas);
            screen_snapshot_write(&canvas, "resume-preview", orientation * 3 + size);
        }
    }
}

static Color full_frame[HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT];
static Color band_frame[HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT];
static Color band_strip[HAL_DISPLAY_WIDTH * 23];
static uint32_t frame_position_ms;
static uint32_t frame_now_ms;

static bool patterned_art(const Theme *theme, Canvas *canvas, int slot, Rect area)
{
    (void)theme;
    (void)slot;
    Rect clip = rect_intersection(canvas->clip, area);
    for (int y = clip.y; y < clip.y + clip.height; y++) {
        for (int x = clip.x; x < clip.x + clip.width; x++) {
            canvas->pixels[(y - canvas->bounds.y) * canvas->bounds.width + x - canvas->bounds.x] =
                (Color)(x * 31 + y * 977);
        }
    }
    return true;
}

static void draw_frame_view(void *context, Canvas *canvas)
{
    (void)context;
    playback_view.status.position_ms = frame_position_ms;
    playback_view.now_ms = frame_now_ms;
    playback_view.screen.draw(&playback_view, canvas);
}

static void copy_rows(void *context, Rect area, const Color *pixels)
{
    Color *frame = context;
    int stride = playback_theme.metrics.screen_width;
    for (int row = 0; row < area.height; row++) {
        memcpy(frame + (area.y + row) * stride + area.x, pixels + row * area.width,
               (size_t)area.width * sizeof(Color));
    }
}

static void render_rows(Color *frame, Rect area)
{
    StripRenderer renderer = {band_strip, area,
                              (int)(sizeof band_strip / sizeof band_strip[0]) / area.width,
                              playback_theme.colors.background, false};
    strip_renderer_render(&renderer, (FrameDrawer){draw_frame_view, NULL},
                          (FrameSink){copy_rows, frame});
}

typedef struct BandCase {
    uint32_t first_ms;
    uint32_t next_ms;
    uint32_t first_position_ms;
    uint32_t next_position_ms;
    uint8_t bands;
    bool preview;
} BandCase;

static Library preview_library;
static Player preview_player;

static void preview_scrub(void)
{
    preview_player =
        (Player){.library = &preview_library, .has_track = true, .state = PLAYER_PAUSED};
    playback_view.config.player = &preview_player;
    playback_view.status.duration_ms = 200000;
    playback_view.scrub = (NowPlayingScrub){.started_ms = 1000,
                                            .base_ms = 30000,
                                            .duration_ms = 200000,
                                            .token = player_token(&preview_player),
                                            .active = true};
}

static void check_band_case(BandCase band, bool art)
{
    Rect screen = {0, 0, playback_theme.metrics.screen_width, playback_theme.metrics.screen_height};
    playback_theme.draw_art = art ? patterned_art : NULL;
    if (band.preview) {
        preview_scrub();
    }
    frame_now_ms = band.first_ms;
    frame_position_ms = band.first_position_ms;
    marquee_watch_start();
    render_rows(band_frame, screen);
    Rect rows[MARQUEE_BAND_COUNT];
    for (int at = 0; at < MARQUEE_BAND_COUNT; at++) {
        rows[at] = marquee_watch_band((MarqueeBand)at);
    }
    frame_now_ms = band.next_ms;
    frame_position_ms = band.next_position_ms;
    render_rows(full_frame, screen);
    marquee_watch_start();
    for (int at = 0; at < MARQUEE_BAND_COUNT; at++) {
        if ((band.bands & 1u << at) && rows[at].height > 0) {
            Rect patch = at == MARQUEE_BAND_TEXT
                             ? rect_intersection(screen, rows[at])
                             : (Rect){0, rows[at].y, screen.width, rows[at].height};
            render_rows(band_frame, patch);
        }
    }
    size_t bytes = (size_t)(screen.width * screen.height) * sizeof(Color);
    CHECK(memcmp(full_frame, band_frame, bytes) == 0);
}

static void a_band_frame_leaves_exactly_the_pixels_of_a_full_frame(void)
{
    static const BandCase CASES[] = {
        {1300, 1400, 5000, 5400, 1u << MARQUEE_BAND_TEXT, false},
        {300, 400, 2000, 17000, 1u << MARQUEE_BAND_TIME | 1u << MARQUEE_BAND_TAPE, false},
        {1300, 1400, 5900, 6100,
         1u << MARQUEE_BAND_TEXT | 1u << MARQUEE_BAND_TIME | 1u << MARQUEE_BAND_TAPE, false},
        {1300, 1400, 5000, 5000, 1u << MARQUEE_BAND_TEXT, true},
    };
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            for (unsigned at = 0; at < sizeof CASES / sizeof CASES[0]; at++) {
                for (int art = 0; art < 2; art++) {
                    start_passive_view();
                    default_theme_set_text_size(&playback_theme, (TextSize)size);
                    default_theme_set_orientation(&playback_theme, (Orientation)orientation);
                    playback_view.has_text = true;
                    strcpy(playback_view.title,
                           "A title far too long for any line of this screen at any text size");
                    check_band_case(CASES[at], art != 0);
                }
            }
        }
    }
}

static Library unknown_length_library;
static Player unknown_length_player;

static void start_unknown_length_view(void)
{
    start_passive_view();
    unknown_length_player = (Player){.library = &unknown_length_library,
                                     .has_track = true,
                                     .state = PLAYER_PAUSED,
                                     .paused_position_ms = 42000};
    playback_view.config.player = &unknown_length_player;
    playback_view.config.library = &unknown_length_library;
    playback_view.screen.enter(&playback_view, 0);
}

static void press_on_view(Key key, KeyGesture gesture, uint8_t repeats, uint8_t chord)
{
    KeyEvent event = {.key = key, .gesture = gesture, .repeats = repeats, .chord = chord};
    playback_view.screen.handle_key(&playback_view, event, 0);
}

static void scrubbing_a_track_of_unknown_length_leaves_its_position(void)
{
    start_unknown_length_view();
    CHECK_EQUAL(0, playback_view.status.duration_ms);
    press_on_view(KEY_VOLUME_UP, KEY_GESTURE_PRESS, 0, KEY_CHORD_MENU);
    press_on_view(KEY_VOLUME_UP, KEY_GESTURE_LONG_PRESS, 0, KEY_CHORD_MENU);
    CHECK(!playback_view.scrub.active);
    press_on_view(KEY_VOLUME_UP, KEY_GESTURE_REPEAT, 20, KEY_CHORD_MENU);
    press_on_view(KEY_VOLUME_DOWN, KEY_GESTURE_REPEAT, 20, KEY_CHORD_MENU);
    CHECK_EQUAL(42000, player_status(&unknown_length_player).position_ms);
    unknown_length_player.loaded = true;
    press_on_view(KEY_VOLUME_UP, KEY_GESTURE_REPEAT, 20, KEY_CHORD_MENU);
    press_on_view(KEY_VOLUME_DOWN, KEY_GESTURE_PRESS, 0, KEY_CHORD_MENU);
    CHECK_EQUAL(0, fake_hal_audio_seek_count());
}

static Player preview_player;

static void start_preview_view(int orientation, int size)
{
    start_passive_view();
    default_theme_set_text_size(&playback_theme, (TextSize)size);
    default_theme_set_orientation(&playback_theme, (Orientation)orientation);
    preview_player = (Player){.has_track = true, .current_token = 7};
    playback_view.config.player = &preview_player;
    playback_view.has_text = true;
    strcpy(playback_view.title, "Scrub preview");
    playback_view.scrub = (NowPlayingScrub){
        .started_ms = 5000, .base_ms = 2000, .duration_ms = 20000, .token = 7, .active = true};
}

static uint32_t rows_hash(int top, int height)
{
    uint32_t hash = 2166136261u;
    int width = playback_theme.metrics.screen_width;
    for (int y = top; y < top + height; y++) {
        for (int x = 0; x < width; x++) {
            hash = (hash ^ playback_pixels[y * width + x]) * 16777619u;
        }
    }
    return hash;
}

typedef struct DrawnRows {
    uint32_t bar;
    uint32_t times;
    uint32_t icon;
} DrawnRows;

static DrawnRows rows_drawn_at(uint32_t position_ms, uint32_t now_ms)
{
    Canvas canvas = canvas_make(playback_pixels, (Rect){0, 0, playback_theme.metrics.screen_width,
                                                        playback_theme.metrics.screen_height});
    canvas_fill_rect(&canvas, canvas.bounds, playback_theme.colors.background);
    draw_passive_view(position_ms, now_ms);
    NowPlayingFrame frame = now_playing_screen_frame(&playback_view, false);
    int line = frame.times.height;
    int padding = playback_theme.metrics.padding;
    uint32_t icon = 2166136261u;
    for (int y = frame.times.y; y < frame.times.y + line; y++) {
        for (int x = padding; x < padding + 12; x++) {
            icon =
                (icon ^ playback_pixels[y * playback_theme.metrics.screen_width + x]) * 16777619u;
        }
    }
    return (DrawnRows){rows_hash(frame.progress.y - 3, frame.progress.height + 6),
                       rows_hash(frame.times.y, line), icon};
}

static void queue_position_yields_to_long_times_in_portrait(void)
{
    start_passive_view();
    default_theme_set_text_size(&playback_theme, TEXT_SIZE_LARGE);
    playback_view.status.duration_ms = 3600000000u;
    playback_view.status.place = (PlayQueuePlace){.number = 123, .total = 543};
    uint32_t landscape = rows_drawn_at(1800000000u, 1000).times;
    playback_view.status.place.total = 0;
#if BOARD_INPUT_HAS_WHEEL
    CHECK(landscape != rows_drawn_at(1800000000u, 1000).times);
#else
    CHECK_EQUAL(landscape, rows_drawn_at(1800000000u, 1000).times);
#endif

    default_theme_set_orientation(&playback_theme, ORIENTATION_PORTRAIT);
    uint32_t portrait = rows_drawn_at(1800000000u, 1000).times;
    playback_view.status.place.total = 543;
    CHECK_EQUAL(portrait, rows_drawn_at(1800000000u, 1000).times);
}

static Color place_pixels[HAL_DISPLAY_LONG_SIDE * HAL_DISPLAY_SHORT_SIDE];

static int place_gap(uint32_t position_ms)
{
    NowPlayingFrame frame = now_playing_frame(&playback_theme, false);
    int width = playback_theme.metrics.screen_width;
    rows_drawn_at(position_ms, 1000);
    memcpy(place_pixels, playback_pixels, sizeof place_pixels);
    uint16_t total = playback_view.status.place.total;
    playback_view.status.place.total = 0;
    rows_drawn_at(position_ms, 1000);
    playback_view.status.place.total = total;
    int left = width;
    int right = -1;
    for (int y = frame.times.y; y < frame.times.y + frame.times.height; y++) {
        for (int x = 0; x < width; x++) {
            if (place_pixels[y * width + x] != playback_pixels[y * width + x]) {
                left = x < left ? x : left;
                right = x > right ? x : right;
            }
        }
    }
    if (right < 0) {
        return -1;
    }
    int gap = width;
    Color background = playback_theme.colors.background;
    for (int y = frame.times.y; y < frame.times.y + frame.times.height; y++) {
        for (int x = 0; x < width; x++) {
            if (playback_pixels[y * width + x] != background) {
                int distance = x < left ? left - x - 1 : x > right ? x - right - 1 : 0;
                gap = distance < gap ? distance : gap;
            }
        }
    }
    return gap;
}

static void the_queue_position_keeps_a_padding_from_the_times(void)
{
    static const uint32_t DURATIONS[] = {60000u, 600000u, 3600000u, 36000000u, 360000000u};
    static const uint16_t TOTALS[] = {9, 12, 88, 99, 123, 888, 999, 1234, 8888, 9999, 12345, 65535};
    int shown = 0;
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            start_passive_view();
            default_theme_set_text_size(&playback_theme, (TextSize)size);
            default_theme_set_orientation(&playback_theme, (Orientation)orientation);
            for (int length = 0; length < 5; length++) {
                for (int count = 0; count < 12; count++) {
                    playback_view.status.duration_ms = DURATIONS[length];
                    playback_view.status.place =
                        (PlayQueuePlace){.number = TOTALS[count], .total = TOTALS[count]};
                    int gap = place_gap(DURATIONS[length] / 3);
                    shown += gap >= 0;
                    CHECK(gap < 0 || gap >= playback_theme.metrics.padding - 2);
                }
            }
        }
    }
    CHECK(shown > 0);
}

static void volume_and_preview_temporarily_hide_the_queue_position(void)
{
    start_preview_view(ORIENTATION_LANDSCAPE, TEXT_SIZE_MEDIUM);
    playback_view.status.place = (PlayQueuePlace){.number = 2, .total = 3};
    uint32_t preview = rows_drawn_at(2000, 6000).times;
    playback_view.status.place.total = 0;
    CHECK_EQUAL(preview, rows_drawn_at(2000, 6000).times);

    playback_view.scrub.active = false;
    playback_view.feedback = NOW_PLAYING_FEEDBACK_VOLUME;
    playback_view.feedback_started_ms = 5900;
    uint32_t volume = rows_drawn_at(2000, 6000).times;
    playback_view.status.place.total = 3;
    CHECK_EQUAL(volume, rows_drawn_at(2000, 6000).times);
}

static bool drew_text(const char *text)
{
    for (int index = 0; index < text_spy_count(); index++) {
        if (strstr(text_spy_entry(index)->shown, text) != NULL) {
            return true;
        }
    }
    return false;
}

static void an_empty_now_playing_never_draws_a_stale_play_badge(void)
{
    start_passive_view();
    playback_view.status = (PlayerStatus){.state = PLAYER_IDLE};
    draw_passive_view(0, 1000);
    memcpy(previous_pixels, playback_pixels, sizeof playback_pixels);
    playback_view.status.state = PLAYER_PAUSED;
    playback_view.feedback = NOW_PLAYING_FEEDBACK_PLAY;
    playback_view.feedback_started_ms = 1000;
    text_spy_reset();
    draw_passive_view(0, 1100);
    CHECK(drew_text(i18n_text(STR_NOTHING_PLAYING)));
    CHECK(memcmp(previous_pixels, playback_pixels, sizeof playback_pixels) == 0);
}

#if !BOARD_INPUT_HAS_WHEEL
static bool drew_exact(const char *text)
{
    for (int index = 0; index < text_spy_count(); index++) {
        if (strcmp(text_spy_entry(index)->shown, text) == 0) {
            return true;
        }
    }
    return false;
}
#endif

static uint32_t cue_hash(void)
{
    draw_passive_view(2000, 1000);
    Rect cue = now_playing_frame(&playback_theme, false).cue;
    return rows_hash(cue.y, cue.height);
}

static void shortcut_cue_respects_the_available_controls(void)
{
    start_passive_view();
    uint32_t no_shortcut = cue_hash();
    Screen shortcut = {0};
#if BOARD_INPUT_HAS_WHEEL
    playback_view.config.quick_settings = &shortcut;
    CHECK(no_shortcut != cue_hash());
    playback_settings.long_press_action = 1;
    CHECK(no_shortcut != cue_hash());
    playback_view.status.state = PLAYER_PLAYING;
    text_spy_reset();
    draw_passive_view(2000, 6000);
    CHECK(!drew_text(i18n_text(STR_SIDE_KEY)));
    CHECK_EQUAL(0, now_playing_screen_frame(&playback_view, false).cue.height);
    playback_view.status.state = PLAYER_PAUSED;
    text_spy_reset();
    draw_passive_view(2000, 6000);
    CHECK(drew_text(i18n_text(STR_SIDE_KEY)));
#else
    playback_view.config.lyrics = &shortcut;
    text_spy_reset();
    CHECK(no_shortcut != cue_hash());
    CHECK(drew_exact(i18n_text(STR_CHIP_HOLD_MENU)));
    CHECK(!drew_exact(i18n_text(STR_CHIP_MENU)));

    playback_view.config.quick_settings = &shortcut;
    text_spy_reset();
    CHECK(no_shortcut != cue_hash());
    CHECK(BOARD_COMPACT_DISPLAY || drew_exact(i18n_text(STR_CHIP_MENU)));
    CHECK(drew_exact(i18n_text(STR_CHIP_HOLD_MENU)));

    playback_settings.long_press_action = 1;
    text_spy_reset();
    CHECK(no_shortcut != cue_hash());
    CHECK(drew_exact(i18n_text(STR_CHIP_MENU)));
    CHECK(!drew_exact(i18n_text(STR_CHIP_HOLD_MENU)));

    playback_settings.button_actions[PLAYBACK_MENU_TAP] = BUTTON_ACTION_NONE;
    CHECK_EQUAL(no_shortcut, cue_hash());
#endif
}

static void hiding_button_hints_reclaims_cue_space_unless_playback_modes_are_active(void)
{
    static Screen shortcut;
    start_passive_view();
    playback_view.config.lyrics = &shortcut;
    playback_view.config.quick_settings = &shortcut;
    NowPlayingFrame with_hints = now_playing_screen_frame(&playback_view, false);
    playback_theme.hide_hints = true;
    CHECK(now_playing_hides_cue(&playback_view));
    NowPlayingFrame no_hints = now_playing_screen_frame(&playback_view, false);
    bool merged = with_hints.cue.y == with_hints.times.y;
    CHECK_EQUAL(merged ? with_hints.cue.height : 0, no_hints.cue.height);
    CHECK_EQUAL(!merged, no_hints.progress.y > with_hints.progress.y);
    text_spy_reset();
    draw_passive_view(2000, 1000);
    CHECK(!drew_text(i18n_text(STR_QUICK_SETTINGS)));
    CHECK(!drew_text(i18n_text(STR_HINT_SHOW_LYRICS)));

    playback_view.status.repeat = REPEAT_ONE;
    if (BOARD_OPEN_REEL) {
        CHECK(now_playing_hides_cue(&playback_view));
        playback_view.status.ab_repeat = 2;
    }
    CHECK(!now_playing_hides_cue(&playback_view));
    NowPlayingFrame with_mode = now_playing_screen_frame(&playback_view, false);
    CHECK_EQUAL(with_hints.cue.height, with_mode.cue.height);
    text_spy_reset();
    draw_passive_view(2000, 1000);
    CHECK(drew_text(i18n_text(BOARD_OPEN_REEL ? STR_AB_LOOP : STR_REPEAT_ONE)));
}

static void start_neo_repeat_view(NowPlayingStyle style, Orientation orientation)
{
    start_passive_view();
    default_theme_set_orientation(&playback_theme, orientation);
    playback_theme.hide_hints = true;
    settings_set_now_playing_style(&playback_settings, style);
    playback_settings.status_items |= SETTINGS_STATUS_REPEAT;
    if (style == NOW_PLAYING_CASSETTE) {
        playback_view.config.cassette_draw = cassette_now_playing_draw;
    } else if (settings_now_playing_uses_scope(style)) {
        playback_view.config.cassette_draw = scope_now_playing_draw;
    } else if (settings_now_playing_uses_stage(style)) {
        playback_view.config.cassette_draw = meter_now_playing_draw;
    }
    now_playing_screen_attach(&playback_view);
    CHECK_EQUAL(style == NOW_PLAYING_EDGE_TO_EDGE, playback_view.screen.full_screen);
}

static void neo_keeps_repeat_out_of_the_footer_in_every_player_style(void)
{
    if (!BOARD_OPEN_REEL) {
        return;
    }
    for (int show_repeat = 0; show_repeat < 2; show_repeat++) {
        for (int style = 0; style < NOW_PLAYING_STYLE_COUNT; style++) {
            for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
                start_neo_repeat_view((NowPlayingStyle)style, (Orientation)orientation);
                if (!show_repeat) {
                    playback_settings.status_items &= ~SETTINGS_STATUS_REPEAT;
                }
                for (int repeat = REPEAT_ONE; repeat < REPEAT_MODE_COUNT; repeat++) {
                    playback_view.status.repeat = (RepeatMode)repeat;
                    text_spy_reset();
                    draw_passive_view(2000, 1000);
                    CHECK(now_playing_hides_cue(&playback_view));
                    CHECK(!drew_text(i18n_text(STR_REPEAT_ONE)));
                    CHECK(!drew_text(i18n_text(STR_REPEAT_ALL)));
                }
            }
        }
    }
}

static void tape_and_a_b_status_keep_the_playback_modes_visible(void)
{
    start_preview_view(ORIENTATION_LANDSCAPE, TEXT_SIZE_MEDIUM);
    playback_view.scrub.active = false;
    preview_player.cassette.active = true;
    playback_view.status.place = (PlayQueuePlace){.number = 2, .total = 3};
    uint32_t tape = cue_hash();
    playback_view.status.repeat = REPEAT_ONE;
    playback_settings.playback_speed = SETTINGS_SPEED_NORMAL + 1;
    CHECK(tape != cue_hash());

    playback_view.status.ab_repeat = 2;
    uint32_t combined = cue_hash();
    preview_player.cassette.active = false;
    CHECK(combined != cue_hash());
    playback_view.status.repeat = REPEAT_OFF;
    playback_settings.playback_speed = SETTINGS_SPEED_NORMAL;
    CHECK(combined != cue_hash());
}

static bool rows_equal(DrawnRows left, DrawnRows right)
{
    return left.bar == right.bar && left.times == right.times && left.icon == right.icon;
}

static DrawnRows preview_drawn(uint32_t base_ms, uint32_t real_ms, uint32_t now_ms)
{
    playback_view.scrub.base_ms = base_ms;
    return rows_drawn_at(real_ms, now_ms);
}

static void the_progress_bar_and_time_follow_the_preview_target(void)
{
    start_preview_view(0, TEXT_SIZE_MEDIUM);
    DrawnRows moved = preview_drawn(2000, 2000, 6000);
    CHECK(rows_equal(preview_drawn(4000, 9000, 5000), moved));
    CHECK(!rows_equal(preview_drawn(2000, 2000, 5000), moved));
}

static void the_preview_is_labelled_and_keeps_the_play_state(void)
{
    start_preview_view(0, TEXT_SIZE_MEDIUM);
    DrawnRows preview = preview_drawn(4000, 4000, 5000);
    playback_view.scrub.active = false;
    DrawnRows plain = rows_drawn_at(4000, 5000);
    CHECK(preview.bar != plain.bar);
    CHECK(preview.times != plain.times);
    CHECK_EQUAL(plain.icon, preview.icon);
}

static void a_preview_from_another_track_shows_the_real_position(void)
{
    start_preview_view(0, TEXT_SIZE_MEDIUM);
    preview_player.current_token = 8;
    DrawnRows stale = rows_drawn_at(2000, 6000);
    playback_view.scrub.active = false;
    CHECK(rows_equal(rows_drawn_at(2000, 6000), stale));
}

static void the_preview_wins_over_the_volume_bar(void)
{
    start_preview_view(0, TEXT_SIZE_MEDIUM);
    DrawnRows preview = rows_drawn_at(2000, 6000);
    playback_view.feedback = NOW_PLAYING_FEEDBACK_VOLUME;
    playback_view.feedback_started_ms = 5900;
    CHECK(rows_equal(rows_drawn_at(2000, 6000), preview));
}

static void the_preview_is_drawn_in_every_text_size_and_orientation(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            start_preview_view(orientation, size);
            Canvas canvas =
                canvas_make(playback_pixels, (Rect){0, 0, playback_theme.metrics.screen_width,
                                                    playback_theme.metrics.screen_height});
            DrawnRows moved = preview_drawn(2000, 2000, 6000);
            screen_snapshot_write(&canvas, "scrub-preview", orientation * 3 + size);
            CHECK(rows_equal(preview_drawn(4000, 9000, 5000), moved));
        }
    }
}

static Toast scrub_toast;

static void scrubbing_an_unknown_length_says_so(void)
{
    start_unknown_length_view();
    scrub_toast = (Toast){0};
    playback_view.config.toast = &scrub_toast;
    press_on_view(KEY_VOLUME_UP, KEY_GESTURE_LONG_PRESS, 0, KEY_CHORD_MENU);
    CHECK(!playback_view.scrub.active);
    CHECK(scrub_toast.visible && strcmp("Length unknown", scrub_toast.text) == 0);
    scrub_toast = (Toast){0};
    press_on_view(KEY_VOLUME_DOWN, KEY_GESTURE_PRESS, 0, KEY_CHORD_MENU);
    CHECK(scrub_toast.visible && strcmp("Length unknown", scrub_toast.text) == 0);
    CHECK_EQUAL(0, fake_hal_audio_seek_count());
}

static CoverCache artwork_cache;
static Player artwork_player;

static void fill_cover(Color color)
{
    for (size_t index = 0; index < COVER_FULL_PIXELS; index++) {
        artwork_cache.full[index] = color;
    }
}

static void start_adaptive_view(AppearanceTheme appearance)
{
    start_passive_view();
    default_theme_set_appearance(&playback_theme, appearance);
    settings_set_now_playing_style(&playback_settings, NOW_PLAYING_EDGE_TO_EDGE);
    now_playing_screen_attach(&playback_view);
    artwork_cache.full_album = 0;
    artwork_cache.full_record = 1;
    artwork_cache.full_state = COVER_LOADED;
    artwork_player =
        (Player){.library = &preview_library, .has_track = true, .state = PLAYER_PLAYING};
    playback_view.config.player = &artwork_player;
    playback_view.config.covers = &artwork_cache;
    playback_view.has_text = true;
}

static double linear_channel(double channel)
{
    return channel <= 0.04045 ? channel / 12.92 : pow((channel + 0.055) / 1.055, 2.4);
}

static double luminance(Color color)
{
    return 0.2126 * linear_channel((color >> 11) / 31.0) +
           0.7152 * linear_channel((color >> 5 & 63) / 63.0) +
           0.0722 * linear_channel((color & 31) / 31.0);
}

static double contrast(Color first, Color second)
{
    double a = luminance(first) + 0.05;
    double b = luminance(second) + 0.05;
    return a > b ? a / b : b / a;
}

static void paused_playhead_starts_flush_until_the_fill_clears_its_collar(void)
{
    start_passive_view();
    playback_view.status.state = PLAYER_PAUSED;
    Rect bar = now_playing_screen_frame(&playback_view, false).progress;
    playback_view.status.duration_ms = (uint32_t)bar.width * 100;
    int row = (bar.y + bar.height / 2) * playback_theme.metrics.screen_width + bar.x;
    int wide = BOARD_OPEN_REEL ? 3 : 2;
    int gap = BOARD_OPEN_REEL && bar.height == 4;
    for (int filled = 0; filled <= 2 * wide + gap; filled++) {
        draw_passive_view((uint32_t)filled * 100, 1000);
        CHECK_EQUAL(playback_theme.colors.text, playback_pixels[row]);
        CHECK_EQUAL(playback_pixels[row + bar.width - 1], playback_pixels[row + wide + gap]);
    }
    draw_passive_view(10000, 1001);
    CHECK(playback_pixels[row] != playback_theme.colors.text);
}

static void unplayed_track_stays_visible_on_every_palette_and_tinted_sleeves(void)
{
    static const Color FIELDS[] = {COLOR_RGB(96, 12, 208), COLOR_RGB(248, 212, 16)};
    for (int index = 0; index < APPEARANCE_THEME_COUNT + 2; index++) {
        start_passive_view();
        if (index < APPEARANCE_THEME_COUNT) {
            default_theme_set_appearance(&playback_theme, (AppearanceTheme)index);
        } else {
            default_theme_set_appearance(&playback_theme, APPEARANCE_SLEEVE);
            fill_cover(FIELDS[index - APPEARANCE_THEME_COUNT]);
            ThemeColors base = playback_theme.colors;
            Image image = {artwork_cache.full, COVER_FULL_SIZE, COVER_FULL_SIZE};
            CHECK(cover_tint_pick(&image, &base, &playback_theme.colors));
        }
        draw_passive_view(1000, 1000);
        Rect bar = now_playing_screen_frame(&playback_view, false).progress;
        int row = (bar.y + bar.height / 2) * playback_theme.metrics.screen_width + bar.x;
        Color track = playback_pixels[row + bar.width - 1];
        CHECK(contrast(track, playback_theme.colors.background) >= (BOARD_OPEN_REEL ? 3.1 : 2.45));
        CHECK(contrast(playback_pixels[row], track) >= (BOARD_OPEN_REEL ? 3.0 : 3.3));
    }
}

static void full_cover_changes_only_the_header_icon(Rect icon)
{
    int changed = 0;
    int width = playback_theme.metrics.screen_width;
    for (int y = 0; y < playback_theme.metrics.screen_height; y++) {
        for (int x = 0; x < width; x++) {
            int pixel = y * width + x;
            if (previous_pixels[pixel] != playback_pixels[pixel]) {
                CHECK(x >= icon.x && x < icon.x + icon.width);
                CHECK(y >= icon.y && y < icon.y + icon.height);
                changed++;
            }
        }
    }
    CHECK(changed > 0);
    memcpy(previous_pixels, playback_pixels, sizeof playback_pixels);
}

static void full_cover_keeps_play_state_and_modes_outside_the_art(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        start_passive_view();
        default_theme_set_appearance(&playback_theme, APPEARANCE_GRAPHITE);
        default_theme_set_orientation(&playback_theme, (Orientation)orientation);
        default_theme_set_text_size(&playback_theme, TEXT_SIZE_LARGE);
        settings_set_now_playing_style(&playback_settings, NOW_PLAYING_EDGE_TO_EDGE);
        now_playing_screen_attach(&playback_view);
        strcpy(playback_view.title, "The Long Night Across The Mountains");
        strcpy(playback_view.artist, "Kaito");
        playback_view.status.duration_ms = 2598000;
        playback_settings.status_items &= ~SETTINGS_STATUS_REPEAT;
        NowPlayingFrame frame = now_playing_edge_to_edge_frame(&playback_theme, true);
        int x = frame.column.x;
        int y = frame.art.y > 0 ? 0 : frame.column.y - 23;
        draw_passive_view(1856000, 1000);
        memcpy(previous_pixels, playback_pixels, sizeof playback_pixels);
        playback_view.status.repeat = REPEAT_ALL;
        text_spy_reset();
        draw_passive_view(1856000, 1000);
        CHECK(now_playing_hides_cue(&playback_view));
        CHECK(!drew_text(i18n_text(STR_REPEAT_ALL)));
        CHECK(drew_text("30:56"));
        if (BOARD_OPEN_REEL) {
            full_cover_changes_only_the_header_icon((Rect){x + 12, y, 16, 22});
            playback_settings.status_items |= SETTINGS_STATUS_REPEAT;
            draw_passive_view(1856000, 1000);
            CHECK_EQUAL(0, memcmp(previous_pixels, playback_pixels, sizeof playback_pixels));
        } else {
            CHECK_EQUAL(0, memcmp(previous_pixels, playback_pixels, sizeof playback_pixels));
            playback_settings.status_items |= SETTINGS_STATUS_REPEAT;
            draw_passive_view(1856000, 1000);
            full_cover_changes_only_the_header_icon((Rect){x + 12, y, 16, 22});
        }
        playback_view.status.repeat = REPEAT_ONE;
        draw_passive_view(1856000, 1000);
        full_cover_changes_only_the_header_icon((Rect){x + 28, y, 10, 22});
        playback_view.status.state = PLAYER_PAUSED;
        draw_passive_view(1856000, 1000);
        full_cover_changes_only_the_header_icon((Rect){x, y, 12, 22});
        Canvas canvas =
            canvas_make(playback_pixels, (Rect){0, 0, playback_theme.metrics.screen_width,
                                                playback_theme.metrics.screen_height});
        screen_snapshot_write(&canvas, "cover-modes", orientation);
        playback_settings.playback_speed = SETTINGS_SPEED_NORMAL + 1;
        playback_settings.equalizer = EQUALIZER_RETRO;
        text_spy_reset();
        draw_passive_view(1856000, 1000);
        CHECK(!drew_text(i18n_text(STR_REPEAT_ONE)));
        CHECK(drew_text(i18n_text(SETTINGS_SPEED_LABELS[playback_settings.playback_speed])));
        CHECK(!drew_text("EQ Retro"));
        playback_settings.playback_speed = SETTINGS_SPEED_NORMAL;
        playback_view.status.ab_repeat = 2;
        text_spy_reset();
        draw_passive_view(1856000, 1000);
        CHECK(drew_text(i18n_text(STR_AB_LOOP)));
    }
}

static void portrait_cover_gives_the_album_and_the_quality_their_own_rows(void)
{
    if (!BOARD_OPEN_REEL) {
        return;
    }
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        start_passive_view();
        default_theme_set_appearance(&playback_theme, APPEARANCE_SLEEVE);
        default_theme_set_text_size(&playback_theme, (TextSize)size);
        default_theme_set_orientation(&playback_theme, ORIENTATION_PORTRAIT);
        settings_set_now_playing_style(&playback_settings, NOW_PLAYING_COVER);
        now_playing_screen_attach(&playback_view);
        playback_view.status.format = HI_RES_FLAC;
        strcpy(playback_view.title, "Studio Demo Tape 04");
        strcpy(playback_view.artist, "Analog Bench");
        strcpy(playback_view.album, "Unfinished Sessions");
        text_spy_reset();
        marquee_watch_start();
        draw_passive_view(4000, 9000);
        CHECK(drew_text("Unfinished Sessions"));
        CHECK(drew_text("FLAC 24/96 \xC2\xB7 2,304 kbps"));
        CHECK_EQUAL(MARQUEE_STILL, marquee_watch_wait_ms());
        CHECK(board_cover_title(&playback_theme) != board_cover_artist(&playback_theme));
        CHECK(contrast(playback_theme.colors.text_tertiary, playback_theme.colors.background) >=
              4.5);
        strcpy(playback_view.title, "The Long Night Across the Northern Archipelagos");
        text_spy_reset();
        draw_passive_view(4000, 1000);
        CHECK_EQUAL(size == TEXT_SIZE_LARGE, drew_text("Across the Norther"));
        CHECK(drew_text("FLAC 24/96 \xC2\xB7 2,304 kbps"));
    }
}

static Color cover_ink(int offset)
{
    if (BOARD_OPEN_REEL) {
        return now_playing_cover_accent(&playback_view, offset != 0);
    }
    return playback_pixels[10 * playback_theme.metrics.screen_width + HAL_DISPLAY_SHORT_SIDE +
                           offset];
}

static void adaptive_cover_accents_keep_the_art_hue_and_contrast(void)
{
    static const AppearanceTheme THEMES[] = {APPEARANCE_NEON_NOIR, APPEARANCE_CLASSIC};
    static const Color COVERS[] = {COLOR_RGB(220, 100, 8), COLOR_RGB(12, 72, 210)};
    for (size_t theme = 0; theme < sizeof THEMES / sizeof THEMES[0]; theme++) {
        start_adaptive_view(THEMES[theme]);
        Color bg = playback_theme.colors.background;
        for (size_t art = 0; art < sizeof COVERS / sizeof COVERS[0]; art++) {
            fill_cover(COVERS[art]);
            artwork_cache.full_record++;
            playback_view.screen.update(&playback_view, 1000);
            draw_passive_view(1000, 1000);
            Color primary = cover_ink(0);
            Color secondary = cover_ink(1);
            CHECK(primary != playback_theme.colors.accent);
            CHECK(primary != secondary);
            CHECK(contrast(primary, bg) >= 8.0);
            CHECK(contrast(secondary, bg) >= 4.5);
            CHECK(((primary >> 11) > (primary & 31)) == (art == 0));
            CHECK(((secondary >> 11) > (secondary & 31)) != (art == 0));
        }
    }
}

static void monochrome_and_missing_covers_use_the_theme_accents(void)
{
    static const AppearanceTheme THEMES[] = {APPEARANCE_NEON_NOIR, APPEARANCE_CLASSIC};
    for (size_t theme = 0; theme < sizeof THEMES / sizeof THEMES[0]; theme++) {
        start_adaptive_view(THEMES[theme]);
        fill_cover(COLOR_RGB(220, 100, 8));
        playback_view.screen.update(&playback_view, 1000);
        draw_passive_view(1000, 1000);
        CHECK(cover_ink(0) != playback_theme.colors.accent);
        for (size_t index = 0; index < COVER_FULL_PIXELS; index++) {
            uint8_t gray = (uint8_t)index;
            artwork_cache.full[index] = COLOR_RGB(gray, gray, gray);
        }
        artwork_cache.full_record++;
        playback_view.screen.update(&playback_view, 1001);
        draw_passive_view(1000, 1001);
        CHECK_EQUAL(playback_theme.colors.accent, cover_ink(0));
        CHECK_EQUAL(playback_theme.colors.accent_alt, cover_ink(1));
        fill_cover(COLOR_RGB(255, 215, 207));
        artwork_cache.full_record++;
        playback_view.screen.update(&playback_view, 1002);
        draw_passive_view(1000, 1002);
        CHECK_EQUAL(playback_theme.colors.accent, cover_ink(0));
        fill_cover(COLOR_RGB(48, 8, 0));
        artwork_cache.full_record++;
        playback_view.screen.update(&playback_view, 1003);
        draw_passive_view(1000, 1003);
        CHECK_EQUAL(playback_theme.colors.accent, cover_ink(0));
        fill_cover(COLOR_RGB(220, 100, 8));
        artwork_cache.full_record++;
        playback_view.screen.update(&playback_view, 1004);
        artwork_cache.full_state = COVER_MISSING;
        playback_view.screen.update(&playback_view, 1005);
        draw_passive_view(1000, 1005);
        CHECK_EQUAL(playback_theme.colors.accent, cover_ink(0));
        CHECK_EQUAL(playback_theme.colors.accent_alt, cover_ink(1));
    }
}

static void standard_cover_reuses_the_palette_and_updates_it_when_the_theme_changes(void)
{
    start_adaptive_view(APPEARANCE_NEON_NOIR);
    fill_cover(COLOR_RGB(220, 100, 8));
    playback_view.screen.update(&playback_view, 1000);
    draw_passive_view(1000, 1000);
    Color active = cover_ink(0);
    settings_set_now_playing_style(&playback_settings, NOW_PLAYING_COVER);
    now_playing_screen_attach(&playback_view);
    playback_view.screen.update(&playback_view, 1001);
    Rect bar = now_playing_frame(&playback_theme, false).progress;
    int pixel = bar.y * playback_theme.metrics.screen_width + bar.x + 1;
    playback_view.status.duration_ms = 20000;
    draw_passive_view(10000, 1001);
    CHECK_EQUAL(active, playback_pixels[pixel]);
    playback_view.status.state = PLAYER_PAUSED;
    draw_passive_view(10000, 1002);
    CHECK_EQUAL(active, playback_pixels[pixel]);
    default_theme_set_appearance(&playback_theme, APPEARANCE_CLASSIC);
    playback_view.screen.update(&playback_view, 1003);
    playback_view.status.duration_ms = 20000;
    draw_passive_view(10000, 1003);
    CHECK(active != playback_pixels[pixel]);
    CHECK(contrast(playback_pixels[pixel], playback_theme.colors.background) >= 5.0);
}

static void load_artwork(void)
{
    for (size_t index = 0; index < COVER_FULL_PIXELS; index++) {
        artwork_cache.full[index] = COLOR_RGB(240, 160, 40);
    }
    artwork_cache.full[0] = COLOR_RGB(0, 0, 0);
    artwork_cache.full[1] = COLOR_RGB(255, 0, 0);
    artwork_cache.full[COVER_FULL_SIZE] = COLOR_RGB(0, 255, 0);
    artwork_cache.full[COVER_FULL_SIZE + 1] = COLOR_RGB(0, 0, 255);
    for (int y = 0; y < 2; y++) {
        for (int x = 0; x < 2; x++) {
            int top = y * COVER_FULL_SIZE;
            int bottom = COVER_FULL_PIXELS - COVER_FULL_SIZE - top;
            int right = COVER_FULL_SIZE - 1 - x;
            artwork_cache.full[top + right] = COLOR_RGB(255, 255, 0);
            artwork_cache.full[bottom + x] = COLOR_RGB(255, 0, 255);
            artwork_cache.full[bottom + right] = COLOR_RGB(0, 255, 255);
        }
    }
    artwork_cache.full_state = COVER_LOADED;
}

static void check_artwork_corners(const Canvas *canvas, Rect art)
{
    int right = art.x + art.width - 1;
    int bottom = art.y + art.height - 1;
    CHECK_EQUAL(art.width, art.height);
    CHECK_EQUAL(COLOR_RGB(0, 0, 0), canvas_pixel_at(canvas, art.x, art.y));
    CHECK_EQUAL(COLOR_RGB(255, 255, 0), canvas_pixel_at(canvas, right, art.y));
    CHECK_EQUAL(COLOR_RGB(255, 0, 255), canvas_pixel_at(canvas, art.x, bottom));
    CHECK_EQUAL(COLOR_RGB(0, 255, 255), canvas_pixel_at(canvas, right, bottom));
}

static void artwork_stays_square_and_blends_both_axes_only_when_enlarged(void)
{
    load_artwork();
    for (int orientation = ORIENTATION_LANDSCAPE; orientation <= ORIENTATION_PORTRAIT;
         orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            start_passive_view();
            default_theme_set_text_size(&playback_theme, (TextSize)size);
            default_theme_set_orientation(&playback_theme, (Orientation)orientation);
            playback_view.config.covers = &artwork_cache;
            playback_view.has_text = true;
            Canvas canvas =
                canvas_make(playback_pixels, (Rect){0, 0, playback_theme.metrics.screen_width,
                                                    playback_theme.metrics.screen_height});
            playback_view.screen.draw(&playback_view, &canvas);
            Rect art = now_playing_frame(&playback_theme, false).art;
            check_artwork_corners(&canvas, art);
            Color interior = COLOR_RGB(0, 0, 255);
            if (BOARD_OPEN_REEL) {
                CHECK(art.width > COVER_FULL_SIZE);
                Color sample = canvas_pixel_at(&canvas, art.x + 1, art.y + 1);
                CHECK((sample >> 11) && (sample & 31) && (sample & 0x7e0));
                continue;
            } else if (BOARD_COMPACT_DISPLAY) {
                CHECK(art.width <= COVER_FULL_SIZE);
            } else if (orientation_is_portrait((Orientation)orientation)) {
                CHECK(art.width > COVER_FULL_SIZE);
                interior = size == TEXT_SIZE_LARGE ? COLOR_RGB(56, 56, 80) : COLOR_RGB(48, 56, 32);
            } else {
                CHECK_EQUAL(COVER_FULL_SIZE, art.width);
            }
            CHECK_EQUAL(interior, canvas_pixel_at(&canvas, art.x + 1, art.y + 1));
        }
    }
}

static void portrait_titles_that_fit_two_lines_stay_readable_without_scrolling(void)
{
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        start_passive_view();
        default_theme_set_text_size(&playback_theme, (TextSize)size);
        default_theme_set_orientation(&playback_theme, ORIENTATION_PORTRAIT);
        strcpy(playback_view.title, "Night Transmission");
        Canvas canvas =
            canvas_make(playback_pixels, (Rect){0, 0, playback_theme.metrics.screen_width,
                                                playback_theme.metrics.screen_height});
        playback_view.now_ms = 1000;
        playback_view.screen.draw(&playback_view, &canvas);
        memcpy(previous_pixels, playback_pixels, sizeof playback_pixels);
        playback_view.now_ms = 1800;
        playback_view.screen.draw(&playback_view, &canvas);
        CHECK(memcmp(previous_pixels, playback_pixels, sizeof playback_pixels) == 0);
    }
}

static void fine_volume_keys_show_each_half_step(void)
{
    static Player player;
    start_passive_view();
    player = (Player){.wired_steps = 36};
    playback_settings.fine_volume = true;
    playback_view.config.player = &player;
    now_playing_player_command(&playback_view, NOW_PLAYING_VOLUME_UP, 950);
    CHECK(fake_hal_volume_half());
    playback_view.status.volume_steps = player.wired_steps;
    playback_view.feedback = NOW_PLAYING_FEEDBACK_VOLUME;
    playback_view.feedback_started_ms = 950;
    text_spy_reset();
    draw_passive_view(1000, 1000);
    CHECK(drew_text("18.5"));
    now_playing_player_command(&playback_view, NOW_PLAYING_VOLUME_UP, 1050);
    CHECK(!fake_hal_volume_half());
    CHECK_EQUAL(19, fake_hal_audio_volume());
}

static void large_volume_keys_move_two_levels(void)
{
    static Player player;
    start_passive_view();
    player = (Player){.wired_steps = 36};
    playback_settings.large_volume = true;
    playback_view.config.player = &player;
    now_playing_player_command(&playback_view, NOW_PLAYING_VOLUME_UP, 950);
    CHECK_EQUAL(20, fake_hal_audio_volume());
    now_playing_player_command(&playback_view, NOW_PLAYING_VOLUME_DOWN, 1050);
    now_playing_player_command(&playback_view, NOW_PLAYING_VOLUME_DOWN, 1150);
    CHECK_EQUAL(16, fake_hal_audio_volume());
    CHECK(!fake_hal_volume_half());
}

static void full_cover_keeps_track_metadata_at_all_text_sizes(void)
{
    for (int orientation = ORIENTATION_LANDSCAPE; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            start_passive_view();
            default_theme_set_text_size(&playback_theme, (TextSize)size);
            default_theme_set_orientation(&playback_theme, (Orientation)orientation);
            settings_set_now_playing_style(&playback_settings, NOW_PLAYING_EDGE_TO_EDGE);
            now_playing_screen_attach(&playback_view);
            strcpy(playback_view.title, "Long Song Title");
            strcpy(playback_view.artist, "Artist");
            text_spy_reset();
            draw_passive_view(1000, 1000);
            CHECK(drew_text("Long"));
            CHECK(drew_text("Artist"));
        }
    }
}

static void full_cover_keeps_only_essential_text_during_playback_and_pause(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        start_passive_view();
        default_theme_set_orientation(&playback_theme, (Orientation)orientation);
        settings_set_now_playing_style(&playback_settings, NOW_PLAYING_EDGE_TO_EDGE);
        now_playing_screen_attach(&playback_view);
        playback_view.status.place = (PlayQueuePlace){.number = 4, .total = 10};
        playback_view.status.format = HI_RES_FLAC;
        playback_view.status.format.sample_rate = 44100;
        strcpy(playback_view.title, "Bass Coast Sunrise 2024");
        strcpy(playback_view.album, "Hidden Album");
        strcpy(playback_view.artist, "Alex Moon");
        for (int paused = 0; paused <= 1; paused++) {
            playback_view.status.state = paused ? PLAYER_PAUSED : PLAYER_PLAYING;
            text_spy_reset();
            draw_passive_view(1000, 1000);
            CHECK(drew_text("Bass"));
            CHECK(drew_text("Alex"));
            CHECK(drew_text("0:01"));
            CHECK(!drew_text("Hidden"));
            CHECK(!drew_text("4 / 10"));
            CHECK(!drew_text("FLAC"));
            CHECK(!drew_text("24-bit"));
            CHECK(!drew_text("44.1"));
        }
    }
}

static void portrait_now_playing_shows_the_sample_rate_and_lyrics_shortcut(void)
{
    static Screen lyrics;
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        start_passive_view();
        default_theme_set_text_size(&playback_theme, (TextSize)size);
        default_theme_set_orientation(&playback_theme, ORIENTATION_PORTRAIT);
        playback_view.config.lyrics = &lyrics;
        playback_view.config.quick_settings = &lyrics;
        playback_view.status.format = HI_RES_FLAC;
        playback_view.status.format.sample_rate = 44100;
        strcpy(playback_view.title, "Song");
        strcpy(playback_view.artist, "Artist");
        strcpy(playback_view.album, "Album");
        text_spy_reset();
        marquee_watch_start();
        draw_passive_view(1000, 1000);
        CHECK(drew_text("FLAC"));
        if (BOARD_OPEN_REEL) {
            CHECK(drew_text("FLAC 24/44.1"));
        } else {
            CHECK(drew_text("24-bit"));
            CHECK(drew_text("44.1 kHz"));
        }
        CHECK_EQUAL(MARQUEE_STILL, marquee_watch_wait_ms());
#if BOARD_INPUT_HAS_WHEEL
        CHECK(drew_text(i18n_text(STR_SIDE_KEY)));
        CHECK(drew_text(i18n_text(STR_QUICK_SETTINGS_SHORT)) ||
              drew_text(i18n_text(STR_QUICK_SETTINGS)));
#else
        CHECK(drew_text(i18n_text(STR_CHIP_HOLD_MENU)));
        CHECK(drew_text(i18n_text(STR_LYRICS)) || drew_text(i18n_text(STR_HINT_SHOW_LYRICS)));
#endif
    }
}

static void start_long_portrait_song(int layout)
{
    start_passive_view();
    default_theme_set_text_size(&playback_theme, (TextSize)(layout % TEXT_SIZE_COUNT));
    default_theme_set_orientation(&playback_theme, ORIENTATION_PORTRAIT);
    if (layout >= 2 * TEXT_SIZE_COUNT) {
        settings_set_now_playing_style(&playback_settings, NOW_PLAYING_VU);
        playback_view.config.cassette_draw = meter_now_playing_draw;
    } else if (layout >= TEXT_SIZE_COUNT) {
        default_theme_set_appearance(&playback_theme, APPEARANCE_SLEEVE);
    }
    playback_view.status.format = HI_RES_FLAC;
    playback_view.status.format.sample_rate = 96000;
    strcpy(playback_view.title, "Night Transmission From The Coast");
    strcpy(playback_view.artist, "The Extraordinary Orchestra");
    strcpy(playback_view.album, "Signal");
}

static void portrait_keeps_the_album_and_sample_rate_below_long_names(void)
{
    for (int layout = 0; layout < 3 * TEXT_SIZE_COUNT; layout++) {
        start_long_portrait_song(layout);
        text_spy_reset();
        draw_passive_view(1000, 1000);
        CHECK(drew_text("Night"));
        CHECK(drew_text("The Extraordinary"));
        CHECK(drew_text("Signal"));
        CHECK(drew_text("FLAC"));
        CHECK(drew_text("96"));
    }
}

static void portrait_names_the_album_once_when_it_matches_the_title(void)
{
    start_passive_view();
    default_theme_set_appearance(&playback_theme, APPEARANCE_SLEEVE);
    default_theme_set_orientation(&playback_theme, ORIENTATION_PORTRAIT);
    strcpy(playback_view.title, "Palm Mall");
    strcpy(playback_view.artist, "Cedar");
    strcpy(playback_view.album, "Palm Mall");
    text_spy_reset();
    draw_passive_view(1000, 1000);
    CHECK(drew_text("Cedar"));
    CHECK(!drew_text("Cedar \xC2\xB7 Palm Mall"));
}

static void landscape_now_playing_shows_the_audio_format_in_at_most_two_lines(void)
{
    start_passive_view();
    default_theme_set_orientation(&playback_theme, ORIENTATION_LANDSCAPE);
    playback_view.status.format = HI_RES_FLAC;
    playback_view.status.format.sample_rate = 44100;
    playback_settings.equalizer = EQUALIZER_RETRO;
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_BALANCED);
    strcpy(playback_view.title, "Song");
    strcpy(playback_view.artist, "Artist");
    strcpy(playback_view.album, "Album");
    text_spy_reset();
    draw_passive_view(1000, 1000);
    if (BOARD_OPEN_REEL) {
        CHECK(drew_text("FLAC 24/44.1"));
    } else {
        CHECK(drew_text("FLAC 24-bit"));
        CHECK(drew_text("44.1 kHz"));
    }
    CHECK(drew_text("EQ Retro"));
    CHECK(drew_text("4.4 mm"));
}

#if BOARD_INPUT_HAS_WHEEL
static void a_narrow_column_shows_the_whole_format_in_its_short_form(void)
{
    start_passive_view();
    default_theme_set_appearance(&playback_theme, APPEARANCE_SLEEVE);
    default_theme_set_orientation(&playback_theme, ORIENTATION_LANDSCAPE);
    playback_view.status.format = HI_RES_FLAC;
    playback_view.status.format.sample_rate = 44100;
    strcpy(playback_view.title, "Song");
    strcpy(playback_view.artist, "Artist");
    strcpy(playback_view.album, "Album");
    text_spy_reset();
    marquee_watch_start();
    draw_passive_view(1000, 1000);
    CHECK(drew_text("FLAC 24/44.1"));
    CHECK_EQUAL(MARQUEE_STILL, marquee_watch_wait_ms());
}
#endif

static void cover_keeps_the_second_title_line_above_the_artist_and_album(void)
{
    start_passive_view();
    strcpy(playback_view.title,
           "A Very Long Song Title That Keeps Going Well Past The Edge Of The Screen");
    strcpy(playback_view.artist, "Artist");
    strcpy(playback_view.album, "Album");
    playback_view.status.format = HI_RES_FLAC;
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_SINGLE_ENDED);
    text_spy_reset();
    draw_passive_view(1000, 1000);
    CHECK(drew_text("A Very Long"));
    if (HAL_DISPLAY_SHORT_SIDE != 170) {
        CHECK(drew_text(BOARD_OPEN_REEL         ? "Title That"
                        : BOARD_COMPACT_DISPLAY ? "Song Title"
                                                : "That Keeps"));
    }
    CHECK(drew_text("Artist"));
    CHECK(drew_text("Album"));
    CHECK_EQUAL(!BOARD_OPEN_REEL, drew_text("EQ Off"));
    if (BOARD_OPEN_REEL) {
        CHECK(drew_text("2,304 kbps"));
    }
    CHECK(drew_text("3.5 mm"));
}

static void long_titles_scroll_smoothly_without_an_ellipsis(void)
{
    start_passive_view();
    strcpy(playback_view.title,
           "A Very Long Song Title That Keeps Going Well Past The Edge Of The Screen");
    strcpy(playback_view.artist, "Artist");
    strcpy(playback_view.album, "Album");
    playback_view.text_changed_ms = 1000;
    for (uint32_t now_ms = 1000; now_ms <= 6000; now_ms += 2500) {
        text_spy_reset();
        draw_passive_view(6000, now_ms);
        // DAP Neo ends a line with an ellipsis until it starts to move.
        CHECK_EQUAL(BOARD_OPEN_REEL && now_ms == 1000, drew_text("\xE2\x80\xA6"));
    }
    memcpy(previous_pixels, playback_pixels, sizeof playback_pixels);
    marquee_watch_start();
    draw_passive_view(6000, 6020);
    CHECK(marquee_watch_wait_ms() <= 20);
    Rect band = marquee_watch_band(MARQUEE_BAND_TEXT);
    int row = band.y * playback_theme.metrics.screen_width;
    size_t size = (size_t)(band.height * playback_theme.metrics.screen_width) * sizeof(Color);
    CHECK(memcmp(previous_pixels + row, playback_pixels + row, size) != 0);
}

static void signal_path_follows_the_active_bluetooth_route(void)
{
    static Player player;
    start_passive_view();
    player = (Player){.prefer_bluetooth = true};
    playback_view.config.player = &player;
    playback_view.status.format = MP3;
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_SINGLE_ENDED);
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_CONNECTED;
    text_spy_reset();
    draw_passive_view(1000, 1000);
    CHECK(drew_text("MP3 44.1 kHz"));
    CHECK(drew_text("Bluetooth"));
    CHECK(!drew_text("3.5 mm"));
}

static void passive_transport_pixels_stay_stable_within_one_displayed_second(void)
{
    start_passive_view();
    draw_passive_view(1000, 1000);
    memcpy(previous_pixels, playback_pixels, sizeof playback_pixels);
    draw_passive_view(1499, 1499);
    CHECK(memcmp(previous_pixels, playback_pixels, sizeof playback_pixels) == 0);
    draw_passive_view(2000, 2000);
    CHECK(memcmp(previous_pixels, playback_pixels, sizeof playback_pixels) != 0);
}

static void a_short_track_cannot_promote_passive_transport_to_continuous_fast_frames(void)
{
    start_passive_view();
    FramePacer pacer = {0};
    int frames = 0;
    for (uint32_t now = 0; now < 10000; now += 4) {
        if (!frame_pacer_due(&pacer, now, false)) {
            continue;
        }
        draw_passive_view(1000 + now, now);
        bool changed =
            frames == 0 || memcmp(previous_pixels, playback_pixels, sizeof playback_pixels) != 0;
        memcpy(previous_pixels, playback_pixels, sizeof playback_pixels);
        frame_pacer_done(&pacer, now, changed, false);
        frames++;
    }
    CHECK(frames >= 10);
    CHECK(frames <= 35);
}

static void now_playing_keeps_the_status_band_on_its_header_palette(void)
{
    start_passive_view();
    playback_theme.colors.header_background = COLOR_RGB(16, 32, 48);
    playback_theme.colors.background = COLOR_RGB(248, 240, 224);
    draw_passive_view(0, 1000);
    CHECK_EQUAL(playback_theme.colors.header_background, playback_pixels[0]);
}

static void classic_status_icons_keep_their_header_background(void)
{
    start_passive_view();
    default_theme_set_appearance(&playback_theme, APPEARANCE_CLASSIC);
    draw_passive_view(1000, 1000);
    CHECK_EQUAL(playback_theme.colors.header_background, playback_pixels[0]);
}

static void ab_hints_fit_every_text_size_and_orientation(void)
{
    static const StringId hints[] = {STR_AB_OFF, STR_AB_A, STR_AB_LOOP};
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            for (int state = 0; state < 3; state++) {
                start_passive_view();
                default_theme_set_text_size(&playback_theme, (TextSize)size);
                default_theme_set_orientation(&playback_theme, (Orientation)orientation);
                playback_view.status.ab_repeat = (uint8_t)state;
                playback_view.repeat_feedback_ms = 1000;
                playback_view.now_ms = 1000;
                strcpy(playback_view.title, "Night Transmission");
                strcpy(playback_view.artist, "The Reviewers");
                Canvas canvas =
                    canvas_make(playback_pixels, (Rect){0, 0, playback_theme.metrics.screen_width,
                                                        playback_theme.metrics.screen_height});
                CHECK(text_width(playback_theme.fonts.small, i18n_text(hints[state])) <=
                      HAL_DISPLAY_SHORT_SIDE - 2 * playback_theme.metrics.padding);
                playback_view.screen.draw(&playback_view, &canvas);
                screen_snapshot_write(&canvas, "ab-repeat",
                                      (orientation * TEXT_SIZE_COUNT + size) * 3 + state);
            }
        }
    }
}

static void full_cover_keeps_square_art_and_the_accent_seam(void)
{
    load_artwork();
    for (int orientation = ORIENTATION_LANDSCAPE; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            start_passive_view();
            default_theme_set_text_size(&playback_theme, (TextSize)size);
            default_theme_set_orientation(&playback_theme, (Orientation)orientation);
            settings_set_now_playing_style(&playback_settings, NOW_PLAYING_EDGE_TO_EDGE);
            now_playing_screen_attach(&playback_view);
            playback_view.config.covers = &artwork_cache;
            playback_view.has_text = true;
            strcpy(playback_view.title, "Night Transmission");
            strcpy(playback_view.artist, "The Reviewers");
            strcpy(playback_view.album, "Signal To Noise");
            Canvas canvas =
                canvas_make(playback_pixels, (Rect){0, 0, playback_theme.metrics.screen_width,
                                                    playback_theme.metrics.screen_height});
            playback_view.screen.draw(&playback_view, &canvas);
            NowPlayingFrame frame = now_playing_edge_to_edge_frame(&playback_theme, true);
            Rect art = frame.art;
            int side = art.width;
            check_artwork_corners(&canvas, art);
            bool portrait = orientation_is_portrait((Orientation)orientation);
            CHECK_EQUAL(HAL_DISPLAY_SHORT_SIDE, side);
            CHECK_EQUAL(0, art.x);
            CHECK_EQUAL(BOARD_OPEN_REEL && portrait ? playback_theme.metrics.header_height : 0,
                        art.y);
            CHECK(rect_is_empty(rect_intersection(art, frame.column)));
            CHECK(rect_is_empty(rect_intersection(art, frame.progress)));
            CHECK(rect_is_empty(rect_intersection(art, frame.times)));
            CHECK(frame.column.y + frame.column.height < frame.progress.y);
            NowPlayingFrame with_cue = now_playing_edge_to_edge_frame(&playback_theme, false);
            CHECK_EQUAL(art.width, with_cue.art.width);
            CHECK_EQUAL(art.y, with_cue.art.y);
            CHECK(rect_is_empty(rect_intersection(art, with_cue.cue)));
            int seam_x = portrait ? 25 : side;
            int seam_y = portrait ? art.y + side : 10;
            CHECK_EQUAL(playback_theme.colors.accent, canvas_pixel_at(&canvas, seam_x, seam_y));
            CHECK_EQUAL(playback_theme.colors.accent_alt,
                        canvas_pixel_at(&canvas, seam_x + !portrait, seam_y + portrait));
            screen_snapshot_write(&canvas, "edge-to-edge", orientation * TEXT_SIZE_COUNT + size);
            memcpy(previous_pixels, playback_pixels, sizeof playback_pixels);
            for (int strip_y = 0; strip_y < playback_theme.metrics.screen_height; strip_y += 37) {
                int strip_h = strip_y + 37 <= playback_theme.metrics.screen_height
                                  ? 37
                                  : playback_theme.metrics.screen_height - strip_y;
                Canvas strip =
                    canvas_make(playback_pixels,
                                (Rect){0, strip_y, playback_theme.metrics.screen_width, strip_h});
                playback_view.screen.draw(&playback_view, &strip);
                for (int y = strip_y; y < strip_y + strip_h; y++) {
                    for (int x = 0; x < playback_theme.metrics.screen_width; x++) {
                        CHECK_EQUAL(previous_pixels[y * playback_theme.metrics.screen_width + x],
                                    canvas_pixel_at(&strip, x, y));
                    }
                }
            }
        }
    }
}

static void styled_now_playing_scrolls_long_titles_and_respects_everscroll_off(void)
{
    static Settings style_settings;
    NowPlayingStyle styles[] = {NOW_PLAYING_VU, NOW_PLAYING_SPECTRUM};
    for (size_t index = 0; index < sizeof styles / sizeof styles[0]; index++) {
        start_passive_view();
        style_settings = settings_defaults();
        settings_set_now_playing_style(&style_settings, styles[index]);
        playback_view.config.settings = &style_settings;
        playback_view.config.cassette_draw = meter_now_playing_draw;
        now_playing_screen_bind(&playback_view);
        strcpy(playback_view.title,
               "A Very Long Track Title That Needs Scrolling Across The Entire Now Playing Column");
        strcpy(playback_view.artist, "Artist");
        strcpy(playback_view.album, "Album");
        playback_view.text_changed_ms = 1000;
        Canvas canvas =
            canvas_make(playback_pixels, (Rect){0, 0, playback_theme.metrics.screen_width,
                                                playback_theme.metrics.screen_height});
        marquee_watch_start();
        playback_view.now_ms = 1000;
        playback_view.screen.draw(&playback_view, &canvas);
        CHECK(marquee_watch_wait_ms() != MARQUEE_STILL);
        CHECK(!rect_is_empty(marquee_watch_band(MARQUEE_BAND_TEXT)));
        memcpy(previous_pixels, playback_pixels, sizeof playback_pixels);
        playback_view.now_ms = 5000;
        playback_view.screen.draw(&playback_view, &canvas);
        CHECK(memcmp(previous_pixels, playback_pixels, sizeof playback_pixels) != 0);

        playback_theme.marquee.once = true;
        marquee_watch_start();
        playback_view.now_ms = 120000;
        playback_view.screen.draw(&playback_view, &canvas);
        CHECK_EQUAL(MARQUEE_STILL, marquee_watch_wait_ms());
        CHECK(rect_is_empty(marquee_watch_band(MARQUEE_BAND_TEXT)));
    }
}

static void compact_landscape_large_text_wraps_the_title_in_full_cover(void)
{
    if (!BOARD_COMPACT_DISPLAY || HAL_DISPLAY_SHORT_SIDE != 170) {
        return;
    }
    start_passive_view();
    default_theme_set_text_size(&playback_theme, TEXT_SIZE_LARGE);
    settings_set_now_playing_style(&playback_settings, NOW_PLAYING_EDGE_TO_EDGE);
    now_playing_screen_attach(&playback_view);
    playback_view.status.format = HI_RES_FLAC;
    playback_view.status.format.sample_rate = 44100;
    playback_view.status.place = (PlayQueuePlace){.number = 3, .total = 10};
    strcpy(playback_view.title, "Bass Coast Sunrise");
    strcpy(playback_view.album, "Bass Coast Sunrise");
    strcpy(playback_view.artist, "Alex Moon");
    text_spy_reset();
    draw_passive_view(1000, 1000);
    int first_baseline = -1;
    int second_baseline = -1;
    for (int i = 0; i < text_spy_count(); i++) {
        const TextSpyEntry *entry = text_spy_entry(i);
        if (entry->font != playback_theme.fonts.title) {
            continue;
        }
        if (first_baseline < 0) {
            first_baseline = entry->baseline;
        } else if (entry->baseline != first_baseline && second_baseline < 0) {
            second_baseline = entry->baseline;
        }
    }
    CHECK(first_baseline >= 0 && second_baseline >= 0);
    CHECK(drew_text("Alex Moon"));
    CHECK(!drew_text("24-bit"));
    CHECK(!drew_text("kbps"));
    Canvas canvas = canvas_make(playback_pixels, (Rect){0, 0, playback_theme.metrics.screen_width,
                                                        playback_theme.metrics.screen_height});
    screen_snapshot_write(&canvas, "cover-full-large-text", 0);
}

static uint8_t large_cover_file[COVERS_HEADER_SIZE + COVERS_ENTRY_SIZE +
                                (COVER_MAX_SIZE * COVER_MAX_SIZE + COVER_HALF_PIXELS) * 2];

static bool read_large_cover(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    (void)context;
    if (offset > sizeof large_cover_file || length > sizeof large_cover_file - offset) {
        return false;
    }
    memcpy(buffer, large_cover_file + offset, length);
    return true;
}

static void open_checked_cover(uint32_t side)
{
    uint32_t key = 0x12345678u;
    uint32_t record_at = COVERS_HEADER_SIZE + COVERS_ENTRY_SIZE;
    memset(large_cover_file, 0, sizeof large_cover_file);
    memcpy(large_cover_file, "DSCV", 4);
    large_cover_file[4] = COVERS_VERSION;
    large_cover_file[6] = 1;
    large_cover_file[8] = (uint8_t)(side & 0xFF);
    large_cover_file[9] = (uint8_t)(side >> 8);
    large_cover_file[10] = COVER_HALF_SIZE;
    for (int b = 0; b < 4; b++) {
        large_cover_file[COVERS_HEADER_SIZE + b] = (uint8_t)(key >> (8 * b));
        large_cover_file[COVERS_HEADER_SIZE + 4 + b] = (uint8_t)(record_at >> (8 * b));
    }
    for (uint32_t y = 0; y < side; y++) {
        for (uint32_t x = 0; x < side; x++) {
            uint16_t color = ((x + y) & 1u) == 0 ? COLOR_RGB(255, 0, 0) : COLOR_RGB(0, 0, 255);
            uint32_t at = record_at + (y * side + x) * 2;
            large_cover_file[at] = (uint8_t)(color & 0xFF);
            large_cover_file[at + 1] = (uint8_t)(color >> 8);
        }
    }
    load_artwork();
    artwork_cache.available = covers_open(
        &artwork_cache.covers, (ByteSource){read_large_cover, NULL}, sizeof large_cover_file);
    CHECK(artwork_cache.available);
    CHECK_EQUAL(side, artwork_cache.covers.full_size);
    artwork_cache.full_album = 0;
    artwork_cache.full_record = record_at;
    artwork_cache.full_state = COVER_LOADED;
}

static void check_full_cover(int source)
{
    const int side = HAL_DISPLAY_SHORT_SIDE;
    open_checked_cover((uint32_t)source);
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        start_passive_view();
        default_theme_set_orientation(&playback_theme, (Orientation)orientation);
        settings_set_now_playing_style(&playback_settings, NOW_PLAYING_EDGE_TO_EDGE);
        now_playing_screen_attach(&playback_view);
        playback_view.config.covers = &artwork_cache;
        playback_view.album_index = 0;
        playback_view.has_text = true;
        Canvas canvas =
            canvas_make(playback_pixels, (Rect){0, 0, playback_theme.metrics.screen_width,
                                                playback_theme.metrics.screen_height});
        playback_view.screen.draw(&playback_view, &canvas);
        Rect art = now_playing_edge_to_edge_frame(&playback_theme, true).art;
        CHECK_EQUAL(side, art.width);
        if (side == source) {
            CHECK_EQUAL(COLOR_RGB(255, 0, 0), canvas_pixel_at(&canvas, art.x + 100, art.y + 100));
            CHECK_EQUAL(COLOR_RGB(0, 0, 255), canvas_pixel_at(&canvas, art.x + 101, art.y + 100));
            CHECK_EQUAL(COLOR_RGB(0, 0, 255), canvas_pixel_at(&canvas, art.x + 100, art.y + 101));
            CHECK_EQUAL(COLOR_RGB(255, 0, 0), canvas_pixel_at(&canvas, art.x + 101, art.y + 101));
            CHECK_EQUAL(COLOR_RGB(255, 0, 0),
                        canvas_pixel_at(&canvas, art.x + side - 1, art.y + side - 1));
        } else {
            // Upscaling or reducing the checkerboard must sample both colors.
            Color pixel = canvas_pixel_at(&canvas, art.x + side / 2 + 5, art.y + side / 2 + 5);
            CHECK((pixel & 31) > 0);
            CHECK((pixel >> 11) > 0);
            CHECK_EQUAL(0, pixel & 0x07E0);
        }
        memcpy(previous_pixels, playback_pixels, sizeof playback_pixels);
        for (int strip_y = 0; strip_y < playback_theme.metrics.screen_height; strip_y += 23) {
            int strip_h = strip_y + 23 <= playback_theme.metrics.screen_height
                              ? 23
                              : playback_theme.metrics.screen_height - strip_y;
            Canvas strip = canvas_make(
                playback_pixels, (Rect){0, strip_y, playback_theme.metrics.screen_width, strip_h});
            playback_view.screen.draw(&playback_view, &strip);
            for (int y = strip_y; y < strip_y + strip_h; y++) {
                for (int x = 0; x < playback_theme.metrics.screen_width; x++) {
                    CHECK_EQUAL(previous_pixels[y * playback_theme.metrics.screen_width + x],
                                canvas_pixel_at(&strip, x, y));
                }
            }
        }
    }
    artwork_cache.available = false;
}

static void cover_full_renders_native_and_scaled_detail_in_both_orientations(void)
{
    check_full_cover(222);
    check_full_cover(240);
}

static void sleeve_view(Orientation orientation, TextSize size)
{
    start_passive_view();
    default_theme_set_appearance(&playback_theme, APPEARANCE_SLEEVE);
    default_theme_set_text_size(&playback_theme, size);
    default_theme_set_orientation(&playback_theme, orientation);
    now_playing_screen_attach(&playback_view);
    playback_view.config.covers = &artwork_cache;
    playback_view.has_text = true;
    playback_view.status.place = (PlayQueuePlace){3, 14};
    strcpy(playback_view.title, "Night Transmission");
    strcpy(playback_view.artist, "The Reviewers");
    strcpy(playback_view.album, "Signal To Noise");
}

static void sleeve_scales_the_stored_cover_and_keeps_the_album(void)
{
    if (!BOARD_OPEN_REEL) {
        return;
    }
    open_checked_cover(COVER_LARGE_SIZE);
    for (int layout = 0; layout < 2 * TEXT_SIZE_COUNT; layout++) {
        bool portrait = layout < TEXT_SIZE_COUNT;
        sleeve_view(portrait ? ORIENTATION_PORTRAIT : ORIENTATION_LANDSCAPE,
                    (TextSize)(layout % TEXT_SIZE_COUNT));
        text_spy_reset();
        draw_passive_view(1000, 9000);
        NowPlayingFrame frame = now_playing_screen_frame(&playback_view, false);
#if BOARD_OPEN_REEL
        now_playing_cover_fit_title(&playback_view, &frame);
#endif
        Rect art = frame.art;
        CHECK(art.width >= (portrait ? 152 : 132));
        CHECK_EQUAL(art.width, art.height);
        CHECK(drew_text("Night"));
        CHECK(drew_text("The Reviewers"));
        CHECK(drew_text("3 / 14"));
        CHECK(drew_text("Signal To Noise"));
        // Downsampling the red/blue checkerboard must mix both source axes.
        int center =
            (art.y + art.height / 2) * playback_theme.metrics.screen_width + art.x + art.width / 2;
        // An even-width destination samples just off center. Check the
        // interpolated checkerboard rather than assuming a fixed 50/50 box.
        int side = art.width;
        int frac = (side & 1) ? side : COVER_LARGE_SIZE - side;
        int blue = 31 * frac * (2 * side - frac) / (2 * side * side);
        Color pixel = playback_pixels[center];
        CHECK_EQUAL(0, pixel & 0x07E0);
        CHECK(abs((pixel & 31) - blue) <= 2);
        CHECK(abs((pixel >> 11) - (31 - blue)) <= 2);
        Canvas canvas =
            canvas_make(playback_pixels, (Rect){0, 0, playback_theme.metrics.screen_width,
                                                playback_theme.metrics.screen_height});
        screen_snapshot_write(&canvas, "sleeve", layout);
    }
    artwork_cache.available = false;
}

#ifdef ECHO_TEST_GLYPHS
static void a_long_cjk_title_scrolls_beyond_the_old_title_limit(void)
{
    static const char title[] = "音乐歌曲音乐歌曲音乐歌曲音乐歌曲音乐歌曲音乐歌曲"
                                "音乐歌曲音乐歌曲音乐歌曲音乐歌曲音乐歌曲音乐歌曲";
    start_passive_view();
    playback_view.has_text = true;
    CHECK(sim_glyphs_attach() != 0);
    CHECK_EQUAL(0x97F3, font_find_glyph(playback_theme.fonts.title, 0x97F3)->codepoint);
    CHECK(sizeof title > NOW_PLAYING_TEXT_CAPACITY);
    CHECK(sizeof title <= sizeof playback_view.title);
    memcpy(playback_view.title, title, sizeof title);
    marquee_watch_start();
    draw_passive_view(1000, 1200);
    Rect band = marquee_watch_band(MARQUEE_BAND_TEXT);
    CHECK(!rect_is_empty(band));
    CHECK(marquee_watch_wait_ms() != MARQUEE_STILL);
    memcpy(previous_pixels, playback_pixels, sizeof playback_pixels);
    draw_passive_view(1000, 1680);
    bool changed = false;
    for (int y = band.y; y < band.y + band.height; y++) {
        int start = y * playback_theme.metrics.screen_width + band.x;
        changed |= memcmp(previous_pixels + start, playback_pixels + start,
                          (size_t)band.width * sizeof(Color)) != 0;
    }
    CHECK(changed);
    font_pack_detach();
}
#endif

int main(void)
{
    static const TestCase cases[] = {
#ifdef ECHO_TEST_GLYPHS
        TEST_CASE(a_long_cjk_title_scrolls_beyond_the_old_title_limit),
#endif
        TEST_CASE(a_band_frame_leaves_exactly_the_pixels_of_a_full_frame),
        TEST_CASE(cover_full_renders_native_and_scaled_detail_in_both_orientations),
        TEST_CASE(sleeve_scales_the_stored_cover_and_keeps_the_album),
        TEST_CASE(an_empty_now_playing_never_draws_a_stale_play_badge),
        TEST_CASE(the_last_track_stops_showing_play_when_the_queue_ends),
        TEST_CASE(the_badge_follows_a_pause_during_a_play_request),
        TEST_CASE(a_paused_resume_shows_its_planned_start_in_every_layout),
        TEST_CASE(now_playing_keeps_the_status_band_on_its_header_palette),
        TEST_CASE(classic_status_icons_keep_their_header_background),
        TEST_CASE(ab_hints_fit_every_text_size_and_orientation),
        TEST_CASE(artwork_stays_square_and_blends_both_axes_only_when_enlarged),
        TEST_CASE(compact_landscape_large_text_wraps_the_title_in_full_cover),
        TEST_CASE(full_cover_keeps_square_art_and_the_accent_seam),
        TEST_CASE(paused_playhead_starts_flush_until_the_fill_clears_its_collar),
        TEST_CASE(unplayed_track_stays_visible_on_every_palette_and_tinted_sleeves),
        TEST_CASE(full_cover_keeps_play_state_and_modes_outside_the_art),
        TEST_CASE(portrait_cover_gives_the_album_and_the_quality_their_own_rows),
        TEST_CASE(adaptive_cover_accents_keep_the_art_hue_and_contrast),
        TEST_CASE(monochrome_and_missing_covers_use_the_theme_accents),
        TEST_CASE(standard_cover_reuses_the_palette_and_updates_it_when_the_theme_changes),
        TEST_CASE(portrait_titles_that_fit_two_lines_stay_readable_without_scrolling),
        TEST_CASE(styled_now_playing_scrolls_long_titles_and_respects_everscroll_off),
        TEST_CASE(fine_volume_keys_show_each_half_step),
        TEST_CASE(large_volume_keys_move_two_levels),
        TEST_CASE(full_cover_keeps_track_metadata_at_all_text_sizes),
        TEST_CASE(full_cover_keeps_only_essential_text_during_playback_and_pause),
        TEST_CASE(portrait_now_playing_shows_the_sample_rate_and_lyrics_shortcut),
        TEST_CASE(portrait_keeps_the_album_and_sample_rate_below_long_names),
        TEST_CASE(portrait_names_the_album_once_when_it_matches_the_title),
        TEST_CASE(landscape_now_playing_shows_the_audio_format_in_at_most_two_lines),
#if BOARD_INPUT_HAS_WHEEL
        TEST_CASE(a_narrow_column_shows_the_whole_format_in_its_short_form),
#endif
        TEST_CASE(cover_keeps_the_second_title_line_above_the_artist_and_album),
        TEST_CASE(long_titles_scroll_smoothly_without_an_ellipsis),
        TEST_CASE(signal_path_follows_the_active_bluetooth_route),
        TEST_CASE(passive_transport_pixels_stay_stable_within_one_displayed_second),
        TEST_CASE(a_short_track_cannot_promote_passive_transport_to_continuous_fast_frames),
        TEST_CASE(menu_alone_opens_quick_settings_or_lyrics),
        TEST_CASE(the_codec_has_a_short_name),
        TEST_CASE(lossless_streams_show_bit_depth_and_rate),
        TEST_CASE(lossy_streams_show_only_the_rate),
        TEST_CASE(an_unknown_stream_shows_nothing),
        TEST_CASE(the_format_line_shows_codec_depth_rate_and_bitrate),
        TEST_CASE(the_format_line_splits_into_stream_and_bitrate),
        TEST_CASE(the_format_line_leaves_out_what_is_unknown),
        TEST_CASE(volume_keys_alone_only_change_the_volume),
        TEST_CASE(holding_play_and_tapping_volume_skips),
        TEST_CASE(holding_play_and_holding_volume_skips_once_without_repeating),
        TEST_CASE(holding_menu_and_tapping_volume_moves_ten_seconds),
        TEST_CASE(a_gesture_outside_the_known_ones_runs_no_command),
        TEST_CASE(holding_menu_and_holding_volume_starts_and_keeps_a_preview),
        TEST_CASE(the_skip_toasts_name_the_direction),
        TEST_CASE(skip_toasts_say_what_the_skip_did),
        TEST_CASE(play_toggles_pause_and_a_long_play_does_nothing_more),
        TEST_CASE(the_seek_target_stays_inside_the_track),
        TEST_CASE(the_seek_target_of_an_unknown_length_stays_put),
        TEST_CASE(scrubbing_a_track_of_unknown_length_leaves_its_position),
        TEST_CASE(the_progress_bar_and_time_follow_the_preview_target),
        TEST_CASE(the_preview_is_labelled_and_keeps_the_play_state),
        TEST_CASE(a_preview_from_another_track_shows_the_real_position),
        TEST_CASE(scrubbing_an_unknown_length_says_so),
        TEST_CASE(the_preview_wins_over_the_volume_bar),
        TEST_CASE(queue_position_yields_to_long_times_in_portrait),
        TEST_CASE(volume_and_preview_temporarily_hide_the_queue_position),
        TEST_CASE(the_queue_position_keeps_a_padding_from_the_times),
        TEST_CASE(tape_and_a_b_status_keep_the_playback_modes_visible),
        TEST_CASE(shortcut_cue_respects_the_available_controls),
        TEST_CASE(hiding_button_hints_reclaims_cue_space_unless_playback_modes_are_active),
        TEST_CASE(neo_keeps_repeat_out_of_the_footer_in_every_player_style),
        TEST_CASE(the_preview_is_drawn_in_every_text_size_and_orientation),
        TEST_CASE(a_tap_moves_ten_seconds),
        TEST_CASE(a_held_scrub_crosses_a_three_minute_track_in_ten_seconds_then_three),
        TEST_CASE(a_held_scrub_of_an_hour_moves_one_minute_then_ten_minutes_a_second),
        TEST_CASE(a_held_scrub_of_ten_hours_keeps_the_same_caps),
        TEST_CASE(a_held_scrub_speeds_up_after_about_two_seconds),
        TEST_CASE(the_scrub_caps_are_reached_at_ten_and_thirty_minutes),
        TEST_CASE(the_preview_distance_is_the_rate_times_the_time_held),
        TEST_CASE(the_preview_distance_never_passes_the_length),
        TEST_CASE(the_preview_glides_from_where_the_hold_began),
        TEST_CASE(the_preview_stays_inside_the_track),
        TEST_CASE(a_release_stamped_before_the_hold_began_stays_at_the_start),
        TEST_CASE(a_backward_preview_leaves_the_last_second_at_the_normal_rate),
        TEST_CASE(a_preview_released_where_it_began_moves_nothing),
        TEST_CASE(menu_opens_quick_settings),
        TEST_CASE(back_leaves_and_a_long_back_goes_home),
        TEST_CASE(power_is_left_to_the_system),
        TEST_CASE(volume_changes_show_the_volume_bar),
        TEST_CASE(skips_and_pauses_show_a_badge_for_the_new_state),
        TEST_CASE(the_volume_bar_stays_longer_than_a_badge),
        TEST_CASE(the_volume_bar_fills_in_proportion_to_the_level),
        TEST_CASE(progress_fills_in_proportion_to_the_position),
        TEST_CASE(progress_stays_inside_the_bar),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
