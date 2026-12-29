#include <string.h>

#include "app/app.h"
#include "app_internal.h"
#include "card_files.h"
#include "check.h"
#include "core/i18n.h"
#include "cover_cache.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "library_store.h"
#include "music_menu.h"
#include "screens/now_playing_screen.h"
#include "settings/rocker.h"
#include "settings/settings.h"
#include "settings_screens.h"
#include "settings_store.h"
#include "ui/theme.h"
#include "wheel_tap.h"

enum {
    MEDIUM_GAIN_STEPS = HAL_AUDIO_MEDIUM_ABOVE_LOW_DB,
    HIGH_GAIN_STEPS = HAL_AUDIO_HIGH_ABOVE_LOW_DB
};

static uint32_t now_ms;

static void step(void)
{
    fake_hal_set_milliseconds(now_ms);
    app_step();
}

static void wait_ms(uint32_t duration)
{
    now_ms += duration;
    step();
}

static void tap(Key key)
{
    fake_hal_queue_transition(key, true, now_ms);
    fake_hal_queue_transition(key, false, now_ms + 30);
    wait_ms(40);
    if (key == KEY_POWER) {
        wait_ms(300);
    }
}

static void move(int direction)
{
#if BOARD_INPUT_HAS_WHEEL
    fake_hal_queue_wheel((int8_t)direction, 150, now_ms);
    wait_ms(150);
    if (app_theme()->back_selected) {
        move(direction);
    }
#else
    tap(direction > 0 ? KEY_VOLUME_UP : KEY_VOLUME_DOWN);
#endif
}

static void hold(Key key, uint32_t duration)
{
    fake_hal_queue_transition(key, true, now_ms);
    for (uint32_t elapsed = 0; elapsed < duration; elapsed += 40) {
        wait_ms(40);
    }
    fake_hal_queue_transition(key, false, now_ms);
    wait_ms(40);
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
}

static void start_with(Settings chosen)
{
    fake_hal_reset();
    add_player_files();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    uint8_t buttons[SETTINGS_BUTTONS_FILE_SIZE];
    chosen = plain_buttons(chosen);
    settings_encode(&chosen, bytes);
    settings_buttons_encode(&chosen, buttons);
    CHECK(hal_internal_file_write(SETTINGS_STORE_PATH, bytes, sizeof bytes));
    CHECK(hal_internal_file_write(SETTINGS_BUTTONS_PATH, buttons, sizeof buttons));
    now_ms = 1000;
    fake_hal_set_milliseconds(now_ms);
    app_start();
    wait_ms(1200);
    tap(KEY_PLAY);
    for (int row = 0; row < music_row(MUSIC_ALBUMS); row++) {
        move(!BOARD_INPUT_HAS_WHEEL && rocker_swapped_in(chosen.orientation) ? -1 : 1);
    }
    tap(KEY_PLAY);
    CHECK(strcmp(app_screen_title(), "Albums") == 0);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    wait_ms(400);
    CHECK(strcmp(app_screen_title(), "Now Playing") == 0);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
}

static void double_power_locks_and_unlocks_without_entering_standby(void)
{
    Settings settings = settings_defaults();
    settings.standby_enabled = true;
    start_with(settings);
    for (int pass = 0; pass < 2; pass++) {
        hold(KEY_POWER, 80);
        wait_ms(pass ? 250 : 90);
        CHECK(fake_hal_display_on());
        hold(KEY_POWER, 80);
        wait_ms(400);
        CHECK_EQUAL(pass == 0, app_input_state.lock.locked);
        CHECK(!app_power_state.power.standby_active);
        CHECK(fake_hal_display_on());
        tap(KEY_PLAY);
        CHECK_EQUAL(pass == 0 ? PLAYER_PLAYING : PLAYER_PAUSED, app_player_status().state);
    }
}

static void power_uses_the_second_press_time_even_after_a_slow_frame(void)
{
    for (int gap = 299; gap <= 300; gap++) {
        start_with(settings_defaults());
        fake_hal_queue_transition(KEY_POWER, true, now_ms);
        fake_hal_queue_transition(KEY_POWER, false, now_ms + 80);
        wait_ms(80);
        now_ms += (uint32_t)gap;
        hold(KEY_POWER, 80);
        wait_ms(300);
        CHECK_EQUAL(gap < 300, app_input_state.lock.locked);
        CHECK(fake_hal_display_on());
        if (app_input_state.lock.locked) {
            hold(KEY_POWER, 80);
            hold(KEY_POWER, 80);
        }
    }
}

static void a_play_tap_between_power_taps_cancels_the_lock_gesture(void)
{
    start_with(settings_defaults());
    hold(KEY_POWER, 80);
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    hold(KEY_POWER, 80);
    wait_ms(300);
    CHECK(!fake_hal_display_on());
    CHECK(!app_input_state.lock.locked);
}

static void power_wakes_at_once_and_a_second_tap_locks(void)
{
    start_with(settings_defaults());
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    hold(KEY_POWER, 80);
    CHECK(fake_hal_display_on());
    hold(KEY_POWER, 80);
    CHECK(app_input_state.lock.locked);
    CHECK(fake_hal_display_on());
    hold(KEY_POWER, 80);
    hold(KEY_POWER, 80);
    CHECK(!app_input_state.lock.locked);
}

#if !BOARD_INPUT_HAS_WHEEL
static void portrait_quick_menu_follows_the_list_direction_in_both_rotations(void)
{
    Settings settings = settings_defaults();
    settings.button_actions[PLAYBACK_PLAY_TAP] = BUTTON_ACTION_QUICK_MENU;
    for (int flip = 0; flip < 2; flip++) {
        settings.orientation = flip ? ORIENTATION_PORTRAIT_FLIPPED : ORIENTATION_PORTRAIT;
        start_with(settings);
        Key top = flip ? KEY_VOLUME_DOWN : KEY_VOLUME_UP;
        Key bottom = flip ? KEY_VOLUME_UP : KEY_VOLUME_DOWN;
        tap(KEY_PLAY);
        CHECK_EQUAL(QUICK_PLAY, app_screens.now_playing.quick.action);
        tap(top);
        CHECK_EQUAL(QUICK_PREVIOUS, app_screens.now_playing.quick.action);
        tap(bottom);
        CHECK_EQUAL(QUICK_PLAY, app_screens.now_playing.quick.action);
        tap(KEY_BACK);
        int volume = fake_hal_audio_volume();
        tap(top);
        CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
    }
}

static void song_actions_offer_quick_menu_without_moving_the_management_actions_from_the_end(void)
{
    start_with(settings_defaults());
    hold(KEY_PLAY, 800);
    SongActions *actions = &app_screens.browse.song_actions;
    int count = actions->menu.config.item_count;
    CHECK(count > SONG_ACTION_FAVORITE + 1);
    if (count <= SONG_ACTION_FAVORITE + 1) {
        return;
    }
    CHECK(strcmp(actions->items[count - 1].label, i18n_text(STR_DELETE_FILE_ASK)) == 0);
    CHECK(strcmp(actions->items[count - 2].label, i18n_text(STR_HIDE_TRACK)) == 0);
    int row = SONG_ACTION_FAVORITE + 1;
    CHECK(strcmp(actions->items[row].label, i18n_text(STR_QUICK_MENU)) == 0);
    for (int i = 0; i < row; i++) {
        move(1);
    }
    tap(KEY_PLAY);
    CHECK_EQUAL(QUICK_PLAY, app_screens.now_playing.quick.action);
    move(-1);
    CHECK_EQUAL(QUICK_PREVIOUS, app_screens.now_playing.quick.action);
    tap(KEY_BACK);
    CHECK_EQUAL(QUICK_CLOSED, app_screens.now_playing.quick.action);
    CHECK(strcmp(app_screen_title(), "Now Playing") == 0);
}
#endif

