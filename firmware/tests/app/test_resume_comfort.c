#include <string.h>

#include "app/app.h"
#include "app_internal.h"
#include "app_state.h"
#include "bluetooth_store.h"
#include "card_files.h"
#include "check.h"
#include "cover_cache.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "hal/storage.h"
#include "headphone_store.h"
#include "library_store.h"
#include "music_menu.h"
#include "settings/settings.h"
#include "settings_store.h"
#include "ui/toast.h"
#include "wheel_tap.h"

enum {
    LOUD = 50,
    QUIET = 10,
    BELOW_SAFE = 20,
    LOUD_BLUETOOTH = 58,
    START_MS = 1000
};

static const HalBluetoothDevice BUDS = {.address = {1, 2, 3, 4, 5, 6}, .name = "Buds"};

static uint32_t now_ms;
static HalAudioJack boot_jack;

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
    if (wheel_tap(key, &now_ms)) {
        return;
    }
    fake_hal_queue_transition(key, true, now_ms);
    fake_hal_queue_transition(key, false, now_ms + 30);
    wait_ms(40);
    if (key == KEY_POWER) {
        wait_ms(300);
    }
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
    hal_internal_file_reserve(HEADPHONE_STORE_PATH, HEADPHONE_FILE_BYTES);
}

static void boot_with(Settings chosen, bool bluetooth)
{
    fake_hal_reset();
    fake_hal_audio_set_jack(boot_jack);
    add_player_files();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&chosen, bytes);
    CHECK(hal_internal_file_write(SETTINGS_STORE_PATH, bytes, sizeof bytes));
    BluetoothSaved saved = {.enabled = bluetooth, .count = bluetooth ? 1 : 0};
    saved.devices[0] = BUDS;
    bluetooth_store_save(&saved);
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
}

static Settings with_volume(uint8_t volume)
{
    Settings settings = settings_defaults();
    settings.volume = volume;
    return settings;
}

static void start_playing(void)
{
    wait_ms(1200);
    tap(KEY_PLAY);
    for (int row = 0; row < music_row(MUSIC_ALBUMS); row++) {
        tap(KEY_VOLUME_UP);
    }
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    wait_ms(400);
    CHECK(strcmp(app_screen_title(), "Now Playing") == 0);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
}

static void raise_volume(int steps)
{
    for (int index = 0; index < steps; index++) {
        tap(KEY_VOLUME_UP);
    }
    wait_ms(TOAST_DURATION_MS + 100);
}

static bool toast_is(const char *text)
{
    const char *shown = app_toast_text();
    return shown != NULL && strcmp(shown, text) == 0;
}

static bool toast_shown_within(const char *text, uint32_t duration)
{
    for (uint32_t elapsed = 0; elapsed <= duration; elapsed += 50) {
        if (toast_is(text)) {
            return true;
        }
        wait_ms(50);
    }
    return false;
}

static void a_loud_volume_is_lowered_at_power_on_with_a_toast(void)
{
    boot_with(with_volume(LOUD), false);
    CHECK_EQUAL(SETTINGS_DEFAULT_SAFE_START_VOLUME, fake_hal_audio_volume());
    CHECK(toast_shown_within("Volume lowered to 24", 2 * TOAST_DURATION_MS));
}

static void a_loud_volume_comes_back_lowered_once_a_missing_profile_file_is_made(void)
{
    boot_with(with_volume(LOUD), false);
    app_stop();
    fake_hal_remove_internal_file(HEADPHONE_STORE_PATH);
    app_start();
    CHECK_EQUAL(0, fake_hal_audio_volume());
    for (int pass = 0; pass < 40; pass++) {
        wait_ms(50);
        CHECK(fake_hal_audio_volume() <= SETTINGS_DEFAULT_SAFE_START_VOLUME);
    }
    CHECK(!app_preparing());
    CHECK_EQUAL(SETTINGS_DEFAULT_SAFE_START_VOLUME, fake_hal_audio_volume());
}

