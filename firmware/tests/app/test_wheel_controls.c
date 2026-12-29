#include <stdio.h>
#include <string.h>

#include "app/app.h"
#include "app_internal.h"
#include "app_state.h"
#include "card_files.h"
#include "check.h"
#include "core/hash.h"
#include "core/i18n.h"
#include "core/wheel_turn.h"
#include "cover_cache.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "library_store.h"
#include "music_check.h"
#include "music_menu.h"
#include "music_record.h"
#include "music_walk.h"
#include "screens/now_playing_screen.h"
#include "settings/settings.h"
#include "settings_store.h"
#include "wheel_control.h"
#include "wheel_tap.h"

enum {
    CLICK_MS = 150,
    HOME_ROWS = 7,
    MUSIC_ROWS = 12,
    SETTINGS_ROWS = 9,
    GROUP_ROWS = 20,
    MOST_CLICKS = 80
};

static uint32_t now_ms;

static void wait_ms(uint32_t duration)
{
    now_ms += duration;
    fake_hal_set_milliseconds(now_ms);
    app_step();
}

static void tap(Key key)
{
#if BOARD_INPUT_HAS_WHEEL
    if (key == KEY_PLAY && fake_hal_display_on()) {
        center_tap(&now_ms);
        return;
    }
#endif
    fake_hal_queue_transition(key, true, now_ms);
    fake_hal_queue_transition(key, false, now_ms + 30);
    wait_ms(40);
}

static bool title_is(const char *title)
{
    return strcmp(app_screen_title(), title) == 0;
}

static void add_player_files(void)
{
    uint32_t size = 0;
    const uint8_t *bytes = fixture_bytes(&size);
    fake_hal_add_file(LIBRARY_STORE_PATH, bytes, size);
    bytes = fixture_covers_bytes(&size);
    fake_hal_add_file(COVER_CACHE_PATH, bytes, size);
    for (size_t index = 0; index < card_files_count(); index++) {
        HalFile file;
        if (!card_files_slow(index)) {
            continue;
        }
        if (hal_file_open(&file, card_files_path(index))) {
            hal_file_close(&file);
        } else {
            fake_hal_add_file(card_files_path(index), NULL, 4096);
        }
    }
    fake_hal_add_file(MUSIC_CHECK_PATH, NULL, 4096);
    music_record_write(
        &(MusicRecord){.card = {.complete = true}, .folder_order = MUSIC_FOLDER_ORDER_REVISION});
}

static void start_with(const Settings *settings)
{
    fake_hal_reset();
    app_reset_for_test();
    add_player_files();
    if (settings != NULL) {
        uint8_t bytes[SETTINGS_FILE_SIZE];
        settings_encode(settings, bytes);
        CHECK(hal_internal_file_write(SETTINGS_STORE_PATH, bytes, sizeof bytes));
    }
    now_ms = 1000;
    fake_hal_set_milliseconds(now_ms);
    app_start();
    wait_ms(1200);
    CHECK(title_is("Home"));
}

static void a_new_player_starts_in_the_board_direction(void)
{
    start_with(NULL);
    CHECK_EQUAL(BOARD_DISPLAY_PORTRAIT ? HAL_DISPLAY_PORTRAIT : HAL_DISPLAY_LANDSCAPE,
                fake_hal_display_rotation());
    CHECK_EQUAL(BOARD_DISPLAY_PORTRAIT, theme_is_portrait(app_theme()));
}

static void a_saved_direction_wins_over_the_board_direction(void)
{
    Settings settings = settings_defaults();
    for (int saved = 0; saved < ORIENTATION_COUNT; saved++) {
        settings.orientation = (Orientation)saved;
        start_with(&settings);
        CHECK_EQUAL(saved, fake_hal_display_rotation());
    }
}

#if BOARD_INPUT_HAS_WHEEL
static void settle(void)
{
    for (int pass = 0; pass < 30; pass++) {
        wait_ms(20);
    }
}

static void hold(Key key, uint32_t duration)
{
    fake_hal_queue_transition(key, true, now_ms);
    for (uint32_t elapsed = 0; elapsed < duration; elapsed += 20) {
        wait_ms(20);
    }
    fake_hal_queue_transition(key, false, now_ms);
    wait_ms(20);
}

static void turn(int detents)
{
    fake_hal_queue_wheel((int8_t)detents, CLICK_MS, now_ms);
    wait_ms(CLICK_MS);
}

static void choose_albums(void)
{
    tap(KEY_PLAY);
    CHECK(title_is("Music"));
    turn(music_row(MUSIC_ALBUMS));
    tap(KEY_PLAY);
    CHECK(title_is("Albums"));
}

static void open_albums(void)
{
    start_with(NULL);
    choose_albums();
}

static void play_a_song(void)
{
    open_albums();
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    wait_ms(400);
    CHECK(title_is("Now Playing"));
}

static void side_keys_change_the_volume_in_menus_and_leave_the_list_alone(void)
{
    open_albums();
    turn(1);
    int volume = fake_hal_audio_volume();
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
    CHECK_EQUAL(app_player_status().volume_steps + 1, app_render_state.status_bar.level);
    CHECK(app_render_state.status_bar.volume != NULL && app_render_state.status_bar.clock == NULL);
    tap(KEY_VOLUME_DOWN);
    tap(KEY_VOLUME_DOWN);
    CHECK_EQUAL(volume - 1, fake_hal_audio_volume());
    CHECK(title_is("Albums"));
    turn(-1);
    settle();
    CHECK(!app_theme()->back_selected);
    turn(-1);
    settle();
    CHECK(app_theme()->back_selected);
    wait_ms(NOW_PLAYING_VOLUME_FEEDBACK_MS);
    CHECK_EQUAL(0, app_render_state.status_bar.level);
}