static void an_assigned_quick_menu_honors_play_and_volume_without_remapping_them(void)
{
    Settings settings = settings_defaults();
    settings.button_actions[PLAYBACK_PLAY_TAP] = BUTTON_ACTION_QUICK_MENU;
    start_with(settings);
    int volume = fake_hal_audio_volume();
    uint16_t track = app_player_status().track;
    tap(KEY_PLAY);
    CHECK_EQUAL(QUICK_PLAY, app_screens.now_playing.quick.action);
    move(1);
    CHECK_EQUAL(QUICK_NEXT, app_screens.now_playing.quick.action);
    CHECK_EQUAL(track, app_player_status().track);
    tap(KEY_PLAY);
    CHECK_EQUAL(QUICK_CLOSED, app_screens.now_playing.quick.action);
    CHECK(track != app_player_status().track);
    CHECK_EQUAL(volume, fake_hal_audio_volume());
}

static void default_controls_still_pause_change_volume_and_open_quick_settings(void)
{
    start_with(settings_defaults());
    int volume = fake_hal_audio_volume();
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    tap(KEY_MENU);
    CHECK(strcmp(app_screen_title(), "Quick Settings") == 0);
}

static void a_custom_play_tap_runs_once_without_also_pausing(void)
{
    Settings settings = settings_defaults();
    settings.button_actions[PLAYBACK_PLAY_TAP] = BUTTON_ACTION_VOLUME_UP;
    start_with(settings);
    int volume = fake_hal_audio_volume();
    int plays = fake_hal_audio_play_count();
    tap(KEY_PLAY);
    wait_ms(400);
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK_EQUAL(plays, fake_hal_audio_play_count());
}

static void a_custom_play_hold_runs_once_without_the_tap_action(void)
{
    Settings settings = settings_defaults();
    settings.button_actions[PLAYBACK_PLAY_TAP] = BUTTON_ACTION_VOLUME_UP;
    settings.button_actions[PLAYBACK_PLAY_HOLD] = BUTTON_ACTION_NEXT;
    start_with(settings);
    int volume = fake_hal_audio_volume();
    int plays = fake_hal_audio_play_count();
    hold(KEY_PLAY, 2400);
    CHECK_EQUAL(plays + 1, fake_hal_audio_play_count());
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
}

static void a_button_can_skip_to_the_next_and_previous_album(void)
{
    Settings settings = settings_defaults();
    settings.button_actions[PLAYBACK_PLAY_HOLD] = BUTTON_ACTION_NEXT;
    settings.button_actions[PLAYBACK_PLAY_TAP] = BUTTON_ACTION_PREVIOUS_ALBUM;
    settings.button_actions[PLAYBACK_MENU_TAP] = BUTTON_ACTION_NEXT_ALBUM;
    settings.repeat = REPEAT_ALL;
    start_with(settings);
    int first = app_player_status().track;
    for (int album = 0; album < 2; album++) {
        hold(KEY_PLAY, 1000);
        CHECK(app_player_status().track != first);
        tap(album == 0 ? KEY_MENU : KEY_PLAY);
        wait_ms(400);
        CHECK_EQUAL(first, app_player_status().track);
        CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    }
}

static void holding_a_mapped_skip_does_not_skip_again_on_repeat_events(void)
{
    Settings settings = settings_defaults();
    settings.button_actions[PLAYBACK_VOLUME_UP_HOLD] = BUTTON_ACTION_NEXT;
    start_with(settings);
    int volume = fake_hal_audio_volume();
    int plays = fake_hal_audio_play_count();
    hold(KEY_VOLUME_UP, 2600);
    CHECK_EQUAL(plays + 1, fake_hal_audio_play_count());
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
}

static void an_audio_mapping_works_with_the_screen_off_without_waking_it(void)
{
    Settings settings = settings_defaults();
    settings.button_actions[PLAYBACK_PLAY_TAP] = BUTTON_ACTION_NEXT;
    start_with(settings);
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    int plays = fake_hal_audio_play_count();
    tap(KEY_PLAY);
    CHECK_EQUAL(plays + 1, fake_hal_audio_play_count());
    CHECK(!fake_hal_display_on());
}

static void a_navigation_mapping_wakes_the_screen_and_opens_its_destination(void)
{
    Settings settings = settings_defaults();
    settings.button_actions[PLAYBACK_MENU_TAP] = BUTTON_ACTION_UP_NEXT;
    start_with(settings);
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    tap(KEY_MENU);
    CHECK(fake_hal_display_on());
    CHECK(strcmp(app_screen_title(), "Up Next") == 0);
}

static void a_home_mapping_wakes_the_screen_before_showing_home(void)
{
    Settings settings = settings_defaults();
    settings.button_actions[PLAYBACK_MENU_TAP] = BUTTON_ACTION_HOME;
    start_with(settings);
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    tap(KEY_MENU);
    CHECK(fake_hal_display_on());
    CHECK(strcmp(app_screen_title(), "Home") == 0);
}

static bool volume_is_shown(void)
{
    const NowPlayingScreen *playing = &app_screens.now_playing;
    return playing->feedback == NOW_PLAYING_FEEDBACK_VOLUME &&
           now_playing_feedback_visible(playing->feedback, playing->feedback_started_ms, now_ms);
}

static void a_button_set_to_change_the_volume_shows_it(void)
{
    Settings settings = settings_defaults();
    settings.button_actions[PLAYBACK_VOLUME_UP_HOLD] = BUTTON_ACTION_VOLUME_UP;
    settings.button_actions[PLAYBACK_PLAY_HOLD] = BUTTON_ACTION_VOLUME_DOWN;
    start_with(settings);
    static const Key keys[] = {KEY_VOLUME_UP, KEY_PLAY};
    for (int index = 0; index < 2; index++) {
        wait_ms(NOW_PLAYING_VOLUME_FEEDBACK_MS);
        CHECK(!volume_is_shown());
        int volume = fake_hal_audio_volume();
        hold(keys[index], 900);
        CHECK(volume != fake_hal_audio_volume());
        CHECK(volume_is_shown());
    }
}

static void a_held_volume_button_does_nothing_more_on_the_page_it_opens(void)
{
    static const Key keys[] = {KEY_VOLUME_UP, KEY_VOLUME_DOWN};
    static const PlaybackButton holds[] = {PLAYBACK_VOLUME_UP_HOLD, PLAYBACK_VOLUME_DOWN_HOLD};
    static const ButtonAction actions[] = {BUTTON_ACTION_HOME, BUTTON_ACTION_UP_NEXT};
    for (int index = 0; index < 4; index++) {
        Settings settings = settings_defaults();
        settings.button_actions[holds[index % 2]] = (uint8_t)actions[index / 2];
        start_with(settings);
        int volume = fake_hal_audio_volume();
        uint16_t track = app_player_status().track;
        hold(keys[index % 2], 2400);
        CHECK(strcmp(app_screen_title(), index < 2 ? "Home" : "Up Next") == 0);
        CHECK_EQUAL(volume, fake_hal_audio_volume());
        tap(KEY_PLAY);
        wait_ms(400);
        CHECK(strcmp(app_screen_title(), "Now Playing") == 0);
        CHECK_EQUAL(track, app_player_status().track);
        tap(keys[index % 2]);
        CHECK(volume != fake_hal_audio_volume());
    }
}