static void a_quiet_volume_is_never_raised_at_power_on(void)
{
    boot_with(with_volume(QUIET), false);
    CHECK(!toast_shown_within("Volume lowered to 10", 2 * TOAST_DURATION_MS));
    CHECK_EQUAL(QUIET, fake_hal_audio_volume());
}

static void safe_start_volume_off_keeps_a_loud_volume(void)
{
    Settings settings = with_volume(LOUD);
    settings.safe_start_volume = false;
    boot_with(settings, false);
    CHECK(!toast_shown_within("Volume lowered to 24", 2 * TOAST_DURATION_MS));
    CHECK_EQUAL(LOUD, fake_hal_audio_volume());
}

static void the_chosen_level_is_the_cap(void)
{
    Settings settings = with_volume(LOUD);
    settings.safe_start_volume_level = 36;
    boot_with(settings, false);
    CHECK_EQUAL(36, fake_hal_audio_volume());
}

static void the_lowered_volume_is_saved(void)
{
    boot_with(with_volume(LOUD), false);
    app_stop();
    SettingsStore saved;
    settings_store_load(&saved);
    CHECK_EQUAL(SETTINGS_DEFAULT_SAFE_START_VOLUME, saved.settings.volume);
}

static void playing_with_a_loud_volume(void)
{
    boot_with(with_volume(BELOW_SAFE), false);
    start_playing();
    raise_volume(20);
    CHECK_EQUAL(BELOW_SAFE + 20, fake_hal_audio_volume());
}

static void plugging_in_headphones_lowers_a_loud_volume(void)
{
    playing_with_a_loud_volume();
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_SINGLE_ENDED);
    step();
    CHECK_EQUAL(SETTINGS_DEFAULT_SAFE_START_VOLUME, fake_hal_audio_volume());
    step();
    CHECK(toast_shown_within("Volume lowered to 24", 100));
}

static void raising_the_volume_after_the_cap_is_left_alone(void)
{
    playing_with_a_loud_volume();
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_SINGLE_ENDED);
    step();
    raise_volume(10);
    wait_ms(5000);
    CHECK_EQUAL(SETTINGS_DEFAULT_SAFE_START_VOLUME + 10, fake_hal_audio_volume());
}

static void plugging_in_the_other_jack_lowers_the_volume_again(void)
{
    playing_with_a_loud_volume();
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_SINGLE_ENDED);
    step();
    raise_volume(10);
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_BALANCED);
    step();
    CHECK_EQUAL(SETTINGS_DEFAULT_SAFE_START_VOLUME, fake_hal_audio_volume());
}

static void playing_at_a_half_step(uint8_t volume, uint8_t level)
{
    Settings settings = with_volume(volume);
    settings.fine_volume = true;
    settings.safe_start_volume_level = level;
    boot_with(settings, false);
    start_playing();
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    CHECK(fake_hal_volume_half());
}

static void plugging_in_headphones_keeps_a_half_step_below_the_safe_level(void)
{
    playing_at_a_half_step(QUIET, BELOW_SAFE);
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_SINGLE_ENDED);
    step();
    CHECK_EQUAL(QUIET, fake_hal_audio_volume());
    CHECK(fake_hal_volume_half());
    CHECK(!toast_shown_within("Volume lowered to 10", 2 * TOAST_DURATION_MS));
}

static void plugging_in_headphones_drops_a_half_step_above_the_safe_level(void)
{
    playing_at_a_half_step(BELOW_SAFE, BELOW_SAFE);
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_SINGLE_ENDED);
    step();
    CHECK_EQUAL(BELOW_SAFE, fake_hal_audio_volume());
    CHECK(!fake_hal_volume_half());
    CHECK(toast_shown_within("Volume lowered to 20", 2 * TOAST_DURATION_MS));
}

static void a_half_step_survives_charging_and_a_reload(void)
{
    playing_at_a_half_step(QUIET, BELOW_SAFE);
    app_start_charging();
    app_stop_charging(now_ms);
    CHECK_EQUAL(QUIET, fake_hal_audio_volume());
    CHECK(fake_hal_volume_half());
    app_reload(STR_SETTINGS_RESTORED);
    wait_ms(10);
    CHECK_EQUAL(QUIET, fake_hal_audio_volume());
    CHECK(fake_hal_volume_half());
}