static void side_keys_follow_the_chosen_volume_steps_in_menus(void)
{
    open_albums();
    int volume = fake_hal_audio_volume();
    app_settings.settings.large_volume = true;
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume + 2, fake_hal_audio_volume());
    tap(KEY_VOLUME_DOWN);
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    app_settings.settings.large_volume = false;
    app_settings.settings.fine_volume = true;
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    CHECK(fake_hal_volume_half());
    CHECK(title_is("Albums"));
}

static void volume_down_acts_on_release_and_holding_repeats(void)
{
    open_albums();
    int volume = fake_hal_audio_volume();
    fake_hal_queue_transition(KEY_VOLUME_DOWN, true, now_ms);
    wait_ms(40);
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    fake_hal_queue_transition(KEY_VOLUME_DOWN, false, now_ms);
    wait_ms(40);
    CHECK_EQUAL(volume - 1, fake_hal_audio_volume());
    hold(KEY_VOLUME_DOWN, 1500);
    CHECK(fake_hal_audio_volume() < volume - 3);
    volume = fake_hal_audio_volume();
    hold(KEY_VOLUME_UP, 1500);
    CHECK(fake_hal_audio_volume() > volume + 2);
}

static void volume_down_with_a_turn_still_goes_back_without_changing_the_volume(void)
{
    open_albums();
    int volume = fake_hal_audio_volume();
    fake_hal_queue_transition(KEY_VOLUME_DOWN, true, now_ms);
    wait_ms(40);
    turn(-1);
    fake_hal_queue_transition(KEY_VOLUME_DOWN, false, now_ms);
    wait_ms(40);
    CHECK(title_is("Music"));
    CHECK_EQUAL(volume, fake_hal_audio_volume());
}

static void lists_go_from_the_first_row_to_back_to_the_last_row(void)
{
    start_with(NULL);
    tap(KEY_PLAY);
    settle();
    CHECK(!app_theme()->back_selected);
    turn(-1);
    settle();
    CHECK(app_theme()->back_selected);
    turn(1);
    settle();
    CHECK(!app_theme()->back_selected);
    turn(-1);
    turn(-1);
    settle();
    CHECK(!app_theme()->back_selected);
    turn(1);
    settle();
    CHECK(app_theme()->back_selected);
    turn(1);
    tap(KEY_PLAY);
    CHECK(title_is("Cover Flow"));
}

static void a_fast_spin_up_stops_on_back(void)
{
    open_albums();
    turn(3);
    fake_hal_queue_wheel(-12, 20, now_ms);
    wait_ms(20);
    settle();
    CHECK(app_theme()->back_selected);
    CHECK(title_is("Albums"));
    tap(KEY_PLAY);
    CHECK(title_is("Music"));
}

static bool wheel_leaves(void)
{
    int depth = app_screen_depth();
    if (title_is("Keys")) {
        tap(KEY_POWER);
        return app_screen_depth() < depth;
    }
    for (int click = 0; click < MOST_CLICKS && !app_theme()->back_selected; click++) {
        turn(-1);
    }
    if (app_theme()->back_selected) {
        tap(KEY_PLAY);
    } else {
        hold(KEY_PLAY, 900);
    }
    settle();
    return app_screen_depth() < depth;
}

static int open_row(int row)
{
    int depth = app_screen_depth();
    for (int click = 0; click < row; click++) {
        turn(1);
    }
    tap(KEY_PLAY);
    settle();
    return app_screen_depth() - depth;
}

static int home_row(StringId label)
{
    const MenuScreen *home = &app_screens.home;
    for (int row = 0; row < home->model.count(home); row++) {
        if (strcmp(home->model.label(home, row), i18n_text(label)) == 0) {
            return row;
        }
    }
    CHECK(false);
    return 0;
}

static void check_row(const char *menu, int row)
{
    if (open_row(row) <= 0) {
        return;
    }
    char title[64];
    snprintf(title, sizeof title, "%s", app_screen_title());
    if (!wheel_leaves()) {
        printf("    no way back from %s in %s row %d\n", title, menu, row);
        CHECK(false);
    }
}

static void every_music_screen_can_be_left_with_the_wheel_and_center(void)
{
    for (int row = 0; row < MUSIC_ROWS; row++) {
        start_with(NULL);
        tap(KEY_PLAY);
        check_row("Music", row);
    }
}

static void every_home_screen_can_be_left_with_the_wheel_and_center(void)
{
    for (int row = 0; row < HOME_ROWS; row++) {
        start_with(NULL);
        CHECK_EQUAL(HOME_ROWS, app_screens.home.model.count(&app_screens.home));
        check_row("Home", row);
    }
}

static void check_settings_group(int group)
{
    for (int row = 0; row < GROUP_ROWS; row++) {
        start_with(NULL);
        CHECK_EQUAL(1, open_row(home_row(STR_SETTINGS)));
        CHECK(title_is("Settings"));
        if (open_row(group) != 1) {
            return;
        }
        check_row(app_screen_title(), row);
    }
}

static void every_settings_screen_can_be_left_with_the_wheel_and_center(void)
{
    for (int group = 0; group < SETTINGS_ROWS; group++) {
        check_settings_group(group);
    }
}

static void now_playing_is_left_from_its_hold_center_menu(void)
{
    play_a_song();
    turn(-1);
    settle();
    CHECK(!app_theme()->back_selected);
    hold(KEY_PLAY, 900);
    CHECK(!title_is("Now Playing"));
    tap(KEY_PLAY);
    settle();
    CHECK(!title_is("Now Playing"));
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
}