#if BOARD_INPUT_HAS_WHEEL
static void side_button_actions_leave_the_wheel_changing_volume(void)
{
    Settings settings = settings_defaults();
    settings.button_actions[PLAYBACK_VOLUME_UP_TAP] = BUTTON_ACTION_NEXT;
    settings.button_actions[PLAYBACK_VOLUME_DOWN_TAP] = BUTTON_ACTION_PREVIOUS;
    settings.button_actions[PLAYBACK_MENU_TAP] = BUTTON_ACTION_HOME;
    start_with(settings);
    int volume = fake_hal_audio_volume();
    int plays = fake_hal_audio_play_count();
    fake_hal_queue_wheel(2, 150, now_ms);
    wait_ms(40);
    CHECK_EQUAL(volume + 2, fake_hal_audio_volume());
    fake_hal_queue_wheel(-1, 150, now_ms);
    wait_ms(40);
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
    CHECK_EQUAL(plays, fake_hal_audio_play_count());
    CHECK(strcmp(app_screen_title(), "Now Playing") == 0);
    fake_hal_queue_transition(KEY_VOLUME_DOWN, true, now_ms);
    wait_ms(40);
    fake_hal_queue_wheel(1, 150, now_ms);
    wait_ms(40);
    fake_hal_queue_transition(KEY_VOLUME_DOWN, false, now_ms);
    wait_ms(40);
    CHECK(strcmp(app_screen_title(), "Quick Settings") == 0);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    tap(KEY_BACK);
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(plays + 1, fake_hal_audio_play_count());
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
}
#endif

static void reset_buttons_restores_the_live_controls_and_saved_defaults(void)
{
    Settings settings = settings_defaults();
    settings.button_actions[PLAYBACK_PLAY_TAP] = BUTTON_ACTION_VOLUME_UP;
    settings.volume_chords[0] = BUTTON_CHORD_VOLUME;
    settings.volume_chords[1] = BUTTON_CHORD_OFF;
    start_with(settings);
    hold(KEY_BACK, 1000);
    move(-1);
    tap(KEY_PLAY);
    CHECK(strcmp(app_screen_title(), "Settings") == 0);
    for (int group = 0; group < SETTINGS_GROUP_BUTTONS; group++) {
        move(1);
    }
    tap(KEY_PLAY);
    CHECK(strcmp(app_screen_title(), "Buttons") == 0);
    move(-1);
    tap(KEY_PLAY);
    SettingsStore restored;
    settings_store_load(&restored);
    for (int button = 0; button < PLAYBACK_BUTTON_COUNT; button++) {
        CHECK_EQUAL(BUTTON_ACTION_DEFAULT, restored.settings.button_actions[button]);
    }
    CHECK_EQUAL(BUTTON_CHORD_DEFAULT, restored.settings.volume_chords[0]);
    CHECK_EQUAL(BUTTON_CHORD_DEFAULT, restored.settings.volume_chords[1]);
    tap(KEY_MENU);
    CHECK(strcmp(app_screen_title(), "Now Playing") == 0);
    int volume = fake_hal_audio_volume();
    tap(KEY_PLAY);
#if BOARD_INPUT_HAS_WHEEL
    wait_ms(CENTER_SETTLE_MS);
    CHECK_EQUAL(BUTTON_ACTION_DEFAULT, restored.settings.wheel_buttons[WHEEL_BUTTON_TURN]);
    CHECK(restored.settings.buttons_wake);
#endif
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    CHECK_EQUAL(volume, fake_hal_audio_volume());
}

static void chord_tap(Key volume)
{
    fake_hal_queue_transition(KEY_PLAY, true, now_ms);
    wait_ms(40);
    tap(volume);
    fake_hal_queue_transition(KEY_PLAY, false, now_ms);
    wait_ms(40);
}

static void a_volume_chord_repeats_like_the_rocker(void)
{
    for (int dark = 0; dark < 2; dark++) {
        Settings settings = settings_defaults();
        start_with(settings);
        app_settings.settings.button_actions[PLAYBACK_VOLUME_UP_HOLD] = BUTTON_ACTION_DEFAULT;
        app_use_screen_key_behaviors();
        if (dark) {
            tap(KEY_POWER);
        }
        int volume = fake_hal_audio_volume();
        hold(KEY_VOLUME_UP, 1000);
        int steps = fake_hal_audio_volume() - volume;
        CHECK(steps > 2);

        for (Key modifier = KEY_PLAY; modifier <= KEY_MENU; modifier++) {
            settings.volume_chords[modifier - KEY_PLAY] = BUTTON_CHORD_VOLUME;
            start_with(settings);
            if (dark) {
                tap(KEY_POWER);
            }
            volume = fake_hal_audio_volume();
            fake_hal_queue_transition(modifier, true, now_ms);
            wait_ms(40);
            fake_hal_queue_transition(KEY_VOLUME_UP, true, now_ms);
            wait_ms(40);
            CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
            for (int elapsed = 40; elapsed < 1000; elapsed += 40) {
                wait_ms(40);
            }
            fake_hal_queue_transition(KEY_VOLUME_UP, false, now_ms);
            wait_ms(40);
            CHECK_EQUAL(volume + steps, fake_hal_audio_volume());
            hold(KEY_VOLUME_DOWN, 1000);
            CHECK_EQUAL(volume, fake_hal_audio_volume());
            fake_hal_queue_transition(modifier, false, now_ms);
            wait_ms(40);
            CHECK_EQUAL(!dark, fake_hal_display_on());
            CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
            CHECK(strcmp(app_screen_title(), "Now Playing") == 0);
        }
    }
}

static void swapping_or_disabling_the_chords_changes_only_the_chord(void)
{
    for (int dark = 0; dark < 2; dark++) {
        Settings settings = settings_defaults();
        settings.volume_chords[0] = BUTTON_CHORD_SEEK;
        settings.volume_chords[1] = BUTTON_CHORD_SKIP;
        start_with(settings);
        if (dark) {
            tap(KEY_POWER);
        }
        int seeks = fake_hal_audio_seek_count();
        uint16_t track = app_player_status().track;
        chord_tap(KEY_VOLUME_UP);
        CHECK_EQUAL(seeks + 1, fake_hal_audio_seek_count());
        CHECK_EQUAL(track, app_player_status().track);
        fake_hal_queue_transition(KEY_PLAY, true, now_ms);
        wait_ms(40);
        hold(KEY_VOLUME_UP, 1600);
        fake_hal_queue_transition(KEY_PLAY, false, now_ms);
        wait_ms(40);
        CHECK(fake_hal_audio_seek_count() > seeks + 1);
        int plays = fake_hal_audio_play_count();
        fake_hal_queue_transition(KEY_MENU, true, now_ms);
        wait_ms(40);
        hold(KEY_VOLUME_UP, 1600);
        fake_hal_queue_transition(KEY_MENU, false, now_ms);
        wait_ms(40);
        CHECK_EQUAL(plays + 1, fake_hal_audio_play_count());
        CHECK(app_player_status().track != track);
        CHECK_EQUAL(!dark, fake_hal_display_on());

        settings.volume_chords[0] = BUTTON_CHORD_OFF;
        settings.volume_chords[1] = BUTTON_CHORD_OFF;
        settings.button_actions[PLAYBACK_VOLUME_UP_TAP] = BUTTON_ACTION_PLAY_PAUSE;
        start_with(settings);
        if (dark) {
            tap(KEY_POWER);
        }
        track = app_player_status().track;
        seeks = fake_hal_audio_seek_count();
        chord_tap(KEY_VOLUME_UP);
        fake_hal_queue_transition(KEY_MENU, true, now_ms);
        wait_ms(40);
        hold(KEY_VOLUME_UP, 1600);
        fake_hal_queue_transition(KEY_MENU, false, now_ms);
        wait_ms(40);
        CHECK_EQUAL(track, app_player_status().track);
        CHECK_EQUAL(seeks, fake_hal_audio_seek_count());
        CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
        CHECK_EQUAL(!dark, fake_hal_display_on());
        CHECK(strcmp(app_screen_title(), "Now Playing") == 0);
        tap(KEY_VOLUME_UP);
        CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    }
}

