#include <stdio.h>
#include <string.h>

#include "app/app.h"
#include "app_internal.h"
#include "app_state.h"
#include "card_files.h"
#include "check.h"
#include "core/wheel_turn.h"
#include "cover_cache.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "library_store.h"
#include "music_check.h"
#include "music_record.h"
#include "music_walk.h"
#include "screens/now_playing_screen.h"
#include "settings/settings.h"
#include "settings_store.h"

enum {
    CLICK_MS = 150,
    HOME_ROWS = 6,
    HOME_SETTINGS = 5,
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

static void open_albums(void)
{
    start_with(NULL);
    tap(KEY_PLAY);
    CHECK(title_is("Music"));
    tap(KEY_PLAY);
    CHECK(title_is("Albums"));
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
    CHECK_EQUAL(app_player_status().volume_steps + 1, app.status_bar.level);
    CHECK(app.status_bar.volume != NULL && app.status_bar.clock == NULL);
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
    CHECK_EQUAL(0, app.status_bar.level);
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
    CHECK(title_is("Albums"));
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
        check_row("Home", row);
    }
}

static void check_settings_group(int group)
{
    for (int row = 0; row < GROUP_ROWS; row++) {
        start_with(NULL);
        CHECK_EQUAL(1, open_row(HOME_SETTINGS));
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

static void full_screen_styles_show_back_after_a_key_and_hide_it_again(void)
{
    Settings settings = settings_defaults();
    settings_set_now_playing_style(&settings, NOW_PLAYING_EDGE_TO_EDGE);
    start_with(&settings);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    wait_ms(400);
    CHECK(title_is("Now Playing"));
    CHECK(app.header_over);
    for (int pass = 0; pass < 100; pass++) {
        wait_ms(50);
    }
    CHECK(!app.header_over);
    turn(1);
    CHECK(app.header_over);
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
#else
static void side_keys_still_move_in_menus_without_a_back_item(void)
{
    start_with(NULL);
    int volume = fake_hal_audio_volume();
    tap(KEY_PLAY);
    CHECK(title_is("Music"));
    tap(KEY_VOLUME_UP);
    tap(KEY_PLAY);
    CHECK(title_is("Artists"));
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
        TEST_CASE(volume_down_acts_on_release_and_holding_repeats),
        TEST_CASE(volume_down_with_a_turn_still_goes_back_without_changing_the_volume),
        TEST_CASE(lists_go_from_the_first_row_to_back_to_the_last_row),
        TEST_CASE(a_fast_spin_up_stops_on_back),
        TEST_CASE(every_home_screen_can_be_left_with_the_wheel_and_center),
        TEST_CASE(every_music_screen_can_be_left_with_the_wheel_and_center),
        TEST_CASE(every_settings_screen_can_be_left_with_the_wheel_and_center),
        TEST_CASE(now_playing_is_left_from_its_hold_center_menu),
        TEST_CASE(full_screen_styles_show_back_after_a_key_and_hide_it_again),
        TEST_CASE(turns_that_waited_during_a_stall_move_one_row),
#else
        TEST_CASE(side_keys_still_move_in_menus_without_a_back_item),
#endif
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