static void full_cover_only_overlays_the_header_in_portrait(void)
{
    Settings settings = settings_defaults();
    settings_set_now_playing_style(&settings, NOW_PLAYING_EDGE_TO_EDGE);
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        settings.orientation = (Orientation)orientation;
        start_with(&settings);
        tap(KEY_PLAY);
        tap(KEY_PLAY);
        tap(KEY_PLAY);
        tap(KEY_PLAY);
        wait_ms(400);
        CHECK(title_is("Now Playing"));
        bool portrait = orientation_is_portrait(settings.orientation);
        CHECK_EQUAL(portrait, app_input_state.header_over);
        for (int pass = 0; pass < 100; pass++) {
            wait_ms(50);
        }
        CHECK(!app_input_state.header_over);
        turn(1);
        CHECK_EQUAL(portrait, app_input_state.header_over);
    }
}

static void click(void)
{
    fake_hal_queue_transition(KEY_PLAY, true, now_ms);
    fake_hal_queue_transition(KEY_PLAY, false, now_ms + 30);
    wait_ms(40);
}

static void double_click(void)
{
    click();
    wait_ms(100);
    click();
    settle();
}

static void start_with_buttons(const Settings *settings)
{
    uint8_t bytes[SETTINGS_BUTTONS_FILE_SIZE];
    settings_buttons_encode(settings, bytes);
    start_with(settings);
    app_stop();
    CHECK(hal_internal_file_write(SETTINGS_BUTTONS_PATH, bytes, sizeof bytes));
    app_reset_for_test();
    app_start();
    wait_ms(1200);
}

static void play_first_song(void)
{
    for (int step = 0; step < 4; step++) {
        tap(KEY_PLAY);
    }
    wait_ms(400);
    CHECK(title_is("Now Playing"));
}

static void two_clicks_go_back_from_the_middle_of_a_list(void)
{
    open_albums();
    turn(2);
    double_click();
    CHECK(title_is("Music"));
    CHECK_EQUAL(2, app_screen_depth());
    click();
    CHECK(title_is("Music"));
    settle();
    CHECK(title_is("Albums"));
    tap(KEY_PLAY);
    wait_ms(CENTER_DOUBLE_MS + 60);
    CHECK(!title_is("Albums"));
}

static void a_single_click_pauses_at_the_documented_deadline(void)
{
    play_a_song();
    click();
    wait_ms(249);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    wait_ms(1);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
}

static void a_second_press_inside_the_window_can_finish_after_it(void)
{
    play_a_song();
    click();
    wait_ms(220);
    fake_hal_queue_transition(KEY_PLAY, true, now_ms);
    wait_ms(60);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    fake_hal_queue_transition(KEY_PLAY, false, now_ms);
    wait_ms(20);
    settle();
    CHECK(!title_is("Now Playing"));
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
}

static void two_clicks_leave_now_playing_without_pausing(void)
{
    play_a_song();
    double_click();
    CHECK(!title_is("Now Playing"));
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
}

static void a_nudge_of_the_wheel_never_spoils_a_double_click(void)
{
    enum {
        BEFORE,
        WHILE_HELD,
        BETWEEN,
        AFTER_PRESS,
        NUDGES
    };
    for (int nudge = BEFORE; nudge < NUDGES; nudge++) {
        play_a_song();
        int seeks = fake_hal_audio_seek_count();
        if (nudge == BEFORE) {
            turn(1);
        }
        fake_hal_queue_transition(KEY_PLAY, true, now_ms);
        wait_ms(30);
        if (nudge == WHILE_HELD) {
            turn(1);
        }
        fake_hal_queue_transition(KEY_PLAY, false, now_ms);
        wait_ms(80);
        if (nudge == BETWEEN) {
            turn(-1);
        }
        fake_hal_queue_transition(KEY_PLAY, true, now_ms);
        wait_ms(30);
        if (nudge == AFTER_PRESS) {
            turn(1);
        }
        fake_hal_queue_transition(KEY_PLAY, false, now_ms);
        wait_ms(40);
        settle();
        CHECK(!title_is("Now Playing"));
        CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
        CHECK_EQUAL(seeks + (nudge == BEFORE), fake_hal_audio_seek_count());
    }
}

static void a_click_on_back_or_on_home_acts_at_once(void)
{
    start_with(NULL);
    click();
    CHECK(title_is("Music"));
    turn(-1);
    settle();
    CHECK(app_theme()->back_selected);
    click();
    CHECK(title_is("Home"));
}

static void a_click_then_a_turn_keeps_their_order(void)
{
    start_with(NULL);
    click();
    CHECK(title_is("Music"));
    click();
    turn(1);
    CHECK(title_is("Cover Flow"));
}

static void center_immediately_after_one_detent_opens_the_highlighted_row(void)
{
    start_with(NULL);
    tap(KEY_PLAY);
    CHECK(title_is("Music"));
    fake_hal_queue_wheel(1, 0, now_ms);
    fake_hal_queue_transition(KEY_PLAY, true, now_ms + 5);
    fake_hal_queue_transition(KEY_PLAY, false, now_ms + 35);
    wait_ms(40);
    settle();
    CHECK(title_is("Albums"));
}

static NowPlayingScrub *scrub(void)
{
    return &app_screens.now_playing.scrub;
}

static void a_turn_on_now_playing_scrubs_at_once(void)
{
    play_a_song();
    int volume = fake_hal_audio_volume();
    int seeks = fake_hal_audio_seek_count();
    turn(1);
    CHECK(scrub()->active);
    CHECK(app_toast_text() == NULL);
    uint32_t first = scrub()->target_ms;
    turn(1);
    turn(1);
    uint32_t target = scrub()->target_ms;
    CHECK(target > first);
    CHECK_EQUAL(seeks, fake_hal_audio_seek_count());
    settle();
    CHECK_EQUAL(seeks + 1, fake_hal_audio_seek_count());
    CHECK_EQUAL(target, fake_hal_audio_last_seek());
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
}