#if !BOARD_INPUT_HAS_WHEEL
static void a_letter_shown_while_jumping_leaves_a_resting_list(void)
{
    boot_with(with_volume(QUIET), false);
    wait_ms(1200);
    tap(KEY_PLAY);
    for (int row = 0; row < music_row(MUSIC_ALL_SONGS); row++) {
        tap(KEY_VOLUME_UP);
    }
    tap(KEY_PLAY);
    CHECK(strcmp(app_screen_title(), i18n_text(STR_ALL_SONGS)) == 0);
    BrowseScreen *browse = app_top_screen()->context;
    browse->list.visible_rows = 3;
    hold(KEY_VOLUME_UP, 4000);
    uint32_t until_ms = browse->list.section_shown_until_ms;
    CHECK(until_ms != 0);
    while (now_ms < until_ms + 50) {
        wait_ms(16);
    }
    CHECK((int32_t)(app_render_state.pacer.last_ms - until_ms) >= 0);
}
#endif

static int library_reads;
static ByteSource counted_source;

static bool count_library_read(void *context, uint32_t offset, void *bytes, uint32_t length)
{
    library_reads++;
    return counted_source.read(context, offset, bytes, length);
}

static void playing_in_the_dark_leaves_the_library_alone_between_tracks(void)
{
    boot_with(with_volume(QUIET), false);
    start_playing();
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    wait_ms(3000);
    uint32_t duration = app_player_status().duration_ms;
    CHECK(duration > 0);
    counted_source = app_library.library.source;
    app_library.library.source.read = count_library_read;
    library_reads = 0;
    for (int pass = 0; pass < 100; pass++) {
        wait_ms(10);
    }
    CHECK_EQUAL(0, library_reads);
    app_library.library.source = counted_source;
    CHECK_EQUAL(duration, app_player_status().duration_ms);
}

static void a_dark_screen_takes_a_new_accent_when_it_wakes(void)
{
    Settings settings = with_volume(QUIET);
    settings.appearance = APPEARANCE_GRAPHITE;
    settings.accent = ACCENT_BLUE;
    boot_with(settings, false);
    start_playing();
    tap(KEY_POWER);
    wait_ms(100);
    Color before = app.theme.colors.accent;
    app_settings.settings.accent = ACCENT_RED;
    wait_ms(10);
    CHECK_EQUAL(before, app.theme.colors.accent);
    tap(KEY_POWER);
    CHECK(fake_hal_display_on());
    CHECK(app.theme.colors.accent != before);
}

static void unplugging_headphones_leaves_the_volume(void)
{
    boot_with(with_volume(BELOW_SAFE), false);
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_SINGLE_ENDED);
    step();
    start_playing();
    raise_volume(20);
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_NONE);
    step();
    CHECK_EQUAL(BELOW_SAFE + 20, fake_hal_audio_volume());
}

static void headphones_already_plugged_in_at_power_on_are_not_a_second_plug(void)
{
    boot_jack = HAL_AUDIO_JACK_BALANCED;
    boot_with(with_volume(BELOW_SAFE), false);
    boot_jack = HAL_AUDIO_JACK_NONE;
    start_playing();
    raise_volume(20);
    wait_ms(1000);
    CHECK_EQUAL(BELOW_SAFE + 20, fake_hal_audio_volume());
}

static void wired_headphones_plugged_in_during_storage_use_safe_start_once(void)
{
    for (int plugged = 0; plugged < 2; plugged++) {
        boot_jack = plugged ? HAL_AUDIO_JACK_SINGLE_ENDED : HAL_AUDIO_JACK_NONE;
        boot_with(with_volume(BELOW_SAFE), false);
        boot_jack = HAL_AUDIO_JACK_NONE;
        start_playing();
        raise_volume(20);
        app_release_audio();
        app_leave_storage();
        fake_hal_audio_set_jack(HAL_AUDIO_JACK_SINGLE_ENDED);
        app_start_after_storage();
        wait_ms(1200);
        CHECK_EQUAL(plugged ? BELOW_SAFE + 20 : SETTINGS_DEFAULT_SAFE_START_VOLUME,
                    fake_hal_audio_volume());
    }
}