static int begin_play_scrub(void)
{
    Settings settings = settings_defaults();
    settings.volume_chords[0] = BUTTON_CHORD_SEEK;
    start_with(settings);
    int seeks = fake_hal_audio_seek_count();
    fake_hal_queue_transition(KEY_PLAY, true, now_ms);
    wait_ms(40);
    fake_hal_queue_transition(KEY_VOLUME_UP, true, now_ms);
    for (int elapsed = 0; elapsed < 1600; elapsed += 40) {
        wait_ms(40);
    }
    CHECK_EQUAL(seeks, fake_hal_audio_seek_count());
    return seeks;
}

static void keeping_the_play_seed_held_after_volume_commits_the_preview(void)
{
    int seeks = begin_play_scrub();
    fake_hal_queue_transition(KEY_VOLUME_UP, false, now_ms);
    for (int elapsed = 0; elapsed < 400; elapsed += 40) {
        wait_ms(40);
    }
    fake_hal_queue_transition(KEY_PLAY, false, now_ms);
    wait_ms(40);
    CHECK_EQUAL(seeks + 1, fake_hal_audio_seek_count());
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
}

static void back_or_a_fresh_play_press_cancels_a_play_seeded_preview(void)
{
    static const Key cancel_keys[] = {KEY_PLAY, KEY_BACK};
    for (unsigned index = 0; index < TEST_CASE_COUNT(cancel_keys); index++) {
        Key cancel = cancel_keys[index];
        int seeks = begin_play_scrub();
        fake_hal_queue_transition(KEY_PLAY, false, now_ms);
        fake_hal_queue_transition(KEY_VOLUME_UP, false, now_ms);
        fake_hal_queue_transition(cancel, true, now_ms + 40);
        wait_ms(80);
        wait_ms(320);
        fake_hal_queue_transition(cancel, false, now_ms);
        wait_ms(40);
        CHECK_EQUAL(seeks, fake_hal_audio_seek_count());
        CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
        CHECK(strcmp(app_screen_title(), "Now Playing") == 0);
    }
}

static void a_custom_volume_tap_keeps_the_play_chord_skip(void)
{
    Settings settings = settings_defaults();
    settings.button_actions[PLAYBACK_VOLUME_UP_TAP] = BUTTON_ACTION_PLAY_PAUSE;
    start_with(settings);
    uint16_t first = app_player_status().track;
    int volume = fake_hal_audio_volume();
    chord_tap(KEY_VOLUME_UP);
    CHECK(app_player_status().track != first);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
}

static void a_custom_volume_tap_does_not_turn_tap_and_hold_into_volume_repeat(void)
{
    Settings settings = settings_defaults();
    settings.button_actions[PLAYBACK_VOLUME_UP_TAP] = BUTTON_ACTION_PLAY_PAUSE;
    start_with(settings);
    app_settings.settings.button_actions[PLAYBACK_VOLUME_UP_HOLD] = BUTTON_ACTION_DEFAULT;
    app_use_screen_key_behaviors();
    int volume = fake_hal_audio_volume();
    uint16_t first = app_player_status().track;
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    hold(KEY_VOLUME_UP, 1000);
    CHECK_EQUAL(first, app_player_status().track);
    CHECK(fake_hal_audio_volume() > volume + 2);
}

static void a_custom_play_tap_does_not_run_after_a_chord(void)
{
    Settings settings = settings_defaults();
    settings.button_actions[PLAYBACK_PLAY_TAP] = BUTTON_ACTION_UP_NEXT;
    start_with(settings);
    uint16_t first = app_player_status().track;
    chord_tap(KEY_VOLUME_UP);
    CHECK(app_player_status().track != first);
    CHECK(strcmp(app_screen_title(), "Now Playing") == 0);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
}

static void configured_a_b_round_trip(bool screen_off)
{
    Settings settings = settings_defaults();
    settings.button_actions[PLAYBACK_MENU_HOLD] = BUTTON_ACTION_AB_REPEAT;
    start_with(settings);
    if (screen_off) {
        tap(KEY_POWER);
        CHECK(!fake_hal_display_on());
    }
    static const uint8_t states[] = {1, 2, 0};
    for (int index = 0; index < 3; index++) {
        hold(KEY_MENU, 900);
        CHECK_EQUAL(states[index], app_player_status().ab_repeat);
        CHECK_EQUAL(screen_off, !fake_hal_display_on());
        CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    }
    if (!screen_off) {
        CHECK(strcmp(app_screen_title(), "Now Playing") == 0);
    }
}

static void a_mapped_a_b_repeat_sets_a_then_b_then_clears(void)
{
    configured_a_b_round_trip(false);
    configured_a_b_round_trip(true);
}

static void assigned_holds_fire_once_at_the_threshold_before_release(void)
{
    for (Key key = KEY_VOLUME_UP; key <= KEY_MENU; key++) {
        Settings settings = settings_defaults();
        settings.button_actions[2 * key + 1] = BUTTON_ACTION_PLAY_PAUSE;
        for (int dark = 0; dark < 2; dark++) {
            start_with(settings);
            if (dark) {
                tap(KEY_POWER);
            }
            fake_hal_queue_transition(key, true, now_ms);
            wait_ms(599);
            CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
            wait_ms(1);
            CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
            wait_ms(1200);
            fake_hal_queue_transition(key, false, now_ms);
            wait_ms(40);
            CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
            CHECK_EQUAL(!dark, fake_hal_display_on());
        }
    }
}

static void a_chord_started_before_the_threshold_cancels_a_mapped_play_hold(void)
{
    Settings settings = settings_defaults();
    settings.button_actions[PLAYBACK_PLAY_HOLD] = BUTTON_ACTION_HOME;
    start_with(settings);
    uint16_t first = app_player_status().track;
    fake_hal_queue_transition(KEY_PLAY, true, now_ms);
    wait_ms(560);
    CHECK(strcmp(app_screen_title(), "Now Playing") == 0);
    tap(KEY_VOLUME_UP);
    fake_hal_queue_transition(KEY_PLAY, false, now_ms);
    wait_ms(40);
    CHECK(app_player_status().track != first);
    CHECK(strcmp(app_screen_title(), "Now Playing") == 0);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    fake_hal_queue_transition(KEY_PLAY, true, now_ms);
    wait_ms(600);
    CHECK(strcmp(app_screen_title(), "Now Playing") != 0);
    fake_hal_queue_transition(KEY_PLAY, false, now_ms);
    wait_ms(40);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
}