static void a_turn_still_scrubs_after_a_long_rest(void)
{
    play_a_song();
    turn(1);
    for (int pass = 0; pass < 60; pass++) {
        wait_ms(100);
    }
    CHECK(!scrub()->active);
    turn(1);
    CHECK(scrub()->active);
}

static void turning_with_center_held_never_scrubs(void)
{
    play_a_song();
    int seeks = fake_hal_audio_seek_count();
    fake_hal_queue_transition(KEY_PLAY, true, now_ms);
    wait_ms(40);
    turn(1);
    turn(1);
    CHECK(!scrub()->active);
    fake_hal_queue_transition(KEY_PLAY, false, now_ms);
    settle();
    CHECK_EQUAL(seeks, fake_hal_audio_seek_count());
}

static void center_during_a_scrub_jumps_there_without_pausing(void)
{
    play_a_song();
    int seeks = fake_hal_audio_seek_count();
    turn(1);
    click();
    CHECK_EQUAL(seeks + 1, fake_hal_audio_seek_count());
    settle();
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK(title_is("Now Playing"));
}

static void a_side_hold_skips_once_on_now_playing(void)
{
    play_a_song();
    int volume = fake_hal_audio_volume();
    uint16_t first = app_player_status().track;
    hold(KEY_VOLUME_UP, 280);
    CHECK_EQUAL(first, app_player_status().track);
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
    wait_ms(500);
    hold(KEY_VOLUME_UP, 1200);
    CHECK_EQUAL(first, app_player_status().track);
    CHECK(fake_hal_audio_volume() > volume + 3);
    int raised = fake_hal_audio_volume();
    wait_ms(500);
    tap(KEY_VOLUME_UP);
    hold(KEY_VOLUME_UP, 400);
    uint16_t second = app_player_status().track;
    CHECK(second != first);
    CHECK_EQUAL(2, app_player_status().place.number);
    CHECK_EQUAL(raised, fake_hal_audio_volume());
    wait_ms(500);
    tap(KEY_VOLUME_DOWN);
    hold(KEY_VOLUME_DOWN, 400);
    CHECK_EQUAL(first, app_player_status().track);
    CHECK_EQUAL(raised, fake_hal_audio_volume());
    CHECK(title_is("Now Playing"));
}

static void the_side_key_skip_threshold_is_three_hundred_ms(void)
{
    play_a_song();
    int volume = fake_hal_audio_volume();
    uint16_t first = app_player_status().track;
    tap(KEY_VOLUME_UP);
    hold(KEY_VOLUME_UP, 200);
    CHECK_EQUAL(first, app_player_status().track);
    CHECK_EQUAL(volume + 2, fake_hal_audio_volume());
    wait_ms(500);
    tap(KEY_VOLUME_UP);
    hold(KEY_VOLUME_UP, 360);
    uint16_t second = app_player_status().track;
    CHECK(second != first);
    CHECK_EQUAL(volume + 2, fake_hal_audio_volume());
    wait_ms(500);
    tap(KEY_VOLUME_DOWN);
    hold(KEY_VOLUME_DOWN, 360);
    CHECK_EQUAL(first, app_player_status().track);
    CHECK_EQUAL(volume + 2, fake_hal_audio_volume());
    wait_ms(500);
    int seeks = fake_hal_audio_seek_count();
    tap(KEY_VOLUME_UP);
    fake_hal_queue_transition(KEY_VOLUME_UP, true, now_ms);
    for (int pass = 0; pass < 50; pass++) {
        wait_ms(20);
    }
    CHECK(scrub()->active);
    CHECK_EQUAL(volume + 2, fake_hal_audio_volume());
    fake_hal_queue_transition(KEY_VOLUME_UP, false, now_ms);
    settle();
    CHECK(!scrub()->active);
    CHECK_EQUAL(seeks + 1, fake_hal_audio_seek_count());
    CHECK_EQUAL(first, app_player_status().track);
    CHECK_EQUAL(volume + 2, fake_hal_audio_volume());
}

static void a_side_tap_and_hold_scrolls_the_volume_without_skipping(void)
{
    play_a_song();
    int volume = fake_hal_audio_volume();
    uint16_t first = app_player_status().track;
    hold(KEY_VOLUME_UP, 1500);
    CHECK(fake_hal_audio_volume() > volume + 3);
    CHECK_EQUAL(first, app_player_status().track);
    CHECK(title_is("Now Playing"));

    int raised = fake_hal_audio_volume();
    wait_ms(500);
    hold(KEY_VOLUME_DOWN, 1500);
    CHECK(fake_hal_audio_volume() + 3 < raised);
    CHECK_EQUAL(first, app_player_status().track);
    CHECK(title_is("Now Playing"));

    volume = fake_hal_audio_volume();
    wait_ms(500);
    tap(KEY_VOLUME_UP);
    tap(KEY_VOLUME_UP);
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume + 3, fake_hal_audio_volume());
    CHECK_EQUAL(first, app_player_status().track);

    wait_ms(500);
    tap(KEY_VOLUME_UP);
    hold(KEY_VOLUME_UP, 400);
    CHECK(app_player_status().track != first);
    CHECK_EQUAL(volume + 3, fake_hal_audio_volume());
}