static void boot_with_loud_bluetooth(void)
{
    Settings settings = with_volume(BELOW_SAFE);
    settings.bluetooth_volume = LOUD_BLUETOOTH;
    boot_with(settings, true);
    start_playing();
    raise_volume(20);
}

static void connect_buds(void)
{
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_CONNECTED;
    fake_hal_bluetooth()->connected = BUDS;
    step();
}

static void a_bluetooth_link_established_during_storage_uses_safe_start(void)
{
    boot_with_loud_bluetooth();
    app_release_audio();
    app_leave_storage();
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_CONNECTED;
    fake_hal_bluetooth()->connected = BUDS;
    app_start_after_storage();
    wait_ms(1200);
    CHECK_EQUAL(SETTINGS_DEFAULT_SAFE_START_VOLUME, fake_hal_audio_bluetooth_volume());
    CHECK_EQUAL(BELOW_SAFE + 20, fake_hal_audio_volume());
}

static void bluetooth_reconnecting_during_storage_uses_safe_start(void)
{
    boot_with_loud_bluetooth();
    fake_hal_bluetooth()->link.timeline.connected_ms = now_ms;
    connect_buds();
    raise_volume(5);
    app_release_audio();
    app_leave_storage();
    // The radio saw both transitions while the app was suspended.
    fake_hal_bluetooth()->link.timeline.connected_ms = now_ms;
    app_start_after_storage();
    wait_ms(1200);
    CHECK_EQUAL(SETTINGS_DEFAULT_SAFE_START_VOLUME, fake_hal_audio_bluetooth_volume());
}

static void a_live_bluetooth_link_keeps_its_level_after_storage_but_not_a_power_cycle(void)
{
    boot_with_loud_bluetooth();
    connect_buds();
    raise_volume(5);
    app_release_audio();
    app_leave_storage();
    app_start_after_storage();
    wait_ms(1200);
    CHECK_EQUAL(SETTINGS_DEFAULT_SAFE_START_VOLUME + 5, fake_hal_audio_bluetooth_volume());
    app_stop();
    app_start();
    wait_ms(1200);
    CHECK_EQUAL(SETTINGS_DEFAULT_SAFE_START_VOLUME, fake_hal_audio_bluetooth_volume());
}

static void bluetooth_headphones_connecting_lower_a_loud_volume(void)
{
    boot_with_loud_bluetooth();
    connect_buds();
    CHECK_EQUAL(SETTINGS_DEFAULT_SAFE_START_VOLUME, fake_hal_audio_bluetooth_volume());
    CHECK_EQUAL(SETTINGS_DEFAULT_SAFE_START_VOLUME, app_player_status().volume);
    CHECK_EQUAL(BELOW_SAFE + 20, fake_hal_audio_volume());
}

static void bluetooth_headphones_connecting_use_the_chosen_safe_start_level(void)
{
    Settings settings = with_volume(BELOW_SAFE);
    settings.bluetooth_volume = LOUD_BLUETOOTH;
    settings.safe_start_volume_level = 18;
    boot_with(settings, true);
    start_playing();
    connect_buds();
    CHECK_EQUAL(18, fake_hal_audio_bluetooth_volume());
    CHECK_EQUAL(18, app_player_status().volume);
    CHECK(toast_is("Connected to Buds"));
    wait_ms(TOAST_DURATION_MS + 50);
    wait_ms(10);
    CHECK(toast_is("Volume lowered to 18"));
}

static void the_default_bluetooth_level_is_kept_on_connect(void)
{
    boot_with(with_volume(BELOW_SAFE), true);
    start_playing();
    connect_buds();
    CHECK_EQUAL(SETTINGS_DEFAULT_BLUETOOTH_VOLUME, fake_hal_audio_bluetooth_volume());
    CHECK(!toast_shown_within("Volume lowered to 24", 2 * TOAST_DURATION_MS + 100));
}