static void a_mapped_a_b_refused_b_says_why(void)
{
    Settings settings = settings_defaults();
    settings.button_actions[PLAYBACK_MENU_HOLD] = BUTTON_ACTION_AB_REPEAT;
    start_with(settings);
    hold(KEY_MENU, 900);
    CHECK_EQUAL(1, app_player_status().ab_repeat);
    fake_hal_audio_refuse_repeat_b(true);
    hold(KEY_MENU, 900);
    CHECK_EQUAL(1, app_player_status().ab_repeat);
    CHECK(app_toast_text() != NULL && strcmp(app_toast_text(), "B must come after A") == 0);
    fake_hal_audio_refuse_repeat_b(false);
}

static void menu_chord(Key volume, uint32_t held_ms)
{
    fake_hal_queue_transition(KEY_MENU, true, now_ms);
    wait_ms(40);
    hold(volume, held_ms);
    fake_hal_queue_transition(KEY_MENU, false, now_ms);
    wait_ms(40);
}

static void a_lone_a_mark_stays_through_a_scrub_and_a_loop_declines_it(void)
{
    Settings settings = settings_defaults();
    settings.button_actions[PLAYBACK_MENU_HOLD] = BUTTON_ACTION_AB_REPEAT;
    start_with(settings);
    hold(KEY_MENU, 900);
    CHECK_EQUAL(1, app_player_status().ab_repeat);
    int seeks = fake_hal_audio_seek_count();
    menu_chord(KEY_VOLUME_UP, 0);
    CHECK_EQUAL(seeks + 1, fake_hal_audio_seek_count());
    menu_chord(KEY_VOLUME_UP, 1600);
    CHECK_EQUAL(seeks + 2, fake_hal_audio_seek_count());
    CHECK_EQUAL(1, app_player_status().ab_repeat);
    hold(KEY_MENU, 900);
    CHECK_EQUAL(2, app_player_status().ab_repeat);
    menu_chord(KEY_VOLUME_UP, 0);
    CHECK(app_toast_text() != NULL && strcmp(app_toast_text(), "A-B repeat is on") == 0);
    menu_chord(KEY_VOLUME_DOWN, 1600);
    CHECK_EQUAL(seeks + 2, fake_hal_audio_seek_count());
    CHECK_EQUAL(2, app_player_status().ab_repeat);
    CHECK(strcmp(app_screen_title(), "Now Playing") == 0);
}

static void a_play_hold_begun_on_a_list_follows_the_screen_going_dark(void)
{
    Settings settings = settings_defaults();
    settings.button_actions[PLAYBACK_PLAY_HOLD] = BUTTON_ACTION_PLAY_PAUSE;
    start_with(settings);
    tap(KEY_BACK);
    CHECK(strcmp(app_screen_title(), "Now Playing") != 0);
    uint16_t first = app_player_status().track;
    uint32_t timeout = settings_screen_timeout_ms(&settings);
    for (uint32_t waited = 0; waited + 300 < timeout; waited += 40) {
        wait_ms(40);
    }
    CHECK(fake_hal_display_on());
    fake_hal_queue_transition(KEY_PLAY, true, now_ms);
    for (int count = 0; count < 13; count++) {
        wait_ms(40);
    }
    CHECK(!fake_hal_display_on());
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    tap(KEY_VOLUME_UP);
    fake_hal_queue_transition(KEY_PLAY, false, now_ms);
    wait_ms(40);
    CHECK(app_player_status().track != first);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK(!fake_hal_display_on());
}

static void seek_steps_while_held(Key key, int direction, bool dark)
{
    uint32_t origin = app_player_status().duration_ms / 2;
    fake_hal_audio_set_position(origin);
    wait_ms(40);
    int seeks = fake_hal_audio_seek_count();
    fake_hal_queue_transition(key, true, now_ms);
    for (int elapsed = 0; elapsed < 1200; elapsed += 40) {
        wait_ms(40);
    }
    CHECK(fake_hal_audio_seek_count() > seeks + 1);
    CHECK(direction * ((int32_t)fake_hal_audio_last_seek() - (int32_t)origin) >
          NOW_PLAYING_SEEK_TAP_MS);
    seeks = fake_hal_audio_seek_count();
    fake_hal_queue_transition(key, false, now_ms);
    wait_ms(400);
    CHECK_EQUAL(seeks, fake_hal_audio_seek_count());
    CHECK_EQUAL(!dark, fake_hal_display_on());
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
}

static void assigned_seek_holds_repeat_on_both_playback_contexts(void)
{
    for (int dark = 0; dark < 2; dark++) {
        Settings settings = settings_defaults();
        settings.button_actions[PLAYBACK_VOLUME_UP_HOLD] = 10;
        settings.button_actions[PLAYBACK_VOLUME_DOWN_HOLD] = 11;
        settings.button_actions[PLAYBACK_PLAY_HOLD] = 10;
        settings.button_actions[PLAYBACK_MENU_HOLD] = 11;
        start_with(settings);
        if (dark) {
            tap(KEY_POWER);
        }
        int volume = fake_hal_audio_volume();
        seek_steps_while_held(KEY_VOLUME_UP, 1, dark != 0);
        seek_steps_while_held(KEY_VOLUME_DOWN, -1, dark != 0);
        seek_steps_while_held(KEY_PLAY, 1, dark != 0);
        seek_steps_while_held(KEY_MENU, -1, dark != 0);
        CHECK_EQUAL(volume, fake_hal_audio_volume());
        CHECK(strcmp(app_screen_title(), "Now Playing") == 0);
    }
}

static void a_tap_assigned_to_seek_steps_once(void)
{
    Settings settings = settings_defaults();
    settings.button_actions[PLAYBACK_PLAY_TAP] = 10;
    start_with(settings);
    int seeks = fake_hal_audio_seek_count();
    tap(KEY_PLAY);
    CHECK_EQUAL(seeks + 1, fake_hal_audio_seek_count());
    CHECK_EQUAL(NOW_PLAYING_SEEK_TAP_MS, fake_hal_audio_last_seek());
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
}

static void check_gain(GainLevel gain, int music, int usb, const char *message)
{
    CHECK_EQUAL((int)gain, fake_hal_audio_gain());
    CHECK_EQUAL(music, fake_hal_audio_volume());
    CHECK_EQUAL(usb, fake_hal_dac_volume());
    const char *toast = app_toast_text();
    CHECK(toast != NULL && strcmp(message, toast) == 0);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK(strcmp(app_screen_title(), "Now Playing") == 0);
}