static void a_side_tap_and_hold_scrolls_volume_from_screen_off_even_when_waking(void)
{
    for (int from_menu = 0; from_menu < 2; from_menu++) {
        play_a_song();
        if (from_menu) {
            double_click();
            CHECK(!title_is("Now Playing"));
        }
        int volume = fake_hal_audio_volume();
        uint16_t first = app_player_status().track;
        tap(KEY_POWER);
        CHECK(!fake_hal_display_on());
        hold(KEY_VOLUME_UP, 1500);
        CHECK(fake_hal_audio_volume() > volume + 3);
        CHECK_EQUAL(first, app_player_status().track);

        int raised = fake_hal_audio_volume();
        if (from_menu) {
            double_click();
            CHECK(!title_is("Now Playing"));
        }
        wait_ms(500);
        tap(KEY_POWER);
        CHECK(!fake_hal_display_on());
        hold(KEY_VOLUME_DOWN, 1500);
        CHECK(fake_hal_audio_volume() + 3 < raised);
        CHECK_EQUAL(first, app_player_status().track);

        int after = fake_hal_audio_volume();
        if (from_menu) {
            double_click();
            CHECK(!title_is("Now Playing"));
        }
        wait_ms(500);
        tap(KEY_POWER);
        CHECK(!fake_hal_display_on());
        tap(KEY_VOLUME_UP);
        hold(KEY_VOLUME_UP, 400);
        CHECK(app_player_status().track != first);
        CHECK_EQUAL(after, fake_hal_audio_volume());
    }
}

static void volume_down_with_a_turn_does_not_arm_repeat_and_repeat_ignores_turns(void)
{
    play_a_song();
    uint16_t first = app_player_status().track;
    fake_hal_queue_transition(KEY_VOLUME_DOWN, true, now_ms);
    wait_ms(40);
    turn(1);
    fake_hal_queue_transition(KEY_VOLUME_DOWN, false, now_ms);
    wait_ms(40);
    CHECK(title_is("Quick Settings"));
    CHECK_EQUAL(0, app_input_state.volume_tap_key);

    play_a_song();
    int volume = fake_hal_audio_volume();
    fake_hal_queue_transition(KEY_VOLUME_DOWN, true, now_ms);
    for (int pass = 0; pass < 22; pass++) {
        wait_ms(20);
    }
    turn(-1);
    for (int pass = 0; pass < 60; pass++) {
        wait_ms(20);
    }
    fake_hal_queue_transition(KEY_VOLUME_DOWN, false, now_ms);
    wait_ms(40);
    CHECK(title_is("Now Playing"));
    CHECK(fake_hal_audio_volume() + 3 < volume);
    CHECK_EQUAL(first, app_player_status().track);
}

static void a_side_hold_names_the_skip(void)
{
    play_a_song();
    tap(KEY_VOLUME_UP);
    hold(KEY_VOLUME_UP, 400);
    CHECK(app_toast_text() != NULL);
    CHECK(strcmp(app_toast_text(), i18n_text(STR_BUTTON_NEXT)) == 0);
}

static void a_side_tap_on_now_playing_changes_the_volume_one_step(void)
{
    play_a_song();
    int volume = fake_hal_audio_volume();
    uint16_t track = app_player_status().track;
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
    tap(KEY_VOLUME_DOWN);
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    CHECK_EQUAL(track, app_player_status().track);
}

static void a_side_hold_skips_with_the_screen_off(void)
{
    play_a_song();
    double_click();
    CHECK(!title_is("Now Playing"));
    int volume = fake_hal_audio_volume();
    uint16_t first = app_player_status().track;
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    tap(KEY_VOLUME_UP);
    hold(KEY_VOLUME_UP, 400);
    CHECK(app_player_status().track != first);
    CHECK_EQUAL(2, app_player_status().place.number);
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    wait_ms(500);
    if (fake_hal_display_on()) {
        tap(KEY_POWER);
    }
    tap(KEY_VOLUME_DOWN);
    hold(KEY_VOLUME_DOWN, 400);
    CHECK_EQUAL(first, app_player_status().track);
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    wait_ms(500);
    int seeks = fake_hal_audio_seek_count();
    if (fake_hal_display_on()) {
        tap(KEY_POWER);
    }
    tap(KEY_VOLUME_UP);
    hold(KEY_VOLUME_UP, 1100);
    CHECK(fake_hal_audio_seek_count() > seeks);
    CHECK_EQUAL(first, app_player_status().track);
    CHECK_EQUAL(volume, fake_hal_audio_volume());
}

static void volume_down_held_for_a_turn_never_skips(void)
{
    static const int passes[] = {2, 18};
    for (int late = 0; late < 2; late++) {
        play_a_song();
        tap(KEY_VOLUME_UP);
        hold(KEY_VOLUME_UP, 400);
        uint16_t second = app_player_status().track;
        int volume = fake_hal_audio_volume();
        fake_hal_queue_transition(KEY_VOLUME_DOWN, true, now_ms);
        for (int pass = 0; pass < passes[late]; pass++) {
            wait_ms(20);
        }
        fake_hal_queue_wheel(-1, CLICK_MS, now_ms);
        for (int pass = 0; pass < 50; pass++) {
            wait_ms(20);
        }
        fake_hal_queue_transition(KEY_VOLUME_DOWN, false, now_ms);
        settle();
        CHECK(!title_is("Now Playing"));
        CHECK_EQUAL(second, app_player_status().track);
        CHECK_EQUAL(volume, fake_hal_audio_volume());
    }
}

static void a_side_hold_on_the_clock_screen_skips_without_changing_volume(void)
{
    play_a_song();
    uint16_t track = app_player_status().track;
    int volume = fake_hal_audio_volume();
    CHECK(screen_stack_apply(
        &app.stack, screen_action_push(&app_screens.modules.format.set_clock.screen), now_ms));
    wait_ms(20);
    hold(KEY_VOLUME_UP, 1000);
    CHECK_EQUAL(track, app_player_status().track);
    CHECK(fake_hal_audio_volume() > volume + 2);
    int raised = fake_hal_audio_volume();
    wait_ms(500);
    tap(KEY_VOLUME_UP);
    hold(KEY_VOLUME_UP, 400);
    CHECK(app_player_status().track != track);
    CHECK_EQUAL(raised, fake_hal_audio_volume());
    CHECK(title_is("Date & time"));
}