static void a_quiet_bluetooth_level_is_kept_on_connect(void)
{
    Settings settings = with_volume(BELOW_SAFE);
    settings.bluetooth_volume = BELOW_SAFE;
    boot_with(settings, true);
    start_playing();
    connect_buds();
    CHECK_EQUAL(BELOW_SAFE, fake_hal_audio_bluetooth_volume());
}

static void safe_start_off_keeps_a_loud_bluetooth_level(void)
{
    Settings settings = with_volume(BELOW_SAFE);
    settings.bluetooth_volume = LOUD_BLUETOOTH;
    settings.safe_start_volume = false;
    boot_with(settings, true);
    start_playing();
    connect_buds();
    CHECK_EQUAL(LOUD_BLUETOOTH, fake_hal_audio_bluetooth_volume());
}

static void plugging_in_headphones_while_on_bluetooth_lowers_only_the_wired_level(void)
{
    playing_with_a_loud_volume();
    connect_buds();
    raise_volume(3);
    CHECK_EQUAL(SETTINGS_DEFAULT_BLUETOOTH_VOLUME + 3, fake_hal_audio_bluetooth_volume());
    CHECK_EQUAL(BELOW_SAFE + 20, fake_hal_audio_volume());
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_SINGLE_ENDED);
    step();
    CHECK_EQUAL(SETTINGS_DEFAULT_SAFE_START_VOLUME, fake_hal_audio_volume());
    CHECK_EQUAL(SETTINGS_DEFAULT_BLUETOOTH_VOLUME + 3, fake_hal_audio_bluetooth_volume());
}

static void bluetooth_streaming_with_the_screen_off_rests_between_passes(void)
{
    boot_with(with_volume(QUIET), true);
    start_playing();
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_CONNECTED;
    fake_hal_bluetooth()->connected = BUDS;
    step();
    tap(KEY_POWER);
    wait_ms(1000);
    CHECK(fake_hal_bluetooth_powered());
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK_EQUAL(10, (int)app_pass_interval_ms());
}

static void the_volume_toast_follows_the_bluetooth_toast(void)
{
    boot_with_loud_bluetooth();
    connect_buds();
    CHECK(toast_is("Connected to Buds"));
    wait_ms(TOAST_DURATION_MS + 50);
    wait_ms(10);
    CHECK(toast_is("Volume lowered to 24"));
}

static void the_volume_toast_is_dropped_once_the_volume_changed(void)
{
    boot_with_loud_bluetooth();
    connect_buds();
    tap(KEY_VOLUME_UP);
    wait_ms(TOAST_DURATION_MS + 50);
    wait_ms(10);
    CHECK(app_toast_text() == NULL);
}

static void boot_charging_with_volume(uint8_t volume)
{
    fake_hal_reset();
    add_player_files();
    Settings settings = with_volume(volume);
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    CHECK(hal_internal_file_write(SETTINGS_STORE_PATH, bytes, sizeof bytes));
    fake_hal_set_battery((HalBattery){
        .known = true, .percent = 64, .millivolts = 3900, .usb_power = true, .charging = true});
    fake_hal_set_usb_start(true);
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
}

static void turning_on_from_the_charging_screen_lowers_a_loud_volume(void)
{
    boot_charging_with_volume(LOUD);
    CHECK(app_charging());
    CHECK_EQUAL(LOUD, fake_hal_audio_volume());
    hold(KEY_POWER, 2100);
    CHECK(!app_charging());
    CHECK_EQUAL(SETTINGS_DEFAULT_SAFE_START_VOLUME, fake_hal_audio_volume());
}

static void storage_from_the_charging_screen_lowers_a_loud_wired_volume(void)
{
    for (int via_chooser = 0; via_chooser < 2; via_chooser++) {
        boot_charging_with_volume(LOUD);
        CHECK(app_charging());
        CHECK_EQUAL(LOUD, fake_hal_audio_volume());
        if (via_chooser != 0) {
            app_open_usb_modes();
            CHECK(!app_charging());
        }
        app_release_audio();
        app_leave_storage();
        app_start_after_storage();
        CHECK(!app_charging());
        CHECK_EQUAL(SETTINGS_DEFAULT_SAFE_START_VOLUME, fake_hal_audio_volume());
        CHECK(toast_shown_within("Volume lowered to 24", 2 * TOAST_DURATION_MS));
    }
}