static void cycle_gain_wraps_back_to_the_first_gain_and_volumes(void)
{
    for (int dark = 0; dark < 2; dark++) {
        Settings settings = settings_defaults();
        settings.button_actions[PLAYBACK_PLAY_TAP] = 12;
        settings.button_actions[PLAYBACK_VOLUME_UP_HOLD] = 12;
        settings.fine_volume = true;
        settings.volume = 30;
        settings.safe_start_volume = false;
        start_with(settings);
        tap(KEY_VOLUME_UP);
        CHECK(fake_hal_volume_half() && (app_player_status().volume_steps & 1) == 1);
        if (dark) {
            tap(KEY_POWER);
        }
        int music = fake_hal_audio_volume();
        int usb = fake_hal_dac_volume();
        static const GainLevel gains[] = {GAIN_MEDIUM, GAIN_HIGH, GAIN_LOW};
        static const int lowered[] = {MEDIUM_GAIN_STEPS, HIGH_GAIN_STEPS, 0};
        static const char *const messages[] = {"Gain: Medium", "Gain: High", "Gain: Low"};
        for (int step = 0; step < 3; step++) {
            if (step == 1) {
                hold(KEY_VOLUME_UP, 1000);
            } else {
                tap(KEY_PLAY);
            }
            int quiet = step < 2 ? lowered[step] : HIGH_GAIN_STEPS;
            check_gain(gains[step], music - lowered[step], usb - lowered[step], messages[step]);
            CHECK(fake_hal_volume_half() && (app_player_status().volume_steps & 1) == 1);
            CHECK_EQUAL(music - quiet, fake_hal_volume_at_gain());
            CHECK_EQUAL(usb - quiet, fake_hal_dac_volume_at_gain());
            CHECK_EQUAL(!dark, fake_hal_display_on());
            SettingsStore saved;
            settings_store_load(&saved);
            CHECK_EQUAL(gains[step], saved.settings.gain);
            CHECK_EQUAL(music - lowered[step], saved.settings.volume);
            CHECK_EQUAL(usb - lowered[step], saved.settings.dac_volume);
        }
    }
}

static void dac_exit_restores_a_fractional_wired_level(void)
{
    Settings settings = settings_defaults();
    settings.fine_volume = true;
    start_with(settings);
    int music = fake_hal_audio_volume();
    tap(KEY_VOLUME_UP);
    CHECK(fake_hal_volume_half());
    uint8_t before_steps = app_player_status().volume_steps;
    AppDacSettings dac = app_dac_settings();
    hal_audio_set_volume(dac.volume);
    CHECK(!fake_hal_volume_half());
    app_restore_wired_volume();
    CHECK_EQUAL(music, fake_hal_audio_volume());
    CHECK(fake_hal_volume_half() && (app_player_status().volume_steps & 1) == 1);
    dac.gain = GAIN_MEDIUM;
    app_remember_dac(&dac);
    uint8_t after_steps = headphone_audio_follow_steps(headphone_audio_defaults(), before_steps,
                                                       MEDIUM_GAIN_STEPS, true);
    CHECK_EQUAL(after_steps / 2, fake_hal_audio_volume());
    CHECK_EQUAL(after_steps, app_player_status().volume_steps);
    CHECK_EQUAL((after_steps & 1) != 0, fake_hal_volume_half());
    tap(KEY_VOLUME_DOWN);
    CHECK_EQUAL(after_steps - 1, app_player_status().volume_steps);
    CHECK_EQUAL(((after_steps - 1) & 1) != 0, fake_hal_volume_half());
}

static void check_saved_gain(GainLevel gain, int music, int usb)
{
    SettingsStore saved;
    settings_store_load(&saved);
    CHECK_EQUAL(gain, saved.settings.gain);
    CHECK_EQUAL(music, saved.settings.volume);
    CHECK_EQUAL(usb, saved.settings.dac_volume);
}

static void a_failed_cycle_keeps_the_previous_gain_and_volumes(void)
{
    Settings settings = settings_defaults();
    settings.button_actions[PLAYBACK_PLAY_TAP] = 12;
    settings.fine_volume = true;
    start_with(settings);
    tap(KEY_VOLUME_UP);
    CHECK(fake_hal_volume_half() && (app_player_status().volume_steps & 1) == 1);
    HeadphoneAudio open = headphone_audio_defaults();
    uint8_t start_steps = app_player_status().volume_steps;
    int music = fake_hal_audio_volume();
    int usb = fake_hal_dac_volume();

    fake_hal_fail_analog(true);
    tap(KEY_PLAY);
    check_gain(GAIN_LOW, music, usb, "Couldn't change gain");
    CHECK_EQUAL(start_steps, app_player_status().volume_steps);
    CHECK(fake_hal_volume_half());
    fake_hal_fail_analog(false);

    fake_hal_fail_file_writes(SETTINGS_STORE_PATH);
    tap(KEY_PLAY);
    check_gain(GAIN_LOW, music, usb, "Couldn't save settings");
    check_saved_gain(GAIN_LOW, music, usb);

    uint8_t medium_steps = headphone_audio_follow_steps(open, start_steps, MEDIUM_GAIN_STEPS, true);
    uint8_t high_steps = headphone_audio_follow_steps(open, start_steps, HIGH_GAIN_STEPS, true);
    int medium_usb = headphone_audio_follow_gain(open, (uint8_t)usb, MEDIUM_GAIN_STEPS);
    int high_usb = headphone_audio_follow_gain(open, (uint8_t)usb, HIGH_GAIN_STEPS);

    fake_hal_fail_file_writes(NULL);
    tap(KEY_PLAY);
    check_gain(GAIN_MEDIUM, medium_steps / 2, medium_usb, "Gain: Medium");
    CHECK_EQUAL(medium_steps, app_player_status().volume_steps);
    tap(KEY_PLAY);
    check_gain(GAIN_HIGH, high_steps / 2, high_usb, "Gain: High");
    CHECK_EQUAL(high_steps, app_player_status().volume_steps);

    fake_hal_fail_file_writes(SETTINGS_STORE_PATH);
    tap(KEY_PLAY);
    check_gain(GAIN_HIGH, high_steps / 2, high_usb, "Couldn't save settings");
    check_saved_gain(GAIN_HIGH, high_steps / 2, high_usb);
    fake_hal_fail_file_writes(NULL);
}

static void a_cycle_whose_session_save_fails_keeps_the_saved_gain_and_says_so(void)
{
    Settings settings = settings_defaults();
    settings.button_actions[PLAYBACK_PLAY_TAP] = 12;
    start_with(settings);
    HeadphoneAudio open = headphone_audio_defaults();
    uint8_t high_music =
        headphone_audio_follow_gain(open, fake_hal_audio_volume(), HIGH_GAIN_STEPS);
    int usb = fake_hal_dac_volume() - HIGH_GAIN_STEPS;
    tap(KEY_PLAY);

    fake_hal_fail_music_writes(true);
    tap(KEY_PLAY);
    check_gain(GAIN_HIGH, high_music, usb, "Couldn't save settings");
    check_saved_gain(GAIN_HIGH, high_music, usb);
    fake_hal_fail_music_writes(false);
}

static void quiet_fine_volume_clears_half_step_when_gain_shift_mutes(void)
{
    Settings settings = settings_defaults();
    settings.button_actions[PLAYBACK_PLAY_TAP] = 12;
    settings.fine_volume = true;
    settings.volume = 1;
    settings.safe_start_volume = false;
    start_with(settings);
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(3, app_player_status().volume_steps);
    tap(KEY_PLAY);
    uint8_t expected =
        headphone_audio_follow_steps(headphone_audio_defaults(), 3, MEDIUM_GAIN_STEPS, true);
    CHECK_EQUAL(expected, app_player_status().volume_steps);
    CHECK_EQUAL((expected & 1) != 0, fake_hal_volume_half());
    tap(KEY_PLAY);
    uint8_t expected_high =
        headphone_audio_follow_steps(headphone_audio_defaults(), 3, HIGH_GAIN_STEPS, true);
    CHECK_EQUAL(expected_high, app_player_status().volume_steps);
    CHECK_EQUAL((expected_high & 1) != 0, fake_hal_volume_half());
    tap(KEY_PLAY);
    CHECK_EQUAL(3, app_player_status().volume_steps);
    CHECK(fake_hal_volume_half());

    tap(KEY_VOLUME_DOWN);
    CHECK_EQUAL(2, app_player_status().volume_steps);
    tap(KEY_PLAY);
    CHECK_EQUAL(0, app_player_status().volume_steps);
    CHECK(!fake_hal_volume_half());
    tap(KEY_PLAY);
    CHECK_EQUAL(0, app_player_status().volume_steps);
    tap(KEY_PLAY);
    CHECK_EQUAL(2, app_player_status().volume_steps);
    CHECK(!fake_hal_volume_half());
}