static void side_holds_can_keep_changing_the_volume(void)
{
    Settings settings = settings_defaults();
    settings.button_actions[PLAYBACK_VOLUME_UP_HOLD] = BUTTON_ACTION_VOLUME_UP;
    settings.button_actions[PLAYBACK_VOLUME_DOWN_HOLD] = BUTTON_ACTION_VOLUME_DOWN;
    start_with_buttons(&settings);
    play_first_song();
    int volume = fake_hal_audio_volume();
    uint16_t track = app_player_status().track;
    hold(KEY_VOLUME_UP, 1500);
    CHECK(fake_hal_audio_volume() > volume + 2);
    volume = fake_hal_audio_volume();
    hold(KEY_VOLUME_DOWN, 1500);
    CHECK(fake_hal_audio_volume() < volume - 2);
    CHECK_EQUAL(track, app_player_status().track);
}

static void song_actions_on_now_playing_skip_both_ways(void)
{
    play_a_song();
    uint16_t first = app_player_status().track;
    for (int row = 3; row <= 4; row++) {
        hold(KEY_PLAY, 900);
        CHECK(!title_is("Now Playing"));
        wait_ms(3000);
        for (int click = 0; click < row; click++) {
            turn(1);
        }
        tap(KEY_PLAY);
        CHECK(title_is("Now Playing"));
        CHECK(app_toast_text() != NULL);
        CHECK_EQUAL(row == 3, app_player_status().track != first);
        settle();
    }
}

static void hold_center_on_now_playing_replaces_into_quick_settings_and_lyrics(void)
{
    play_a_song();
    int depth = app_screen_depth();
    static const char *const TARGETS[] = {"Quick Settings", "Lyrics"};
    for (int target = 0; target < 2; target++) {
        hold(KEY_PLAY, 900);
        CHECK(!title_is("Now Playing"));
        for (int step = 0; step <= target; step++) {
            turn(1);
        }
        tap(KEY_PLAY);
        settle();
        CHECK(title_is(TARGETS[target]));
        CHECK_EQUAL(depth + 1, app_screen_depth());
        double_click();
        CHECK(title_is("Now Playing"));
        CHECK_EQUAL(depth, app_screen_depth());
    }
}

static uint32_t cue_hash(void)
{
    const Theme *theme = app_theme();
    Rect cue = now_playing_frame(theme, false).cue;
    uint32_t hash = HASH_START;
    for (int y = cue.y; y < cue.y + cue.height; y++) {
        for (int x = cue.x; x < cue.x + cue.width; x++) {
            uint16_t pixel = fake_hal_pixel(x, y);
            hash = hash_update(hash, &pixel, sizeof pixel);
        }
    }
    return hash;
}

static void remapping_side_right_hides_the_now_playing_quick_settings_cue(void)
{
    for (int remapped = 0; remapped < 2; remapped++) {
        Settings settings = settings_defaults();
        settings.appearance = APPEARANCE_GRAPHITE;
        settings_set_now_playing_style(&settings, NOW_PLAYING_COVER);
        if (remapped) {
            settings.wheel_buttons[WHEEL_BUTTON_SIDE_RIGHT] = BUTTON_ACTION_NONE;
        }
        start_with_buttons(&settings);
        play_first_song();
        tap(KEY_PLAY);
        settle();
        CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
        uint32_t shown = cue_hash();
        app_screens.now_playing.config.quick_settings = NULL;
        app_screens.now_playing.screen.redraw = true;
        app_render_state.render_urgent = true;
        wait_ms(100);
        uint32_t without = cue_hash();
        CHECK_EQUAL(remapped != 0, shown == without);
    }
}

static void lock_buttons(void)
{
    fake_hal_queue_transition(KEY_PLAY, true, now_ms);
    fake_hal_queue_transition(KEY_POWER, true, now_ms + 5);
    for (int pass = 0; pass < 60; pass++) {
        wait_ms(20);
    }
    fake_hal_queue_transition(KEY_POWER, false, now_ms);
    fake_hal_queue_transition(KEY_PLAY, false, now_ms + 5);
    settle();
}

static void a_locked_side_hold_never_skips(void)
{
    for (int dark = 0; dark < 2; dark++) {
        play_a_song();
        lock_buttons();
        CHECK(app_input_state.lock.locked);
        if (dark) {
            tap(KEY_POWER);
        }
        uint16_t track = app_player_status().track;
        int volume = fake_hal_audio_volume();
        hold(KEY_VOLUME_UP, 1500);
        hold(KEY_VOLUME_DOWN, 1500);
        CHECK_EQUAL(track, app_player_status().track);
        CHECK_EQUAL(volume, fake_hal_audio_volume());
    }
}

static void a_dark_or_locked_wheel_never_scrubs(void)
{
    play_a_song();
    int seeks = fake_hal_audio_seek_count();
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    turn(2);
    settle();
    tap(KEY_POWER);
    settle();
    CHECK(fake_hal_display_on());
    lock_buttons();
    CHECK(app_input_state.lock.locked);
    turn(2);
    CHECK(!scrub()->active);
    settle();
    CHECK_EQUAL(seeks, fake_hal_audio_seek_count());
}