static void paused_for_a_minute(Settings settings)
{
    boot_with(settings, false);
    start_playing();
    fake_hal_audio_set_position(42000);
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    for (int second = 0; second < 61; second++) {
        wait_ms(1000);
    }
}

static void resuming_after_a_minute_jumps_back_three_seconds(void)
{
    paused_for_a_minute(settings_defaults());
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    uint32_t start = fake_hal_audio_play_start();
    CHECK(start >= 38950 && start <= 39000);
}

static void rewind_off_resumes_where_it_paused(void)
{
    Settings settings = settings_defaults();
    settings.rewind_on_resume = false;
    paused_for_a_minute(settings);
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK_EQUAL(42000, fake_hal_audio_play_start());
}

static void a_resume_after_power_off_starts_twenty_seconds_back(void)
{
    boot_with(settings_defaults(), false);
    start_playing();
    fake_hal_audio_set_position(42000);
    tap(KEY_PLAY);
    app_stop();
    Settings settings = settings_defaults();
    settings.start_screen = START_NOW_PLAYING;
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    CHECK(hal_internal_file_write(SETTINGS_STORE_PATH, bytes, sizeof bytes));
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
    wait_ms(1200);
    CHECK(strcmp(app_screen_title(), "Now Playing") == 0);
    CHECK_EQUAL(42000 - RESUME_REWIND_COLD_MUSIC_MS, app_player_status().position_ms);
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK_EQUAL(42000 - RESUME_REWIND_COLD_MUSIC_MS, fake_hal_audio_play_start());
}

static void open_settings_row(int group, int row, const char *title)
{
    boot_with(settings_defaults(), false);
    start_playing();
    hold(KEY_BACK, 1000);
    tap(KEY_VOLUME_DOWN);
    tap(KEY_PLAY);
    CHECK(strcmp(app_screen_title(), "Settings") == 0);
    for (int step = 0; step < group; step++) {
        tap(KEY_VOLUME_UP);
    }
    tap(KEY_PLAY);
    for (int step = 0; step < row; step++) {
        tap(KEY_VOLUME_UP);
    }
    tap(KEY_PLAY);
    CHECK(strcmp(app_screen_title(), title) == 0);
}

static Settings saved_settings(void)
{
    SettingsStore saved;
    settings_store_load(&saved);
    return saved.settings;
}

static void the_rewind_row_turns_rewinding_off(void)
{
    open_settings_row(1, 5, "Playback");
    CHECK(!saved_settings().rewind_on_resume);
    app_settings.settings.buttons_wake = false;
    tap(KEY_POWER);
    fake_hal_audio_set_position(42000);
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    wait_ms(61000);
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK_EQUAL(42000, fake_hal_audio_play_start());
}

static void the_safe_volume_row_turns_the_cap_off(void)
{
    open_settings_row(0, 7, "Safe start volume");
    for (int option = 0; option < 3; option++) {
        tap(KEY_VOLUME_DOWN);
    }
    tap(KEY_PLAY);
    Settings saved = saved_settings();
    CHECK(!saved.safe_start_volume);
    CHECK_EQUAL(SETTINGS_DEFAULT_SAFE_START_VOLUME, saved.safe_start_volume_level);
}

static void the_safe_volume_row_picks_a_level(void)
{
    open_settings_row(0, 7, "Safe start volume");
    tap(KEY_VOLUME_UP);
    tap(KEY_VOLUME_UP);
    tap(KEY_PLAY);
    Settings saved = saved_settings();
    CHECK(saved.safe_start_volume);
    CHECK_EQUAL(36, saved.safe_start_volume_level);
}