static void open_settings_group(SettingsGroup group)
{
    hold(KEY_BACK, 1000);
    move(-1);
    tap(KEY_PLAY);
    CHECK(strcmp(app_screen_title(), "Settings") == 0);
    for (int index = 0; index < (int)group; index++) {
        move(1);
    }
    tap(KEY_PLAY);
}

static void menu_hold_sleep_timer_preserves_brightness_preview_and_reentry(void)
{
    Settings settings = settings_defaults();
    settings.long_press_action = 5;
    start_with(settings);
    open_settings_group(SETTINGS_GROUP_DISPLAY);
    CHECK(strcmp(app_screen_title(), "Display & text") == 0);
    tap(KEY_PLAY);
    CHECK(strcmp(app_screen_title(), "Brightness") == 0);
    SettingsScreens *screens = &app_screens.modules.settings.settings;
    CHECK(app_top_screen() == &screens->choice.screen);
    CHECK_EQUAL(STR_BRIGHTNESS, screens->choice_preview);

    uint8_t saved = app_settings.settings.brightness;
    int preview_dir = saved < SETTINGS_BRIGHTNESS_MAX ? 1 : -1;
    move(preview_dir);
    CHECK_EQUAL((int)saved + preview_dir, fake_hal_display_brightness());
    CHECK_EQUAL(saved, app_settings.settings.brightness);

    int depth = app_screen_depth();
    hold(KEY_MENU, 1000);
    CHECK(strcmp(app_screen_title(), "Sleep timer") == 0);
    CHECK(app_top_screen() == &screens->sleep_choice.screen);
    CHECK_EQUAL(depth + 1, app_screen_depth());
    CHECK_EQUAL(saved, fake_hal_display_brightness());
    CHECK_EQUAL(STR_BRIGHTNESS, screens->choice_preview);
    CHECK(strcmp(screens->choice.screen.title, "Brightness") == 0);

    move(1);
    move(1);
    CHECK_EQUAL(2, screens->sleep_choice.list.selected);
    hold(KEY_MENU, 1000);
    CHECK(app_top_screen() == &screens->sleep_choice.screen);
    CHECK_EQUAL(depth + 1, app_screen_depth());
    CHECK_EQUAL(2, screens->sleep_choice.list.selected);

    tap(KEY_BACK);
    CHECK(strcmp(app_screen_title(), "Brightness") == 0);
    CHECK(app_top_screen() == &screens->choice.screen);
    CHECK_EQUAL(depth, app_screen_depth());
    CHECK_EQUAL(STR_BRIGHTNESS, screens->choice_preview);
    move(preview_dir);
    CHECK_EQUAL((int)saved + preview_dir, fake_hal_display_brightness());
    tap(KEY_PLAY);
    CHECK(strcmp(app_screen_title(), "Display & text") == 0);
    CHECK_EQUAL((int)saved + preview_dir, app_settings.settings.brightness);
    CHECK_EQUAL((int)saved + preview_dir, fake_hal_display_brightness());
}

static void menu_hold_sleep_timer_preserves_language_picker(void)
{
    Settings settings = settings_defaults();
    settings.long_press_action = 5;
    start_with(settings);
    open_settings_group(SETTINGS_GROUP_LANGUAGE);
    CHECK(strcmp(app_screen_title(), "Language") == 0);
    SettingsScreens *screens = &app_screens.modules.settings.settings;
    CHECK(app_top_screen() == &screens->language.screen);
    const LanguageList *languages = screens->language.config.languages;
    void (*language_draw)(void *, Canvas *) = screens->language.screen.draw;
    void (*language_choose)(void *, int) = screens->language.config.choose;
    CHECK(languages != NULL);

    int depth = app_screen_depth();
    hold(KEY_MENU, 1000);
    CHECK(strcmp(app_screen_title(), "Sleep timer") == 0);
    CHECK(app_top_screen() == &screens->sleep_choice.screen);
    CHECK_EQUAL(depth + 1, app_screen_depth());
    CHECK(screens->language.config.languages == languages);
    CHECK(screens->language.screen.draw == language_draw);
    CHECK(screens->language.config.choose == language_choose);
    CHECK(strcmp(screens->language.screen.title, "Language") == 0);

    tap(KEY_BACK);
    CHECK(strcmp(app_screen_title(), "Language") == 0);
    CHECK(app_top_screen() == &screens->language.screen);
    CHECK_EQUAL(depth, app_screen_depth());
    CHECK(screens->language.config.languages == languages);
    CHECK(screens->language.screen.draw == language_draw);
    CHECK_EQUAL(languages->count, screens->language.model.count(&screens->language));

    hold(KEY_MENU, 1000);
    CHECK(app_top_screen() == &screens->sleep_choice.screen);
    move(1);
    tap(KEY_PLAY);
    CHECK(app_power_state.power.sleep_timer_active);
    CHECK_EQUAL(1, app_power_state.power.sleep_option);
    CHECK(strcmp(app_screen_title(), "Language") == 0);
    CHECK(app_top_screen() == &screens->language.screen);
    CHECK_EQUAL(depth, app_screen_depth());
    tap(KEY_BACK);
    CHECK(strcmp(app_screen_title(), "Settings") == 0);
}

#if !BOARD_INPUT_HAS_WHEEL
static void menu_hold_everywhere_opens_once_while_the_key_is_still_down(void)
{
    Settings settings = settings_defaults();
    settings.long_press_action = 5;
    start_with(settings);
    int depth = app_screen_depth();
    fake_hal_queue_transition(KEY_MENU, true, now_ms);
    wait_ms(599);
    CHECK(strcmp(app_screen_title(), "Now Playing") == 0);
    wait_ms(1);
    CHECK(strcmp(app_screen_title(), "Sleep timer") == 0);
    wait_ms(1200);
    fake_hal_queue_transition(KEY_MENU, false, now_ms);
    wait_ms(40);
    CHECK_EQUAL(depth + 1, app_screen_depth());
    CHECK(strcmp(app_screen_title(), "Sleep timer") == 0);
}