static void leaving_now_playing_drops_a_scrub(void)
{
    play_a_song();
    int seeks = fake_hal_audio_seek_count();
    turn(1);
    fake_hal_queue_transition(KEY_VOLUME_DOWN, true, now_ms);
    wait_ms(40);
    turn(-1);
    fake_hal_queue_transition(KEY_VOLUME_DOWN, false, now_ms);
    settle();
    CHECK(!title_is("Now Playing"));
    CHECK(!scrub()->active);
    CHECK_EQUAL(seeks, fake_hal_audio_seek_count());
}

static void wheel_and_double_click_choices_apply(void)
{
    Settings settings = settings_defaults();
    settings.wheel_buttons[WHEEL_BUTTON_TURN] = BUTTON_CHORD_VOLUME;
    settings.wheel_buttons[WHEEL_BUTTON_DOUBLE_CENTER] = BUTTON_ACTION_HOME;
    start_with_buttons(&settings);
    play_first_song();
    int volume = fake_hal_audio_volume();
    turn(1);
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
    double_click();
    CHECK(title_is("Home"));
}

static void one_click_skips_a_track_even_after_a_pause_or_reversal(void)
{
    Settings settings = settings_defaults();
    settings.wheel_buttons[WHEEL_BUTTON_TURN] = BUTTON_CHORD_SKIP;
    start_with_buttons(&settings);
    choose_albums();
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    wait_ms(400);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(1, app_player_status().place.number);
    turn(1);
    CHECK_EQUAL(2, app_player_status().place.number);
    turn(-1);
    CHECK_EQUAL(1, app_player_status().place.number);
    wait_ms(2000);
    turn(1);
    CHECK_EQUAL(2, app_player_status().place.number);
}

static void turning_double_click_off_makes_a_click_act_at_once(void)
{
    Settings settings = settings_defaults();
    settings.wheel_buttons[WHEEL_BUTTON_DOUBLE_CENTER] = BUTTON_ACTION_NONE;
    start_with_buttons(&settings);
    click();
    click();
    CHECK(title_is("Cover Flow"));
}

static void a_button_wakes_the_screen_and_a_turn_does_not(void)
{
    play_a_song();
    int volume = fake_hal_audio_volume();
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    turn(1);
    CHECK(!fake_hal_display_on());
    tap(KEY_VOLUME_UP);
    settle();
    CHECK(fake_hal_display_on());
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
}

static void tapping_center_with_the_screen_off_wakes_without_pausing(void)
{
    play_a_song();
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    tap(KEY_PLAY);
    CHECK(fake_hal_display_on());
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    settle();
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);

    uint16_t track = app_player_status().track;
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    fake_hal_queue_transition(KEY_PLAY, true, now_ms);
    wait_ms(40);
    tap(KEY_VOLUME_UP);
    fake_hal_queue_transition(KEY_PLAY, false, now_ms);
    wait_ms(40);
    CHECK(fake_hal_display_on());
    CHECK(app_player_status().track != track);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);

    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    tap(KEY_PLAY);
    CHECK(fake_hal_display_on());
    settle();
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);

    Settings custom = settings_defaults();
    custom.wheel_buttons[WHEEL_BUTTON_DOUBLE_CENTER] = BUTTON_ACTION_HOME;
    start_with_buttons(&custom);
    play_first_song();
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    tap(KEY_PLAY);
    CHECK(fake_hal_display_on());
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK(title_is("Now Playing"));
    settle();
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK(title_is("Now Playing"));

    Settings dark = settings_defaults();
    dark.buttons_wake = false;
    start_with_buttons(&dark);
    play_first_song();
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    tap(KEY_PLAY);
    CHECK(!fake_hal_display_on());
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
}

static void waking_with_a_custom_double_click_never_selects_a_menu_item(void)
{
    Settings settings = settings_defaults();
    settings.wheel_buttons[WHEEL_BUTTON_DOUBLE_CENTER] = BUTTON_ACTION_HOME;
    start_with_buttons(&settings);
    CHECK(title_is("Home"));
    CHECK_EQUAL(PLAYER_IDLE, app_player_status().state);
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    tap(KEY_PLAY);
    CHECK(fake_hal_display_on());
    settle();
    CHECK(title_is("Home"));
    CHECK_EQUAL(PLAYER_IDLE, app_player_status().state);

    start_with_buttons(&settings);
    play_first_song();
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    double_click();
    CHECK(title_is("Home"));
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    tap(KEY_PLAY);
    CHECK(fake_hal_display_on());
    settle();
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
}

static void turns_that_waited_during_a_stall_move_one_row(void)
{
    open_albums();
    for (int click = 0; click < 3; click++) {
        fake_hal_queue_wheel(6, 20, now_ms);
    }
    wait_ms(WHEEL_STALE_MS + 700);
    settle();
    turn(-1);
    turn(-1);
    turn(-1);
    settle();
    CHECK(!app_theme()->back_selected);
    turn(-1);
    settle();
    CHECK(app_theme()->back_selected);
}

static void a_fast_spin_coalesces_across_a_browse_list_and_clamps_at_the_bottom(void)
{
    open_albums();
    fake_hal_queue_wheel(3, 20, now_ms);
    wait_ms(20);
    CHECK_EQUAL(3, app_screens.browse.screens[0].list.selected);
    CHECK(!app_theme()->back_selected);
    fake_hal_queue_wheel(8, 20, now_ms);
    wait_ms(20);
    CHECK_EQUAL(FIXTURE_ALBUMS - 1, app_screens.browse.screens[0].list.selected);
    CHECK(!app_theme()->back_selected);
    settle();
    turn(1);
    settle();
    CHECK(app_theme()->back_selected);
}