static void the_speed_row_saves_and_applies_a_faster_speed(void)
{
    open_settings_row(1, 4, "Playback speed");
    for (int option = 0; option < 2; option++) {
        tap(KEY_VOLUME_UP);
    }
    tap(KEY_PLAY);
    CHECK(strcmp(app_screen_title(), "Playback") == 0);
    CHECK_EQUAL(4, saved_settings().playback_speed);
    CHECK_EQUAL(150, fake_hal_audio_speed());
    CHECK_EQUAL(150, app_player_status().speed);
}

static void a_saved_speed_is_applied_at_power_on(void)
{
    Settings settings = settings_defaults();
    settings.playback_speed = 1;
    boot_with(settings, false);
    CHECK_EQUAL(75, fake_hal_audio_speed());
    CHECK_EQUAL(75, app_player_status().speed);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_loud_volume_is_lowered_at_power_on_with_a_toast),
        TEST_CASE(a_loud_volume_comes_back_lowered_once_a_missing_profile_file_is_made),
        TEST_CASE(a_quiet_volume_is_never_raised_at_power_on),
        TEST_CASE(safe_start_volume_off_keeps_a_loud_volume),
        TEST_CASE(the_chosen_level_is_the_cap),
        TEST_CASE(the_lowered_volume_is_saved),
        TEST_CASE(plugging_in_headphones_lowers_a_loud_volume),
        TEST_CASE(raising_the_volume_after_the_cap_is_left_alone),
        TEST_CASE(plugging_in_the_other_jack_lowers_the_volume_again),
        TEST_CASE(unplugging_headphones_leaves_the_volume),
        TEST_CASE(headphones_already_plugged_in_at_power_on_are_not_a_second_plug),
        TEST_CASE(wired_headphones_plugged_in_during_storage_use_safe_start_once),
        TEST_CASE(a_bluetooth_link_established_during_storage_uses_safe_start),
        TEST_CASE(bluetooth_reconnecting_during_storage_uses_safe_start),
        TEST_CASE(a_live_bluetooth_link_keeps_its_level_after_storage_but_not_a_power_cycle),
        TEST_CASE(bluetooth_headphones_connecting_lower_a_loud_volume),
        TEST_CASE(bluetooth_headphones_connecting_use_the_chosen_safe_start_level),
        TEST_CASE(bluetooth_streaming_with_the_screen_off_rests_between_passes),
        TEST_CASE(the_default_bluetooth_level_is_kept_on_connect),
        TEST_CASE(a_quiet_bluetooth_level_is_kept_on_connect),
        TEST_CASE(safe_start_off_keeps_a_loud_bluetooth_level),
        TEST_CASE(plugging_in_headphones_while_on_bluetooth_lowers_only_the_wired_level),
        TEST_CASE(plugging_in_headphones_keeps_a_half_step_below_the_safe_level),
        TEST_CASE(plugging_in_headphones_drops_a_half_step_above_the_safe_level),
        TEST_CASE(a_half_step_survives_charging_and_a_reload),
#if !BOARD_INPUT_HAS_WHEEL
        TEST_CASE(a_letter_shown_while_jumping_leaves_a_resting_list),
#endif
        TEST_CASE(playing_in_the_dark_leaves_the_library_alone_between_tracks),
        TEST_CASE(a_dark_screen_takes_a_new_accent_when_it_wakes),
        TEST_CASE(the_volume_toast_follows_the_bluetooth_toast),
        TEST_CASE(the_volume_toast_is_dropped_once_the_volume_changed),
        TEST_CASE(turning_on_from_the_charging_screen_lowers_a_loud_volume),
        TEST_CASE(storage_from_the_charging_screen_lowers_a_loud_wired_volume),
        TEST_CASE(resuming_after_a_minute_jumps_back_three_seconds),
        TEST_CASE(rewind_off_resumes_where_it_paused),
        TEST_CASE(a_resume_after_power_off_starts_twenty_seconds_back),
        TEST_CASE(the_rewind_row_turns_rewinding_off),
        TEST_CASE(the_safe_volume_row_turns_the_cap_off),
        TEST_CASE(the_safe_volume_row_picks_a_level),
        TEST_CASE(the_speed_row_saves_and_applies_a_faster_speed),
        TEST_CASE(a_saved_speed_is_applied_at_power_on),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