static void menu_hold_everywhere_override_shows_on_the_menu_hold_row(void)
{
    Settings settings = settings_defaults();
    settings.long_press_action = 5;
    settings.button_actions[PLAYBACK_MENU_HOLD] = BUTTON_ACTION_AB_REPEAT;
    start_with(settings);
    open_settings_group(SETTINGS_GROUP_BUTTONS);
    CHECK(strcmp(app_screen_title(), "Buttons") == 0);

    ButtonSettings *buttons = &app_screens.modules.settings.settings.buttons;
    const MenuItem *play_hold = &buttons->items[BUTTON_ROW_FIRST + PLAYBACK_PLAY_HOLD];
    const MenuItem *menu_hold = &buttons->items[BUTTON_ROW_FIRST + PLAYBACK_MENU_HOLD];
    const MenuItem *everywhere = &buttons->items[BUTTON_ROW_LONG];
    CHECK(strcmp(play_hold->value(play_hold->context), i18n_text(STR_BUTTON_TRACK_ACTIONS)) == 0);
    CHECK(strcmp(menu_hold->value(menu_hold->context), i18n_text(STR_SLEEP_TIMER)) == 0);
    CHECK(strcmp(everywhere->value(everywhere->context), i18n_text(STR_SLEEP_TIMER)) == 0);

    ScreenAction opened = menu_hold->select(menu_hold->context);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, opened.type);
    CHECK(opened.target == &buttons->choice.screen);
    CHECK(strcmp(buttons->choice.screen.title, i18n_text(STR_BUTTON_MENU_HOLD_EVERYWHERE)) == 0);
    buttons->choice.config.choose(buttons->choice.config.context, 0);
    CHECK_EQUAL(0, app_settings.settings.long_press_action);
    CHECK(strcmp(everywhere->value(everywhere->context), i18n_text(STR_BUTTON_SCREEN_ACTION)) == 0);
    CHECK(strcmp(menu_hold->value(menu_hold->context), "A-B repeat \xC2\xB7 Custom") == 0);

    opened = menu_hold->select(menu_hold->context);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, opened.type);
    CHECK(strcmp(buttons->choice.screen.title, i18n_text(STR_BUTTON_MENU_HOLD)) == 0);
    buttons->choice.config.choose(buttons->choice.config.context, BUTTON_ACTION_DEFAULT);
    CHECK(strcmp(menu_hold->value(menu_hold->context), i18n_text(STR_LYRICS)) == 0);
}
#endif

static bool menu_lists(const MenuScreen *menu, StringId label)
{
    for (int row = 0; row < menu->model.count(menu); row++) {
        if (strcmp(menu->model.label(menu, row), i18n_text(label)) == 0) {
            return true;
        }
    }
    return false;
}

static void hold_back_setting_is_hidden_only_on_wheel_boards_while_preserving_the_bit(void)
{
    Settings settings = settings_defaults();
    settings.hold_back_opens_start = true;
    start_with(settings);
    CHECK(app_settings.settings.hold_back_opens_start);
    open_settings_group(SETTINGS_GROUP_DISPLAY);
    CHECK(strcmp(app_screen_title(), "Display & text") == 0);

    const SettingsScreens *screens = &app_screens.modules.settings.settings;
    CHECK(!menu_lists(&screens->group_menu, STR_CHIP_HOLD_BACK));
    CHECK(!menu_lists(&screens->group_menu, STR_BUTTON_HINTS));
    CHECK(menu_lists(&screens->group_menu, STR_SCREEN_TRANSITION));

    start_with(settings);
    open_settings_group(SETTINGS_GROUP_BUTTONS);
    CHECK(strcmp(app_screen_title(), "Buttons") == 0);
    CHECK_EQUAL(!BOARD_INPUT_HAS_WHEEL, menu_lists(&screens->buttons.menu, STR_CHIP_HOLD_BACK));
    CHECK(menu_lists(&screens->buttons.menu, STR_BUTTON_HINTS));

    SettingsStore loaded;
    settings_store_load(&loaded);
    CHECK(loaded.settings.hold_back_opens_start);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(double_power_locks_and_unlocks_without_entering_standby),
        TEST_CASE(power_wakes_at_once_and_a_second_tap_locks),
        TEST_CASE(power_uses_the_second_press_time_even_after_a_slow_frame),
        TEST_CASE(a_play_tap_between_power_taps_cancels_the_lock_gesture),
#if !BOARD_INPUT_HAS_WHEEL
        TEST_CASE(portrait_quick_menu_follows_the_list_direction_in_both_rotations),
        TEST_CASE(song_actions_offer_quick_menu_without_moving_the_management_actions_from_the_end),
#endif
        TEST_CASE(an_assigned_quick_menu_honors_play_and_volume_without_remapping_them),
        TEST_CASE(default_controls_still_pause_change_volume_and_open_quick_settings),
        TEST_CASE(a_custom_play_tap_runs_once_without_also_pausing),
        TEST_CASE(a_custom_play_hold_runs_once_without_the_tap_action),
        TEST_CASE(holding_a_mapped_skip_does_not_skip_again_on_repeat_events),
        TEST_CASE(a_button_can_skip_to_the_next_and_previous_album),
        TEST_CASE(an_audio_mapping_works_with_the_screen_off_without_waking_it),
        TEST_CASE(a_navigation_mapping_wakes_the_screen_and_opens_its_destination),
        TEST_CASE(a_home_mapping_wakes_the_screen_before_showing_home),
        TEST_CASE(a_button_set_to_change_the_volume_shows_it),
        TEST_CASE(a_held_volume_button_does_nothing_more_on_the_page_it_opens),
        TEST_CASE(reset_buttons_restores_the_live_controls_and_saved_defaults),
#if BOARD_INPUT_HAS_WHEEL
        TEST_CASE(side_button_actions_leave_the_wheel_changing_volume),
#endif
        TEST_CASE(a_volume_chord_repeats_like_the_rocker),
        TEST_CASE(swapping_or_disabling_the_chords_changes_only_the_chord),
        TEST_CASE(keeping_the_play_seed_held_after_volume_commits_the_preview),
        TEST_CASE(back_or_a_fresh_play_press_cancels_a_play_seeded_preview),
        TEST_CASE(a_custom_volume_tap_keeps_the_play_chord_skip),
        TEST_CASE(a_custom_volume_tap_does_not_turn_tap_and_hold_into_volume_repeat),
        TEST_CASE(a_custom_play_tap_does_not_run_after_a_chord),
        TEST_CASE(a_mapped_a_b_repeat_sets_a_then_b_then_clears),
        TEST_CASE(assigned_holds_fire_once_at_the_threshold_before_release),
        TEST_CASE(a_chord_started_before_the_threshold_cancels_a_mapped_play_hold),
        TEST_CASE(a_mapped_a_b_refused_b_says_why),
        TEST_CASE(a_lone_a_mark_stays_through_a_scrub_and_a_loop_declines_it),
        TEST_CASE(a_play_hold_begun_on_a_list_follows_the_screen_going_dark),
        TEST_CASE(assigned_seek_holds_repeat_on_both_playback_contexts),
        TEST_CASE(a_tap_assigned_to_seek_steps_once),
        TEST_CASE(cycle_gain_wraps_back_to_the_first_gain_and_volumes),
        TEST_CASE(a_failed_cycle_keeps_the_previous_gain_and_volumes),
        TEST_CASE(dac_exit_restores_a_fractional_wired_level),
        TEST_CASE(a_cycle_whose_session_save_fails_keeps_the_saved_gain_and_says_so),
        TEST_CASE(quiet_fine_volume_clears_half_step_when_gain_shift_mutes),
        TEST_CASE(menu_hold_sleep_timer_preserves_brightness_preview_and_reentry),
        TEST_CASE(menu_hold_sleep_timer_preserves_language_picker),
#if !BOARD_INPUT_HAS_WHEEL
        TEST_CASE(menu_hold_everywhere_opens_once_while_the_key_is_still_down),
        TEST_CASE(menu_hold_everywhere_override_shows_on_the_menu_hold_row),
#endif
        TEST_CASE(hold_back_setting_is_hidden_only_on_wheel_boards_while_preserving_the_bit),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