static void now_playing_shows_logo_instead_of_inaccessible_back_icon(void)
{
    open_albums();
    CHECK(app_render_state.status_bar.back != NULL);
    play_a_song();
    CHECK(app_render_state.status_bar.back == NULL);
    CHECK(!app_theme()->back_selected);
}

static void a_multi_detent_turn_scrubs_now_playing_by_all_steps(void)
{
    play_a_song();
    fake_hal_queue_wheel(1, CLICK_MS, now_ms);
    wait_ms(CLICK_MS);
    uint32_t one_step = scrub()->target_ms - scrub()->base_ms;
    play_a_song();
    fake_hal_queue_wheel(3, CLICK_MS, now_ms);
    wait_ms(CLICK_MS);
    CHECK(scrub()->active);
    CHECK_EQUAL(3u * one_step, scrub()->target_ms - scrub()->base_ms);
}
#else
static void side_keys_still_move_in_menus_without_a_back_item(void)
{
    start_with(NULL);
    int volume = fake_hal_audio_volume();
    tap(KEY_PLAY);
    CHECK(title_is("Music"));
    tap(KEY_VOLUME_UP);
    tap(KEY_PLAY);
    CHECK(title_is("Albums"));
    tap(KEY_BACK);
    CHECK(title_is("Music"));
    CHECK_EQUAL(volume, fake_hal_audio_volume());
}
#endif

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_new_player_starts_in_the_board_direction),
        TEST_CASE(a_saved_direction_wins_over_the_board_direction),
#if BOARD_INPUT_HAS_WHEEL
        TEST_CASE(side_keys_change_the_volume_in_menus_and_leave_the_list_alone),
        TEST_CASE(side_keys_follow_the_chosen_volume_steps_in_menus),
        TEST_CASE(volume_down_acts_on_release_and_holding_repeats),
        TEST_CASE(volume_down_with_a_turn_still_goes_back_without_changing_the_volume),
        TEST_CASE(lists_go_from_the_first_row_to_back_to_the_last_row),
        TEST_CASE(a_fast_spin_up_stops_on_back),
        TEST_CASE(every_home_screen_can_be_left_with_the_wheel_and_center),
        TEST_CASE(every_music_screen_can_be_left_with_the_wheel_and_center),
        TEST_CASE(every_settings_screen_can_be_left_with_the_wheel_and_center),
        TEST_CASE(now_playing_is_left_from_its_hold_center_menu),
        TEST_CASE(now_playing_shows_logo_instead_of_inaccessible_back_icon),
        TEST_CASE(full_cover_only_overlays_the_header_in_portrait),
        TEST_CASE(turns_that_waited_during_a_stall_move_one_row),
        TEST_CASE(a_fast_spin_coalesces_across_a_browse_list_and_clamps_at_the_bottom),
        TEST_CASE(a_multi_detent_turn_scrubs_now_playing_by_all_steps),
        TEST_CASE(two_clicks_go_back_from_the_middle_of_a_list),
        TEST_CASE(a_single_click_pauses_at_the_documented_deadline),
        TEST_CASE(a_second_press_inside_the_window_can_finish_after_it),
        TEST_CASE(two_clicks_leave_now_playing_without_pausing),
        TEST_CASE(a_nudge_of_the_wheel_never_spoils_a_double_click),
        TEST_CASE(a_click_on_back_or_on_home_acts_at_once),
        TEST_CASE(a_click_then_a_turn_keeps_their_order),
        TEST_CASE(center_immediately_after_one_detent_opens_the_highlighted_row),
        TEST_CASE(a_turn_on_now_playing_scrubs_at_once),
        TEST_CASE(a_turn_still_scrubs_after_a_long_rest),
        TEST_CASE(turning_with_center_held_never_scrubs),
        TEST_CASE(center_during_a_scrub_jumps_there_without_pausing),
        TEST_CASE(a_side_hold_skips_once_on_now_playing),
        TEST_CASE(the_side_key_skip_threshold_is_three_hundred_ms),
        TEST_CASE(a_side_tap_and_hold_scrolls_the_volume_without_skipping),
        TEST_CASE(a_side_tap_and_hold_scrolls_volume_from_screen_off_even_when_waking),
        TEST_CASE(volume_down_with_a_turn_does_not_arm_repeat_and_repeat_ignores_turns),
        TEST_CASE(a_side_hold_names_the_skip),
        TEST_CASE(a_side_tap_on_now_playing_changes_the_volume_one_step),
        TEST_CASE(a_side_hold_skips_with_the_screen_off),
        TEST_CASE(volume_down_held_for_a_turn_never_skips),
        TEST_CASE(a_side_hold_on_the_clock_screen_skips_without_changing_volume),
        TEST_CASE(side_holds_can_keep_changing_the_volume),
        TEST_CASE(song_actions_on_now_playing_skip_both_ways),
        TEST_CASE(hold_center_on_now_playing_replaces_into_quick_settings_and_lyrics),
        TEST_CASE(remapping_side_right_hides_the_now_playing_quick_settings_cue),
        TEST_CASE(a_locked_side_hold_never_skips),
        TEST_CASE(a_dark_or_locked_wheel_never_scrubs),
        TEST_CASE(leaving_now_playing_drops_a_scrub),
        TEST_CASE(wheel_and_double_click_choices_apply),
        TEST_CASE(one_click_skips_a_track_even_after_a_pause_or_reversal),
        TEST_CASE(turning_double_click_off_makes_a_click_act_at_once),
        TEST_CASE(a_button_wakes_the_screen_and_a_turn_does_not),
        TEST_CASE(tapping_center_with_the_screen_off_wakes_without_pausing),
        TEST_CASE(waking_with_a_custom_double_click_never_selects_a_menu_item),
#else
        TEST_CASE(side_keys_still_move_in_menus_without_a_back_item),
#endif
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
