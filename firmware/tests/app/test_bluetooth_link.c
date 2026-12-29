#include <string.h>

#include "bluetooth_link.h"
#include "bluetooth_store.h"
#include "board_layout.h"
#include "check.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "player.h"

enum {
    START_MS = 1000,
    BACK_IN_BLACK = 0,
    SEED = 7
};

static const HalBluetoothDevice BUDS = {.address = {1, 2, 3, 4, 5, 6}, .name = "Buds"};
static const HalBluetoothDevice SPEAKER = {.address = {9, 8, 7, 6, 5, 4}, .name = "Speaker"};

static FixtureLibrary fixture;
static Player player;
static Toast toast;
static BluetoothLink link;

static void fresh(void)
{
    fake_hal_reset();
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_NONE);
    player_init(&player, fixture_library_open(&fixture));
    toast = (Toast){0};
}

static void save(bool enabled, const HalBluetoothDevice *device)
{
    BluetoothSaved saved = {.enabled = enabled, .count = device != NULL ? 1 : 0};
    if (device != NULL) {
        saved.devices[0] = *device;
    }
    bluetooth_store_save(&saved);
}

static void start(void)
{
    bluetooth_link_start(&link, &toast, START_MS);
}

static void step(uint32_t now_ms)
{
    bluetooth_link_step(&link, &player, now_ms);
}

static void play_at(uint32_t position)
{
    BrowseQuery album = {.kind = BROWSE_ALBUM_TRACKS,
                         .group = LIBRARY_ARTISTS,
                         .subject = BACK_IN_BLACK,
                         .artist = LIBRARY_NONE};
    CHECK(player_play_list(&player, album, position, SEED));
}

static void play(void)
{
    play_at(0);
}

static void ready(void)
{
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_READY;
}

static void connect_to(const HalBluetoothDevice *device)
{
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_CONNECTED;
    fake_hal_bluetooth()->connected = *device;
}

static void pair_with(const HalBluetoothDevice *device, uint32_t now_ms)
{
    bluetooth_link_pair(&link, device, now_ms);
    connect_to(device);
}

static BluetoothSaved stored(void)
{
    BluetoothSaved saved;
    bluetooth_store_load(&saved);
    return saved;
}

static bool summary_is(const char *text)
{
    return strcmp(text, bluetooth_link_summary(&link)) == 0;
}

static bool toast_is(const char *text)
{
    return toast.visible && strcmp(text, toast.text) == 0;
}

static void starts_off_when_never_turned_on(void)
{
    fresh();
    start();
    step(START_MS);
    CHECK(!fake_hal_bluetooth_powered());
    CHECK(summary_is("Off"));
}

static void turning_on_powers_the_module_and_is_remembered(void)
{
    fresh();
    start();
    bluetooth_link_set_enabled(&link, true, START_MS);
    CHECK(fake_hal_bluetooth_powered());
    CHECK(stored().enabled);
    CHECK(summary_is("Starting…"));
}

static void turning_off_powers_the_module_down(void)
{
    fresh();
    save(true, NULL);
    start();
    bluetooth_link_set_enabled(&link, false, START_MS + 100);
    CHECK(!fake_hal_bluetooth_powered());
    CHECK(!stored().enabled);
    CHECK(summary_is("Off"));
}

static void power_on_reconnects_the_saved_device(void)
{
    fresh();
    save(true, &BUDS);
    start();
    CHECK(fake_hal_bluetooth_powered());
    ready();
    step(START_MS + 100);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    CHECK(strcmp("Buds", fake_hal_bluetooth_connect_target()->name) == 0);
}

static void a_failed_reconnect_is_retried_later(void)
{
    fresh();
    save(true, &BUDS);
    start();
    ready();
    step(START_MS + 100);
    step(START_MS + 200);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    step(START_MS + 100 + BLUETOOTH_LINK_RETRY_MS);
    CHECK_EQUAL(2, fake_hal_bluetooth_connect_count());
}

static void a_paired_reply_is_waited_for_without_searching(void)
{
    fresh();
    save(true, &BUDS);
    start();
    bluetooth_link_browse(&link, true, START_MS);
    ready();
    step(START_MS + 100);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    fake_hal_bluetooth()->pairing = HAL_BLUETOOTH_PAIRED;
    step(START_MS + 1000);
    step(START_MS + 100 + BLUETOOTH_LINK_CONFIRM_MS - 1);
    CHECK_EQUAL(0, fake_hal_bluetooth_scan_count());
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    CHECK_EQUAL(0, fake_hal_bluetooth_disconnect_count());
}

static void a_stalled_pairing_is_reset_and_tried_again(void)
{
    fresh();
    save(true, &BUDS);
    start();
    ready();
    step(START_MS + 100);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    fake_hal_bluetooth()->pairing = HAL_BLUETOOTH_PAIRED;
    step(START_MS + 1000);
    step(START_MS + 1000 + BLUETOOTH_LINK_CONFIRM_MS - 1);
    CHECK_EQUAL(0, fake_hal_bluetooth_disconnect_count());
    uint32_t stalled_ms = START_MS + 1000 + BLUETOOTH_LINK_CONFIRM_MS;
    step(stalled_ms);
    CHECK_EQUAL(1, fake_hal_bluetooth_disconnect_count());
    fake_hal_bluetooth()->pairing = HAL_BLUETOOTH_PAIRING_NONE;
    step(stalled_ms + BLUETOOTH_LINK_RESET_MS - 1);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    step(stalled_ms + BLUETOOTH_LINK_RESET_MS);
    CHECK_EQUAL(2, fake_hal_bluetooth_connect_count());
    CHECK(strcmp("Buds", fake_hal_bluetooth_connect_target()->name) == 0);
}

static void restart_for_search(uint32_t failed_ms)
{
    step(failed_ms);
    CHECK(!fake_hal_bluetooth_powered());
    CHECK(summary_is("Searching…"));
    step(failed_ms + BLUETOOTH_LINK_RESTART_MS - 1);
    CHECK(!fake_hal_bluetooth_powered());
    step(failed_ms + BLUETOOTH_LINK_RESTART_MS);
    CHECK(fake_hal_bluetooth_powered());
    CHECK_EQUAL(HAL_BLUETOOTH_STARTING, fake_hal_bluetooth()->state);
    CHECK(summary_is("Searching…"));
    CHECK_EQUAL(BLUETOOTH_DEVICE_IDLE, bluetooth_link_device_state(&link, 0));
    ready();
    step(failed_ms + BLUETOOTH_LINK_RESTART_MS + 100);
}

static void a_search_and_a_reconnect_take_turns(void)
{
    fresh();
    save(true, &BUDS);
    start();
    bluetooth_link_browse(&link, true, START_MS);
    ready();
    step(START_MS + 100);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    fake_hal_bluetooth()->pairing = HAL_BLUETOOTH_PAIRING_FAILED;
    restart_for_search(START_MS + 200);
    CHECK_EQUAL(1, fake_hal_bluetooth_scan_count());
    CHECK_EQUAL(HAL_BLUETOOTH_SCANNING, fake_hal_bluetooth()->state);
    step(START_MS + 100 + 2 * BLUETOOTH_LINK_RETRY_MS);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    CHECK(summary_is("Searching…"));
    ready();
    step(START_MS + 100 + 2 * BLUETOOTH_LINK_RETRY_MS + 100);
    CHECK_EQUAL(2, fake_hal_bluetooth_connect_count());
    CHECK_EQUAL(1, fake_hal_bluetooth_scan_count());
}

static void the_first_search_after_power_on_needs_no_restart(void)
{
    fresh();
    save(true, &BUDS);
    start();
    bluetooth_link_browse(&link, true, START_MS);
    bluetooth_link_search(&link, START_MS + 50);
    ready();
    step(START_MS + 100);
    CHECK(fake_hal_bluetooth_powered());
    CHECK_EQUAL(1, fake_hal_bluetooth_scan_count());
    CHECK_EQUAL(0, fake_hal_bluetooth_connect_count());
}

static void pair_new_device_after_a_connect_attempt_restarts_the_module(void)
{
    fresh();
    save(true, &BUDS);
    start();
    ready();
    step(START_MS + 100);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_CONNECTING;
    step(START_MS + 200);
    bluetooth_link_search(&link, START_MS + 300);
    CHECK_EQUAL(1, fake_hal_bluetooth_disconnect_count());
    ready();
    restart_for_search(START_MS + 400);
    CHECK_EQUAL(1, fake_hal_bluetooth_scan_count());
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
}

static void a_device_chosen_during_a_restart_connects_once_the_module_is_ready(void)
{
    fresh();
    save(true, &BUDS);
    start();
    bluetooth_link_browse(&link, true, START_MS);
    ready();
    step(START_MS + 100);
    fake_hal_bluetooth()->pairing = HAL_BLUETOOTH_PAIRING_FAILED;
    step(START_MS + 200);
    CHECK(!fake_hal_bluetooth_powered());
    bluetooth_link_pair(&link, &SPEAKER, START_MS + 300);
    CHECK(summary_is("Connecting…"));
    step(START_MS + 200 + BLUETOOTH_LINK_RESTART_MS);
    ready();
    step(START_MS + 300 + BLUETOOTH_LINK_RESTART_MS);
    CHECK_EQUAL(0, fake_hal_bluetooth_scan_count());
    CHECK_EQUAL(2, fake_hal_bluetooth_connect_count());
    CHECK(strcmp("Speaker", fake_hal_bluetooth_connect_target()->name) == 0);
}

static void leaving_the_screen_during_a_restart_drops_the_search(void)
{
    fresh();
    save(true, &BUDS);
    start();
    bluetooth_link_browse(&link, true, START_MS);
    ready();
    step(START_MS + 100);
    fake_hal_bluetooth()->pairing = HAL_BLUETOOTH_PAIRING_FAILED;
    step(START_MS + 200);
    CHECK(!fake_hal_bluetooth_powered());
    bluetooth_link_browse(&link, false, START_MS + 300);
    step(START_MS + 200 + BLUETOOTH_LINK_RESTART_MS);
    CHECK(fake_hal_bluetooth_powered());
    ready();
    step(START_MS + 300 + BLUETOOTH_LINK_RESTART_MS);
    CHECK_EQUAL(0, fake_hal_bluetooth_scan_count());
    step(START_MS + 100 + BLUETOOTH_LINK_RETRY_MS);
    CHECK_EQUAL(2, fake_hal_bluetooth_connect_count());
}

static void turning_bluetooth_off_during_a_restart_keeps_it_off(void)
{
    fresh();
    save(true, &BUDS);
    start();
    bluetooth_link_browse(&link, true, START_MS);
    ready();
    step(START_MS + 100);
    fake_hal_bluetooth()->pairing = HAL_BLUETOOTH_PAIRING_FAILED;
    step(START_MS + 200);
    bluetooth_link_set_enabled(&link, false, START_MS + 300);
    step(START_MS + 300 + BLUETOOTH_LINK_RESTART_MS);
    CHECK(!fake_hal_bluetooth_powered());
    CHECK(summary_is("Off"));
}

static void nothing_is_retried_while_connecting(void)
{
    fresh();
    save(true, &BUDS);
    start();
    ready();
    step(START_MS + 100);
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_CONNECTING;
    step(START_MS + 100 + BLUETOOTH_LINK_RETRY_MS);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
}

static void powering_off_for_usb_cancels_a_pending_scan_restart(void)
{
    fresh();
    save(true, &BUDS);
    start();
    bluetooth_link_browse(&link, true, START_MS);
    ready();
    step(START_MS + 100);
    fake_hal_bluetooth()->pairing = HAL_BLUETOOTH_PAIRING_FAILED;
    step(START_MS + 200);
    CHECK(link.restarting);
    bluetooth_link_power_off(&link);
    step(START_MS + 200 + BLUETOOTH_LINK_RESTART_MS);
    CHECK(!fake_hal_bluetooth_powered());
    CHECK(!link.search_now);
    CHECK(link.dozing);
    CHECK(stored().enabled);
}

static void connecting_saves_the_device_and_says_so(void)
{
    fresh();
    save(true, NULL);
    start();
    pair_with(&SPEAKER, START_MS + 50);
    step(START_MS + 100);
    BluetoothSaved saved = stored();
    CHECK_EQUAL(1, saved.count);
    CHECK(strcmp("Speaker", saved.devices[0].name) == 0);
    CHECK(toast_is("Connected to Speaker"));
    CHECK(summary_is("Speaker"));
}

static void resuming_keeps_a_live_connection(void)
{
    fresh();
    save(true, &SPEAKER);
    start();
    connect_to(&SPEAKER);
    step(START_MS + 100);
    bluetooth_link_resume(&link, &toast, START_MS + 60000);
    CHECK_EQUAL(HAL_BLUETOOTH_CONNECTED, fake_hal_bluetooth()->state);
    CHECK(summary_is("Speaker"));
}

static void resuming_wakes_a_module_that_is_off(void)
{
    fresh();
    save(true, NULL);
    start();
    hal_bluetooth_set_power(false);
    bluetooth_link_resume(&link, &toast, START_MS + 100);
    CHECK(fake_hal_bluetooth_powered());
}

static void playing_with_nothing_plugged_in_streams(void)
{
    fresh();
    save(true, &BUDS);
    start();
    connect_to(&BUDS);
    step(START_MS + 100);
    CHECK(!fake_hal_bluetooth()->streaming);
    play();
    step(START_MS + 200);
    CHECK(fake_hal_bluetooth()->streaming);
    player_toggle_pause(&player);
    step(START_MS + 300);
    CHECK(!fake_hal_bluetooth()->streaming);
}

static void a_failed_stream_start_cannot_leave_the_track_running_silently(void)
{
    fresh();
    save(true, &BUDS);
    start();
    connect_to(&BUDS);
    play();
    step(START_MS + 100);
    CHECK(link.streamed);
    fake_hal_bluetooth()->streaming = false;
    step(START_MS + 200);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    CHECK(!link.streamed);
    CHECK(link.connected);
    player_toggle_pause(&player);
    step(START_MS + 300);
    CHECK(fake_hal_bluetooth()->streaming);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
}

static void a_failed_stream_start_pauses_even_when_wired_fallback_is_plugged_in(void)
{
    fresh();
    BluetoothSaved saved = {
        .enabled = true, .prefer_bluetooth = true, .count = 1, .devices = {BUDS}};
    bluetooth_store_save(&saved);
    start();
    connect_to(&BUDS);
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_SINGLE_ENDED);
    play();
    step(START_MS + 100);
    CHECK(link.streamed);
    fake_hal_bluetooth()->streaming = false;
    step(START_MS + 200);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    CHECK(!link.streamed);
    CHECK(link.connected);
    player_toggle_pause(&player);
    step(START_MS + 300);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
    CHECK(link.streamed);
    ready();
    step(START_MS + 400);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
    CHECK(!link.streamed);
    CHECK(!link.connected);
}

static void headphones_take_the_sound_back(void)
{
    fresh();
    save(true, &BUDS);
    start();
    connect_to(&BUDS);
    play();
    step(START_MS + 100);
    CHECK(fake_hal_bluetooth()->streaming);
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_SINGLE_ENDED);
    step(START_MS + 200);
    CHECK(!fake_hal_bluetooth()->streaming);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
}

static void the_buds_wait_for_the_next_play_after_headphones(void)
{
    fresh();
    save(true, &BUDS);
    start();
    connect_to(&BUDS);
    play();
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_SINGLE_ENDED);
    step(START_MS + 100);
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_NONE);
    step(START_MS + 200);
    CHECK(!fake_hal_bluetooth()->streaming);
    player_toggle_pause(&player);
    step(START_MS + 300);
    player_toggle_pause(&player);
    step(START_MS + 400);
    CHECK(fake_hal_bluetooth()->streaming);
}

static void bluetooth_preference_routes_and_falls_back_without_pausing(void)
{
    const HalAudioJack jacks[] = {HAL_AUDIO_JACK_SINGLE_ENDED, HAL_AUDIO_JACK_BALANCED};
    for (int jack = 0; jack < 2; jack++) {
        fresh();
        BluetoothSaved saved = {
            .enabled = true, .prefer_bluetooth = true, .count = 1, .devices = {BUDS}};
        bluetooth_store_save(&saved);
        CHECK(stored().prefer_bluetooth);
        start();
        connect_to(&BUDS);
        fake_hal_audio_set_jack(jacks[jack]);
        play();
        step(START_MS + 100);
        CHECK(fake_hal_bluetooth()->streaming);
        uint8_t wired_volume = player_volume(&player, PLAYER_OUTPUT_WIRED);
        uint8_t bluetooth_volume = player.bluetooth_volume;
        player_change_volume(&player, 1);
        CHECK_EQUAL(wired_volume, player_volume(&player, PLAYER_OUTPUT_WIRED));
        CHECK_EQUAL(bluetooth_volume + 1, player.bluetooth_volume);
        ready();
        step(START_MS + 200);
        CHECK_EQUAL(PLAYER_PLAYING, player.state);
        CHECK_EQUAL(wired_volume, player_status(&player).volume);
    }
}

static void a_v1_bluetooth_record_without_preference_keeps_wired_priority(void)
{
    enum {
        OLD_RECORD_BYTES = 6 +
            BLUETOOTH_STORE_DEVICES * (HAL_BLUETOOTH_ADDRESS_SIZE + HAL_BLUETOOTH_NAME_CAPACITY)
    };
    fresh();
    save(true, &BUDS);
    uint32_t size;
    const uint8_t *data = fake_hal_file_bytes(BLUETOOTH_STORE_PATH, &size);
    CHECK(data != NULL && size >= OLD_RECORD_BYTES);
    uint8_t record[OLD_RECORD_BYTES];
    memcpy(record, data, sizeof record);
    CHECK(hal_file_write(BLUETOOTH_STORE_PATH, record, sizeof record));
    BluetoothSaved saved = stored();
    CHECK(saved.enabled);
    CHECK_EQUAL(1, saved.count);
    CHECK(!saved.prefer_bluetooth);
}

static void the_buds_pause_and_resume_playback(void)
{
    fresh();
    save(true, &BUDS);
    start();
    connect_to(&BUDS);
    play();
    step(START_MS + 100);
    fake_hal_bluetooth()->remote.pauses++;
    step(START_MS + 100 + BLUETOOTH_LINK_ECHO_MS);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    CHECK(!fake_hal_bluetooth()->streaming);
    fake_hal_bluetooth()->remote.plays++;
    step(START_MS + 100 + 2 * BLUETOOTH_LINK_ECHO_MS);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
    CHECK(fake_hal_bluetooth()->streaming);
}

static void the_buds_resume_a_pause_that_went_to_standby_at_its_place(void)
{
    fresh();
    save(true, &BUDS);
    start();
    connect_to(&BUDS);
    play();
    step(START_MS + 100);
    fake_hal_audio_set_position(42000);
    fake_hal_bluetooth()->remote.pauses++;
    step(START_MS + 100 + BLUETOOTH_LINK_ECHO_MS);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    uint32_t paused_ms = START_MS + 1000;
    player_update(&player, paused_ms);
    player_update(&player, paused_ms + PLAYER_PAUSE_RELEASE_MS);
    CHECK(player_in_standby(&player));
    step(paused_ms + PLAYER_PAUSE_RELEASE_MS);
    CHECK(link.connected);
    fake_hal_bluetooth()->remote.plays++;
    step(paused_ms + PLAYER_PAUSE_RELEASE_MS + BLUETOOTH_LINK_ECHO_MS);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
    CHECK_EQUAL(42000, fake_hal_audio_play_start());
    CHECK(fake_hal_bluetooth()->streaming);
}

static void the_buds_resume_a_player_pause_from_standby(void)
{
    fresh();
    save(true, &BUDS);
    start();
    connect_to(&BUDS);
    play();
    step(START_MS + 100);
    fake_hal_audio_set_position(42000);
    player_toggle_pause(&player);
    step(START_MS + 100 + BLUETOOTH_LINK_ECHO_MS);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    uint32_t paused_ms = START_MS + 1000;
    player_update(&player, paused_ms);
    player_update(&player, paused_ms + PLAYER_PAUSE_RELEASE_MS);
    CHECK(player_in_standby(&player));
    step(paused_ms + PLAYER_PAUSE_RELEASE_MS);
    CHECK(link.connected);
    fake_hal_bluetooth()->remote.plays++;
    step(paused_ms + PLAYER_PAUSE_RELEASE_MS + BLUETOOTH_LINK_ECHO_MS);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
    CHECK_EQUAL(42000, fake_hal_audio_play_start());
    CHECK(fake_hal_bluetooth()->streaming);
}

static void a_pause_report_right_after_play_is_ignored(void)
{
    fresh();
    save(true, &BUDS);
    start();
    connect_to(&BUDS);
    play();
    step(START_MS + 100);
    player_toggle_pause(&player);
    step(START_MS + 100 + BLUETOOTH_LINK_ECHO_MS);
    player_toggle_pause(&player);
    fake_hal_bluetooth()->remote.pauses++;
    step(START_MS + 200 + 2 * BLUETOOTH_LINK_ECHO_MS);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
    CHECK(fake_hal_bluetooth()->streaming);
    CHECK(!toast.visible || strcmp("Paused by Buds", toast.text) != 0);
}

static void a_pause_from_the_buds_says_so(void)
{
    fresh();
    save(true, &BUDS);
    start();
    connect_to(&BUDS);
    play();
    step(START_MS + 100);
    fake_hal_bluetooth()->remote.pauses++;
    step(START_MS + 100 + BLUETOOTH_LINK_ECHO_MS);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    CHECK(toast_is("Paused by Buds"));
}

static void reports_right_after_the_stream_starts_are_ignored(void)
{
    fresh();
    save(true, &BUDS);
    start();
    connect_to(&BUDS);
    play();
    step(START_MS + 100);
    fake_hal_bluetooth()->remote.pauses++;
    step(START_MS + 200);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
    CHECK(fake_hal_bluetooth()->streaming);
}

static void a_settled_play_report_resumes_what_the_player_paused(void)
{
    fresh();
    save(true, &BUDS);
    start();
    connect_to(&BUDS);
    play();
    step(START_MS + 100);
    player_toggle_pause(&player);
    step(START_MS + 200);
    fake_hal_bluetooth()->remote.plays++;
    step(START_MS + 200 + BLUETOOTH_LINK_ECHO_MS);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
}

static void the_buds_skip_tracks(void)
{
    fresh();
    save(true, &BUDS);
    start();
    connect_to(&BUDS);
    play();
    step(START_MS + 100);
    uint16_t first = player.track;
    fake_hal_bluetooth()->remote.nexts++;
    step(START_MS + 200);
    CHECK(player.track != first);
    fake_hal_bluetooth()->remote.previouses++;
    step(START_MS + 300);
    CHECK_EQUAL(first, player.track);
}

static void presses_from_before_the_connection_are_ignored(void)
{
    fresh();
    save(true, &BUDS);
    start();
    play();
    fake_hal_bluetooth()->remote.nexts = 3;
    uint16_t first = player.track;
    connect_to(&BUDS);
    step(START_MS + 100);
    CHECK_EQUAL(first, player.track);
}

static void losing_the_buds_pauses_playback(void)
{
    fresh();
    save(true, &BUDS);
    start();
    connect_to(&BUDS);
    play();
    step(START_MS + 100);
    ready();
    step(START_MS + 200);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    CHECK(toast_is("Disconnected from Buds"));
}

static void an_unused_module_switches_itself_off(void)
{
    fresh();
    save(true, &BUDS);
    start();
    ready();
    step(START_MS + BLUETOOTH_LINK_IDLE_OFF_MS - 1);
    CHECK(fake_hal_bluetooth_powered());
    step(START_MS + BLUETOOTH_LINK_IDLE_OFF_MS);
    CHECK(!fake_hal_bluetooth_powered());
    CHECK(stored().enabled);
    CHECK(summary_is("Not connected"));
}

static void browsing_leaves_a_dozing_module_off_until_asked(void)
{
    fresh();
    save(true, &BUDS);
    start();
    step(START_MS + BLUETOOTH_LINK_IDLE_OFF_MS);
    CHECK(!fake_hal_bluetooth_powered());
    bluetooth_link_browse(&link, true, START_MS + BLUETOOTH_LINK_IDLE_OFF_MS + 100);
    CHECK(!fake_hal_bluetooth_powered());
    CHECK(bluetooth_link_reconnect(&link, START_MS + BLUETOOTH_LINK_IDLE_OFF_MS + 200));
    CHECK(fake_hal_bluetooth_powered());
    CHECK(!bluetooth_link_reconnect(&link, START_MS + BLUETOOTH_LINK_IDLE_OFF_MS + 300));
    step(START_MS + 3 * BLUETOOTH_LINK_IDLE_OFF_MS);
    CHECK(fake_hal_bluetooth_powered());
}

static void browsing_searches_for_devices(void)
{
    fresh();
    save(true, NULL);
    start();
    bluetooth_link_browse(&link, true, START_MS);
    ready();
    step(START_MS + 100);
    CHECK_EQUAL(1, fake_hal_bluetooth_scan_count());
    CHECK(summary_is("Searching…"));
}

static void a_search_that_finds_remembered_headphones_connects_them(void)
{
    fresh();
    BluetoothSaved two = {.enabled = true, .count = 2, .devices = {SPEAKER, BUDS}};
    bluetooth_store_save(&two);
    start();
    bluetooth_link_browse(&link, true, START_MS);
    ready();
    step(START_MS + 100);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    fake_hal_bluetooth()->pairing = HAL_BLUETOOTH_PAIRING_FAILED;
    restart_for_search(START_MS + 200);
    CHECK_EQUAL(1, fake_hal_bluetooth_scan_count());
    fake_hal_bluetooth()->devices[0] = BUDS;
    fake_hal_bluetooth()->device_count = 1;
    fake_hal_bluetooth()->found_now = 1;
    step(START_MS + 1000);
    CHECK_EQUAL(0, fake_hal_bluetooth_stop_count());
    CHECK_EQUAL(2, fake_hal_bluetooth_connect_count());
    CHECK(strcmp("Buds", fake_hal_bluetooth_connect_target()->name) == 0);
    fake_hal_bluetooth()->pairing = HAL_BLUETOOTH_PAIRING_FAILED;
    ready();
    step(START_MS + 1100);
    CHECK_EQUAL(2, fake_hal_bluetooth_connect_count());
}

static void an_old_search_result_does_not_interrupt_a_new_search(void)
{
    fresh();
    save(true, &BUDS);
    start();
    bluetooth_link_browse(&link, true, START_MS);
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_SCANNING;
    fake_hal_bluetooth()->devices[0] = BUDS;
    fake_hal_bluetooth()->device_count = 1;
    fake_hal_bluetooth()->found_now = 0;
    step(START_MS + 100);
    CHECK_EQUAL(0, fake_hal_bluetooth_connect_count());
}

static void after_pair_new_device_remembered_headphones_only_show_as_nearby(void)
{
    fresh();
    save(true, &BUDS);
    start();
    connect_to(&BUDS);
    step(START_MS + 100);
    bluetooth_link_search(&link, START_MS + 200);
    ready();
    step(START_MS + 300);
    fake_hal_bluetooth()->devices[0] = BUDS;
    fake_hal_bluetooth()->device_count = 1;
    ready();
    step(START_MS + 400);
    CHECK_EQUAL(0, fake_hal_bluetooth_connect_count());
    CHECK(bluetooth_link_nearby(&link, 0));
}

static void pairing_connects_the_chosen_device(void)
{
    fresh();
    save(true, NULL);
    start();
    ready();
    bluetooth_link_pair(&link, &SPEAKER, START_MS + 100);
    step(START_MS + 100);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    CHECK(strcmp("Speaker", fake_hal_bluetooth_connect_target()->name) == 0);
}

static void devices_are_remembered_most_recent_first(void)
{
    fresh();
    save(true, &BUDS);
    start();
    pair_with(&SPEAKER, START_MS + 50);
    step(START_MS + 100);
    BluetoothSaved saved = stored();
    CHECK_EQUAL(2, saved.count);
    CHECK(strcmp("Speaker", saved.devices[0].name) == 0);
    CHECK(strcmp("Buds", saved.devices[1].name) == 0);
}

static void choosing_the_connected_device_disconnects_and_stays_off(void)
{
    fresh();
    save(true, &BUDS);
    start();
    connect_to(&BUDS);
    step(START_MS + 100);
    bluetooth_link_choose(&link, 0, START_MS + 200);
    CHECK_EQUAL(1, fake_hal_bluetooth_disconnect_count());
    ready();
    step(START_MS + 300);
    step(START_MS + 300 + 3 * BLUETOOTH_LINK_RETRY_MS);
    CHECK_EQUAL(0, fake_hal_bluetooth_connect_count());
    CHECK(summary_is("Not connected"));
    bluetooth_link_choose(&link, 0, START_MS + 400 + 3 * BLUETOOTH_LINK_RETRY_MS);
    step(START_MS + 400 + 3 * BLUETOOTH_LINK_RETRY_MS);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
}

static void choosing_another_device_switches_to_it(void)
{
    fresh();
    BluetoothSaved two = {.enabled = true, .count = 2, .devices = {BUDS, SPEAKER}};
    bluetooth_store_save(&two);
    start();
    connect_to(&BUDS);
    step(START_MS + 100);
    bluetooth_link_choose(&link, 1, START_MS + 200);
    CHECK_EQUAL(1, fake_hal_bluetooth_disconnect_count());
    CHECK_EQUAL(BLUETOOTH_DEVICE_CONNECTING, bluetooth_link_device_state(&link, 1));
    ready();
    step(START_MS + 300);
    step(START_MS + 200 + BLUETOOTH_LINK_RESET_MS);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    CHECK(strcmp("Speaker", fake_hal_bluetooth_connect_target()->name) == 0);
}

static void an_incoming_link_cannot_undo_a_manual_disconnect(void)
{
    fresh();
    save(true, &BUDS);
    start();
    connect_to(&BUDS);
    step(START_MS + 100);
    bluetooth_link_choose(&link, 0, START_MS + 200);
    ready();
    step(START_MS + 300);
    connect_to(&BUDS);
    step(START_MS + 400);
    CHECK_EQUAL(2, fake_hal_bluetooth_disconnect_count());
    CHECK(!link.connected);
    bluetooth_link_power_off(&link);
    bluetooth_link_resume(&link, &toast, START_MS + 500);
    CHECK(!fake_hal_bluetooth_powered());
    CHECK(bluetooth_link_reconnect(&link, START_MS + 600));
    ready();
    step(START_MS + 700);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
}

static void searching_disconnects_and_scans_without_reconnecting(void)
{
    fresh();
    save(true, &BUDS);
    start();
    connect_to(&BUDS);
    step(START_MS + 100);
    bluetooth_link_search(&link, START_MS + 200);
    CHECK_EQUAL(1, fake_hal_bluetooth_disconnect_count());
    ready();
    step(START_MS + 300);
    CHECK_EQUAL(1, fake_hal_bluetooth_scan_count());
    ready();
    step(START_MS + 300 + 2 * BLUETOOTH_LINK_RETRY_MS);
    CHECK_EQUAL(0, fake_hal_bluetooth_connect_count());
}

static void a_manual_search_does_not_restart_the_radio_when_the_scan_finishes(void)
{
    fresh();
    save(true, &BUDS);
    start();
    bluetooth_link_browse(&link, true, START_MS);
    bluetooth_link_search(&link, START_MS);
    ready();
    step(START_MS + 100);
    CHECK_EQUAL(1, fake_hal_bluetooth_scan_count());

    ready();
    step(START_MS + 200);
    step(START_MS + 200 + BLUETOOTH_LINK_RESTART_MS);
    CHECK_EQUAL(1, fake_hal_bluetooth_scan_count());
    CHECK(!bluetooth_link_searching(&link));
    CHECK_EQUAL(0, fake_hal_bluetooth_connect_count());

    bluetooth_link_choose(&link, 0, START_MS + 1000);
    ready();
    step(START_MS + 1000);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
}

static void a_reconnect_takes_priority_over_an_ongoing_scan(void)
{
    fresh();
    BluetoothSaved saved = {.enabled = true, .count = 2, .devices = {BUDS, SPEAKER}};
    bluetooth_store_save(&saved);
    start();
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_SCANNING;
    fake_hal_bluetooth()->devices[0] = SPEAKER;
    fake_hal_bluetooth()->device_count = 1;
    fake_hal_bluetooth()->found_now = 1;

    bluetooth_link_choose(&link, 0, START_MS + 100);
    step(START_MS + 100);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    CHECK(strcmp("Buds", fake_hal_bluetooth_connect_target()->name) == 0);
}

static void a_store_of_another_version_loads_nothing(void)
{
    fresh();
    uint8_t record[3 + 1 + 1 + 6 * 38 + 1] = {'B', 'T', 2, 1,   1,   1,   2,  3,
                                              4,   5,   6, 'B', 'u', 'd', 's'};
    fake_hal_add_file(BLUETOOTH_STORE_PATH, record, sizeof record);
    BluetoothSaved saved = stored();
    CHECK(!saved.enabled);
    CHECK_EQUAL(0, saved.count);
    record[2] = 1;
    saved = stored();
    CHECK(saved.enabled);
    CHECK_EQUAL(1, saved.count);
    CHECK(strcmp("Buds", saved.devices[0].name) == 0);
}

static void invalid_saved_device_indices_leave_the_connection_and_store_alone(void)
{
    fresh();
    BluetoothSaved two = {.enabled = true, .count = 2, .devices = {BUDS, SPEAKER}};
    bluetooth_store_save(&two);
    start();
    connect_to(&BUDS);
    step(START_MS + 100);
    const int invalid[] = {-1, 2, 100};
    for (uint32_t index = 0; index < sizeof invalid / sizeof invalid[0]; index++) {
        bluetooth_link_choose(&link, invalid[index], START_MS + 200);
        bluetooth_link_forget(&link, &player, invalid[index], START_MS + 150);
        CHECK_EQUAL(BLUETOOTH_DEVICE_IDLE, bluetooth_link_device_state(&link, invalid[index]));
        CHECK(!bluetooth_link_nearby(&link, invalid[index]));
    }
    BluetoothSaved saved = stored();
    CHECK_EQUAL(2, saved.count);
    CHECK(strcmp("Buds", saved.devices[0].name) == 0);
    CHECK(strcmp("Speaker", saved.devices[1].name) == 0);
    CHECK_EQUAL(0, fake_hal_bluetooth_disconnect_count());
    CHECK_EQUAL(BLUETOOTH_DEVICE_CONNECTED, bluetooth_link_device_state(&link, 0));
}

static void forgetting_a_pending_connection_cancels_it_without_retrying(void)
{
    fresh();
    save(true, &BUDS);
    start();
    ready();
    step(START_MS + 100);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_CONNECTING;
    bluetooth_link_forget(&link, &player, 0, START_MS + 150);
    CHECK_EQUAL(1, fake_hal_bluetooth_disconnect_count());
    CHECK_EQUAL(0, stored().count);
    ready();
    step(START_MS + 200 + 2 * BLUETOOTH_LINK_RETRY_MS);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    CHECK_EQUAL(0, stored().count);
}

static void forgetting_an_unconnected_device_keeps_the_other_connection(void)
{
    fresh();
    BluetoothSaved two = {.enabled = true, .count = 2, .devices = {BUDS, SPEAKER}};
    bluetooth_store_save(&two);
    start();
    connect_to(&SPEAKER);
    step(START_MS + 100);
    bluetooth_link_forget(&link, &player, 1, START_MS + 150);
    BluetoothSaved saved = stored();
    CHECK_EQUAL(1, saved.count);
    CHECK(strcmp("Speaker", saved.devices[0].name) == 0);
    CHECK_EQUAL(0, fake_hal_bluetooth_disconnect_count());
    CHECK_EQUAL(BLUETOOTH_DEVICE_CONNECTED, bluetooth_link_device_state(&link, 0));
}

static void forgetting_the_first_device_preserves_and_retries_the_next_one(void)
{
    fresh();
    BluetoothSaved two = {.enabled = true, .count = 2, .devices = {BUDS, SPEAKER}};
    bluetooth_store_save(&two);
    start();
    ready();
    step(START_MS + 100);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_CONNECTING;
    bluetooth_link_forget(&link, &player, 0, START_MS + 150);
    BluetoothSaved saved = stored();
    CHECK_EQUAL(1, saved.count);
    CHECK(strcmp("Speaker", saved.devices[0].name) == 0);
    CHECK_EQUAL(1, fake_hal_bluetooth_disconnect_count());
    ready();
    step(START_MS + 200 + 2 * BLUETOOTH_LINK_RETRY_MS);
    CHECK_EQUAL(2, fake_hal_bluetooth_connect_count());
    CHECK(strcmp("Speaker", fake_hal_bluetooth_connect_target()->name) == 0);
}

static void connecting_without_a_toast_still_remembers_the_device(void)
{
    fresh();
    save(true, NULL);
    bluetooth_link_start(&link, NULL, START_MS);
    pair_with(&BUDS, START_MS + 50);
    step(START_MS + 100);
    CHECK_EQUAL(BLUETOOTH_DEVICE_CONNECTED, bluetooth_link_device_state(&link, 0));
    CHECK_EQUAL(1, stored().count);
    CHECK(bluetooth_link_knows(&link, &BUDS));
}

static void a_remembered_device_updates_its_name_when_it_reconnects(void)
{
    fresh();
    save(true, &BUDS);
    start();
    HalBluetoothDevice renamed = BUDS;
    memcpy(renamed.name, "New name", sizeof "New name");
    connect_to(&renamed);
    step(START_MS + 100);
    BluetoothSaved saved = stored();
    CHECK_EQUAL(1, saved.count);
    CHECK(strcmp("New name", saved.devices[0].name) == 0);
    CHECK(bluetooth_link_knows(&link, &BUDS));
}

static void sleeping_an_enabled_module_is_idempotent_and_resume_wakes_it(void)
{
    fresh();
    start();
    bluetooth_link_sleep(&link);
    CHECK(!fake_hal_bluetooth_powered());
    bluetooth_link_set_enabled(&link, true, START_MS);
    bluetooth_link_sleep(&link);
    CHECK(!fake_hal_bluetooth_powered());
    CHECK(stored().enabled);
    CHECK(!bluetooth_link_searching(&link));
    bluetooth_link_sleep(&link);
    step(START_MS + BLUETOOTH_LINK_RETRY_MS);
    CHECK(!fake_hal_bluetooth_powered());
    bluetooth_link_resume(&link, &toast, START_MS + BLUETOOTH_LINK_RETRY_MS);
    CHECK(fake_hal_bluetooth_powered());
}

static void choosing_a_different_device_during_paired_confirmation_resets_the_old_one(void)
{
    fresh();
    BluetoothSaved two = {.enabled = true, .count = 2, .devices = {BUDS, SPEAKER}};
    bluetooth_store_save(&two);
    start();
    ready();
    step(START_MS + 100);
    fake_hal_bluetooth()->pairing = HAL_BLUETOOTH_PAIRED;
    step(START_MS + 200);
    bluetooth_link_choose(&link, 1, START_MS + 300);
    CHECK_EQUAL(1, fake_hal_bluetooth_disconnect_count());
    CHECK_EQUAL(BLUETOOTH_DEVICE_CONNECTING, bluetooth_link_device_state(&link, 1));
    fake_hal_bluetooth()->pairing = HAL_BLUETOOTH_PAIRING_NONE;
    ready();
    step(START_MS + 300 + BLUETOOTH_LINK_RESET_MS - 1);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    step(START_MS + 300 + BLUETOOTH_LINK_RESET_MS);
    CHECK_EQUAL(2, fake_hal_bluetooth_connect_count());
    CHECK(strcmp("Speaker", fake_hal_bluetooth_connect_target()->name) == 0);
}

static void a_seventh_device_evicts_only_the_least_recent_saved_device(void)
{
    fresh();
    BluetoothSaved full = {.enabled = true, .count = BLUETOOTH_STORE_DEVICES};
    for (uint32_t index = 0; index < BLUETOOTH_STORE_DEVICES; index++) {
        full.devices[index] = BUDS;
        full.devices[index].address[0] = (uint8_t)(20 + index);
    }
    bluetooth_store_save(&full);
    start();
    pair_with(&SPEAKER, START_MS + 50);
    step(START_MS + 100);
    BluetoothSaved saved = stored();
    CHECK_EQUAL(BLUETOOTH_STORE_DEVICES, saved.count);
    CHECK(strcmp("Speaker", saved.devices[0].name) == 0);
    for (uint32_t index = 1; index < BLUETOOTH_STORE_DEVICES; index++) {
        CHECK_EQUAL(full.devices[index - 1].address[0], saved.devices[index].address[0]);
    }
    CHECK(!bluetooth_link_knows(&link, &full.devices[BLUETOOTH_STORE_DEVICES - 1]));
    CHECK(bluetooth_link_knows(&link, &SPEAKER));
}

static void discovery_skips_unknown_devices_and_connects_the_known_match(void)
{
    fresh();
    save(true, &BUDS);
    start();
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_SCANNING;
    fake_hal_bluetooth()->devices[0] = SPEAKER;
    fake_hal_bluetooth()->devices[1] = BUDS;
    fake_hal_bluetooth()->device_count = 2;
    fake_hal_bluetooth()->found_now = 3;
    step(START_MS + 100);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    CHECK(strcmp("Buds", fake_hal_bluetooth_connect_target()->name) == 0);
}

static void a_newly_found_saved_device_can_connect_while_ready(void)
{
    fresh();
    save(true, &BUDS);
    start();
    ready();
    fake_hal_bluetooth()->devices[0] = BUDS;
    fake_hal_bluetooth()->device_count = 1;
    fake_hal_bluetooth()->found_now = 1;
    step(START_MS + 100);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    CHECK(strcmp("Buds", fake_hal_bluetooth_connect_target()->name) == 0);
}

static void forgetting_another_saved_device_keeps_the_chosen_target(void)
{
    fresh();
    BluetoothSaved two = {.enabled = true, .count = 2, .devices = {BUDS, SPEAKER}};
    bluetooth_store_save(&two);
    start();
    ready();
    bluetooth_link_choose(&link, 0, START_MS + 100);
    bluetooth_link_forget(&link, &player, 1, START_MS + 150);
    CHECK_EQUAL(0, fake_hal_bluetooth_disconnect_count());
    CHECK_EQUAL(1, stored().count);
    step(START_MS + 100);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    CHECK(strcmp("Buds", fake_hal_bluetooth_connect_target()->name) == 0);
}

static void forgetting_disconnects_and_clears_the_device(void)
{
    fresh();
    save(true, &BUDS);
    start();
    connect_to(&BUDS);
    step(START_MS + 100);
    bluetooth_link_forget(&link, &player, 0, START_MS + 150);
    CHECK_EQUAL(1, fake_hal_bluetooth_disconnect_count());
    CHECK_EQUAL(0, stored().count);
    CHECK(stored().enabled);
    CHECK(toast_is("Forgot Buds"));
    step(START_MS + 200);
    CHECK_EQUAL(1, fake_hal_bluetooth_disconnect_count());
    ready();
    step(START_MS + 300);
    CHECK_EQUAL(0, stored().count);
    CHECK(summary_is("On"));
    CHECK(toast_is("Forgot Buds"));
}

static void an_unknown_device_that_connects_on_its_own_is_refused(void)
{
    fresh();
    save(true, &BUDS);
    start();
    ready();
    step(START_MS + 100);
    int writes = fake_hal_write_count();
    connect_to(&SPEAKER);
    step(START_MS + 200);
    CHECK_EQUAL(1, fake_hal_bluetooth_disconnect_count());
    CHECK(!link.connected);
    CHECK(!toast_is("Connected to Speaker"));
    step(START_MS + 300);
    step(START_MS + 200 + BLUETOOTH_LINK_RETRY_MS);
    CHECK_EQUAL(1, fake_hal_bluetooth_disconnect_count());
    ready();
    step(START_MS + 300 + BLUETOOTH_LINK_RETRY_MS);
    connect_to(&SPEAKER);
    step(START_MS + 400 + BLUETOOTH_LINK_RETRY_MS);
    CHECK_EQUAL(2, fake_hal_bluetooth_disconnect_count());
    CHECK_EQUAL(writes, fake_hal_write_count());
    CHECK_EQUAL(1, stored().count);
    CHECK(!bluetooth_link_knows(&link, &SPEAKER));
    CHECK(summary_is("Connecting…") || summary_is("Not connected"));
}

static void a_forgotten_connected_device_that_comes_back_is_refused(void)
{
    fresh();
    save(true, &BUDS);
    start();
    connect_to(&BUDS);
    step(START_MS + 100);
    play();
    step(START_MS + 120);
    CHECK(link.streamed);
    bluetooth_link_forget(&link, &player, 0, START_MS + 150);
    CHECK(!link.connected);
    step(START_MS + 170);
    CHECK(!link.streamed);
    CHECK(!fake_hal_bluetooth()->streaming);
    ready();
    step(START_MS + 200);
    CHECK(toast_is("Forgot Buds"));
    connect_to(&BUDS);
    step(START_MS + 3000);
    CHECK_EQUAL(2, fake_hal_bluetooth_disconnect_count());
    CHECK(!link.connected);
    CHECK(!link.streamed);
    CHECK(toast_is("Forgot Buds"));
    CHECK_EQUAL(0, stored().count);
    ready();
    step(START_MS + 3100);
    pair_with(&BUDS, START_MS + 3200);
    step(START_MS + 3300);
    CHECK(link.connected);
    CHECK(toast_is("Connected to Buds"));
    CHECK_EQUAL(1, stored().count);
}

static void a_forgotten_idle_device_that_connects_on_its_own_is_refused(void)
{
    fresh();
    save(true, &BUDS);
    start();
    bluetooth_link_forget(&link, &player, 0, START_MS + 50);
    CHECK_EQUAL(0, fake_hal_bluetooth_disconnect_count());
    connect_to(&BUDS);
    step(START_MS + 100);
    CHECK_EQUAL(1, fake_hal_bluetooth_disconnect_count());
    CHECK(!link.connected);
    CHECK_EQUAL(0, stored().count);
}

static void a_device_named_no_name_is_told_apart_by_its_address(void)
{
    static const HalBluetoothDevice UNNAMED = {.address = {1, 2, 3, 4, 0xA4, 0x3B},
                                               .name = "NO NAME"};
    static const HalBluetoothDevice BLANK = {.address = {1, 2, 3, 4, 0x05, 0xC0}};
    static const HalBluetoothDevice NEARLY = {.address = {1, 2, 3, 4, 0x05, 0xC0},
                                              .name = "NO NAMES"};
    char text[BLUETOOTH_LINK_NAME_CAPACITY];
    CHECK(strcmp("A4:3B (unnamed)", bluetooth_link_name(&UNNAMED, text)) == 0);
    CHECK(strcmp("05:C0 (unnamed)", bluetooth_link_name(&BLANK, text)) == 0);
    CHECK(strcmp("NO NAMES", bluetooth_link_name(&NEARLY, text)) == 0);
    CHECK(bluetooth_link_name(&BUDS, text) == BUDS.name);
    fresh();
    save(true, &UNNAMED);
    start();
    connect_to(&UNNAMED);
    step(START_MS + 100);
    CHECK(toast_is("Connected to NO NAME"));
    CHECK(summary_is("A4:3B (unnamed)"));
    bluetooth_link_forget(&link, &player, 0, START_MS + 200);
    CHECK(toast_is("Forgot A4:3B (unnamed)"));
}

static void save_on_bluetooth(const HalBluetoothDevice *device)
{
    BluetoothSaved saved = {
        .enabled = true, .count = 1, .on_bluetooth = true, .devices = {*device}};
    bluetooth_store_save(&saved);
}

static void a_forgotten_device_cannot_reconnect_until_paired_again(void)
{
    fresh();
    save(true, &BUDS);
    start();
    ready();
    step(START_MS + 100);
    connect_to(&BUDS);
    step(START_MS + 200);
    bluetooth_link_forget(&link, &player, 0, START_MS + 250);
    step(START_MS + 300);
    CHECK_EQUAL(1, fake_hal_bluetooth_disconnect_count());
    ready();
    step(START_MS + 400);

    int writes = fake_hal_write_count();
    toast.visible = false;
    connect_to(&BUDS);
    step(START_MS + 500);
    step(START_MS + 600);
    CHECK_EQUAL(2, fake_hal_bluetooth_disconnect_count());
    CHECK(!link.connected);
    CHECK(!toast.visible);
    CHECK_EQUAL(writes, fake_hal_write_count());
    CHECK_EQUAL(0, stored().count);

    ready();
    step(START_MS + 700);
    bluetooth_link_pair(&link, &BUDS, START_MS + 800);
    connect_to(&BUDS);
    step(START_MS + 900);
    CHECK(link.connected);
    CHECK_EQUAL(1, stored().count);
}

static void a_connected_report_without_an_address_is_rejected(void)
{
    fresh();
    save(true, NULL);
    start();
    connect_to(&(HalBluetoothDevice){0});
    step(START_MS + 100);
    CHECK_EQUAL(1, fake_hal_bluetooth_disconnect_count());
    CHECK(!link.connected);
    CHECK_EQUAL(0, stored().count);
}

static void forgetting_streaming_headphones_pauses_playback(void)
{
    fresh();
    save(true, &BUDS);
    start();
    connect_to(&BUDS);
    step(START_MS + 100);
    play();
    step(START_MS + 200);
    CHECK(fake_hal_bluetooth()->streaming);

    bluetooth_link_forget(&link, &player, 0, START_MS + 250);
    step(START_MS + 300);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    CHECK(!fake_hal_bluetooth()->streaming);
}

static void forgetting_the_last_device_during_a_wait_ends_it(void)
{
    fresh();
    save_on_bluetooth(&BUDS);
    start();
    ready();
    play();
    step(START_MS + 100);
    CHECK(link.awaiting);

    bluetooth_link_forget(&link, &player, 0, START_MS + 150);
    CHECK(!link.awaiting);
    toast.visible = false;
    step(START_MS + 200);
    step(START_MS + 100 + BLUETOOTH_LINK_AWAIT_MS);
    CHECK(!link.awaiting);
    CHECK(!toast.visible);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
}

static void play_after_bluetooth_switched_itself_off_reconnects_and_then_plays(void)
{
    fresh();
    save_on_bluetooth(&BUDS);
    start();
    ready();
    uint32_t dozed_ms = START_MS + BLUETOOTH_LINK_IDLE_OFF_MS;
    step(dozed_ms);
    CHECK(!fake_hal_bluetooth_powered());
    int tries = fake_hal_bluetooth_connect_count();
    play();
    step(dozed_ms + 100);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    CHECK(fake_hal_bluetooth_powered());
    CHECK(toast_is("Connecting to Buds…"));
    ready();
    step(dozed_ms + 200);
    CHECK_EQUAL(tries + 1, fake_hal_bluetooth_connect_count());
    CHECK(strcmp("Buds", fake_hal_bluetooth_connect_target()->name) == 0);
    connect_to(&BUDS);
    step(dozed_ms + 3000);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
    CHECK(fake_hal_bluetooth()->streaming);
}

static void powering_off_for_usb_allows_waking_on_play_and_reconnect(void)
{
    fresh();
    save_on_bluetooth(&BUDS);
    start();
    connect_to(&BUDS);
    step(START_MS + 100);
    bluetooth_link_power_off(&link);
    CHECK(!fake_hal_bluetooth_powered());
    CHECK(link.dozing);
    CHECK(!link.connected);
    step(START_MS + 200);
    CHECK(!fake_hal_bluetooth_powered());
    play();
    step(START_MS + 300);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    CHECK(fake_hal_bluetooth_powered());
    CHECK(!link.dozing);
    connect_to(&BUDS);
    step(START_MS + 2000);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
    CHECK(fake_hal_bluetooth()->streaming);
    bluetooth_link_power_off(&link);
    CHECK(link.dozing);
    CHECK(!fake_hal_bluetooth_powered());
    CHECK(bluetooth_link_reconnect(&link, START_MS + 2500));
    CHECK(fake_hal_bluetooth_powered());
    CHECK(!link.dozing);
}

static void play_right_after_power_on_waits_for_the_last_headphones(void)
{
    fresh();
    save_on_bluetooth(&BUDS);
    start();
    play();
    step(START_MS + 100);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    CHECK(toast_is("Connecting to Buds…"));
    connect_to(&BUDS);
    step(START_MS + 2000);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
    CHECK(fake_hal_bluetooth()->streaming);
}

static void check_reconnecting_notice(const Theme *theme)
{
    Rect notice = toast_area(&toast, theme);
    NowPlayingFrame frame = board_now_playing_frame(theme, false, 0);
    CHECK_EQUAL(0, notice.y);
    CHECK(rect_is_empty(rect_intersection(notice, frame.progress)));
    if (theme_is_portrait(theme)) {
        CHECK(rect_is_empty(rect_intersection(notice, frame.column)));
    }
}

static void reconnecting_keeps_the_artist_and_progress_clear(void)
{
    fresh();
    HalBluetoothDevice buds = BUDS;
    strcpy(buds.name, "soundcore P40i");
    save_on_bluetooth(&buds);
    start();
    play();
    step(START_MS + 100);
    CHECK(toast_is("Connecting to soundcore P40i…"));
    Theme theme = BOARD_THEME;
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        default_theme_set_text_size(&theme, (TextSize)size);
        for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
            default_theme_set_orientation(&theme, (Orientation)orientation);
            check_reconnecting_notice(&theme);
        }
    }
    toast_update(&toast, START_MS + 100 + TOAST_DURATION_MS);
    step(START_MS + 100 + TOAST_DURATION_MS);
    CHECK(!toast.visible);
    CHECK(link.awaiting);
    toast_show(&toast, "Saved", START_MS + 200 + TOAST_DURATION_MS);
    CHECK(toast_area(&toast, &theme).y > theme.metrics.screen_height / 2);
}

static void headphones_that_stay_away_leave_the_player_paused(void)
{
    fresh();
    save_on_bluetooth(&BUDS);
    start();
    play();
    step(START_MS + 100);
    ready();
    step(START_MS + 100 + BLUETOOTH_LINK_AWAIT_MS - 1);
    CHECK(toast_is("Connecting to Buds…"));
    step(START_MS + 100 + BLUETOOTH_LINK_AWAIT_MS);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    CHECK(toast_is(BOARD_INPUT_HAS_WHEEL ? "Buds didn't connect · Center: retry"
                                         : "Buds didn't connect · Play: retry"));
    CHECK(link.dozing);
    CHECK(!fake_hal_bluetooth_powered());
    int attempts = fake_hal_bluetooth_connect_count();
    step(START_MS + 200 + BLUETOOTH_LINK_AWAIT_MS + BLUETOOTH_LINK_RETRY_MS);
    CHECK_EQUAL(attempts, fake_hal_bluetooth_connect_count());
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    CHECK(!fake_hal_bluetooth()->streaming);
}

static void play_during_the_wait_cancels_and_a_later_press_retries(void)
{
    fresh();
    save_on_bluetooth(&BUDS);
    start();
    play();
    step(START_MS + 100);
    player_toggle_pause(&player);
    step(START_MS + BLUETOOTH_LINK_AWAIT_MS - 100);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    CHECK(!link.awaiting);
    CHECK(!fake_hal_bluetooth_powered());
    CHECK(toast_is("Cancelled"));
    CHECK(stored().enabled);
    player_toggle_pause(&player);
    step(START_MS + BLUETOOTH_LINK_AWAIT_MS + 500);
    CHECK(link.awaiting);
    CHECK(fake_hal_bluetooth_powered());
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    connect_to(&BUDS);
    step(START_MS + BLUETOOTH_LINK_AWAIT_MS + 1500);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
    CHECK(fake_hal_bluetooth()->streaming);
}

static void changing_track_does_not_restart_the_connection_timeout(void)
{
    fresh();
    save_on_bluetooth(&BUDS);
    start();
    play();
    step(START_MS + 100);
    uint32_t first = player_token(&player);
    play_at(1);
    CHECK(player_token(&player) != first);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
    step(START_MS + BLUETOOTH_LINK_AWAIT_MS);
    CHECK(link.awaiting);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    step(START_MS + 100 + BLUETOOTH_LINK_AWAIT_MS);
    CHECK(!link.awaiting);
    CHECK(!fake_hal_bluetooth_powered());
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
}

static void one_press_cancels_after_skipping_while_waiting(void)
{
    fresh();
    save_on_bluetooth(&BUDS);
    start();
    play();
    step(START_MS + 100);
    uint16_t first = player.track;
    player_skip(&player, 1);
    step(START_MS + 1200);
    CHECK(player.track != first);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    CHECK(link.awaiting);
    player_toggle_pause(&player);
    step(START_MS + 2000);
    CHECK(!link.awaiting);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    CHECK(!fake_hal_bluetooth_powered());
    CHECK(toast_is("Cancelled"));
}

static void queued_skip_and_play_before_step_still_cancels_reconnect(void)
{
    fresh();
    save_on_bluetooth(&BUDS);
    start();
    play();
    step(START_MS + 100);
    uint16_t first = player.track;
    player_skip(&player, 1);
    CHECK(player.track != first);
    player_toggle_pause(&player);
    step(START_MS + 1200);
    CHECK(!link.awaiting);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    CHECK(!fake_hal_bluetooth_powered());
    CHECK(toast_is("Cancelled"));
}

static bool reversed_tracks(void *context, uint16_t first, uint16_t count, uint16_t *output)
{
    (void)context;
    for (uint16_t index = 0; index < count; index++) {
        output[index] = (uint16_t)(1u - (first + index));
    }
    return first + count <= 2;
}

static void adopting_a_new_order_while_waiting_does_not_cancel_reconnect(void)
{
    fresh();
    fake_hal_set_reserve_result(HAL_RESERVE_CREATED);
    save_on_bluetooth(&BUDS);
    start();
    play();
    step(START_MS + 100);
    CHECK(link.awaiting);
    TrackOrder order;
    CHECK_EQUAL(STORE_EMPTY, player_storage_order(&player.storage, &order, NULL));
    TrackOrderJob job = {0};
    CHECK(track_order_job_begin(&job, &order, (TrackOrderSource){reversed_tracks, NULL, 2},
                                (TrackOrderEdit){.operation = TRACK_ORDER_COPY}));
    while (track_order_job_step(&job) == STORE_WORKING) {
    }
    CHECK_EQUAL(STORE_DONE, job.write.result);
    CHECK(player_use_order(&player, &order, 0));
    player_toggle_pause(&player);
    step(START_MS + 1200);
    CHECK(link.awaiting);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    CHECK(fake_hal_bluetooth_powered());
    player_toggle_pause(&player);
    step(START_MS + 1400);
    CHECK(!link.awaiting);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    CHECK(!fake_hal_bluetooth_powered());
    CHECK(toast_is("Cancelled"));
}

static void timeout_does_not_interrupt_manual_bluetooth_browsing(void)
{
    fresh();
    save_on_bluetooth(&BUDS);
    start();
    play();
    step(START_MS + 100);
    bluetooth_link_browse(&link, true, START_MS + 200);
    step(START_MS + 100 + BLUETOOTH_LINK_AWAIT_MS);
    CHECK(!link.awaiting);
    CHECK(fake_hal_bluetooth_powered());
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    connect_to(&BUDS);
    step(START_MS + 200 + BLUETOOTH_LINK_AWAIT_MS);
    CHECK(link.connected);
    CHECK(!link.streamed);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
}

static void wired_headphones_play_at_once_instead_of_waiting(void)
{
    fresh();
    save_on_bluetooth(&BUDS);
    start();
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_SINGLE_ENDED);
    play();
    step(START_MS + 100);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
    CHECK(!toast.visible);
    CHECK(!stored().on_bluetooth);
}

static void plugging_in_while_waiting_plays_on_the_wired_headphones(void)
{
    fresh();
    save_on_bluetooth(&BUDS);
    start();
    play();
    step(START_MS + 100);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_BALANCED);
    step(START_MS + 200);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
    CHECK(!fake_hal_bluetooth()->streaming);
}

static void music_last_played_on_the_jack_starts_without_waiting(void)
{
    fresh();
    save(true, &BUDS);
    start();
    play();
    step(START_MS + 100);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
    CHECK(!toast.visible);
}

static void the_output_music_last_used_is_remembered(void)
{
    fresh();
    save(true, &BUDS);
    start();
    connect_to(&BUDS);
    play();
    step(START_MS + 100);
    CHECK(stored().on_bluetooth);
    player_toggle_pause(&player);
    step(START_MS + 200);
    CHECK(stored().on_bluetooth);
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_SINGLE_ENDED);
    player_toggle_pause(&player);
    step(START_MS + 300);
    CHECK(!stored().on_bluetooth);
    CHECK(stored().enabled);
    CHECK_EQUAL(1, stored().count);
}

static void headphones_disconnected_on_purpose_are_not_waited_for(void)
{
    fresh();
    save_on_bluetooth(&BUDS);
    start();
    connect_to(&BUDS);
    step(START_MS + 100);
    bluetooth_link_choose(&link, 0, START_MS + 200);
    ready();
    step(START_MS + 300);
    play();
    step(START_MS + 400);
    CHECK_EQUAL(PLAYER_PLAYING, player.state);
}

static void headphones_back_in_range_reconnect_without_playing(void)
{
    fresh();
    save(true, &BUDS);
    start();
    connect_to(&BUDS);
    play();
    step(START_MS + 100);
    ready();
    step(START_MS + 200);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    step(START_MS + 200 + BLUETOOTH_LINK_RETRY_MS);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    connect_to(&BUDS);
    step(START_MS + 300 + BLUETOOTH_LINK_RETRY_MS);
    CHECK(link.connected);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    CHECK(!link.streamed);
    CHECK(toast_is("Connected to Buds"));
    player_toggle_pause(&player);
    step(START_MS + 400 + BLUETOOTH_LINK_RETRY_MS);
    CHECK(fake_hal_bluetooth()->streaming);
}

static void a_wait_keeps_the_module_awake(void)
{
    fresh();
    save_on_bluetooth(&BUDS);
    start();
    ready();
    step(START_MS + BLUETOOTH_LINK_IDLE_OFF_MS - 100);
    play();
    step(START_MS + BLUETOOTH_LINK_IDLE_OFF_MS - 50);
    step(START_MS + BLUETOOTH_LINK_IDLE_OFF_MS + 100);
    CHECK(fake_hal_bluetooth_powered());
}

static void a_short_or_out_of_range_store_loads_nothing(void)
{
    fresh();
    uint8_t record[3 + 1 + 1 + 6 * 38 + 1] = {'B', 'T', 1, 1,   1,   1,   2,  3,
                                              4,   5,   6, 'B', 'u', 'd', 's'};
    fake_hal_add_file(BLUETOOTH_STORE_PATH, record, sizeof record - 1);
    CHECK_EQUAL(0, stored().count);
    static const uint8_t FIELDS[][2] = {{3, 2}, {4, 7}, {sizeof record - 1, 2}};
    for (uint32_t at = 0; at < sizeof FIELDS / sizeof FIELDS[0]; at++) {
        fresh();
        fake_hal_add_file(BLUETOOTH_STORE_PATH, record, sizeof record);
        CHECK_EQUAL(1, stored().count);
        uint8_t kept = record[FIELDS[at][0]];
        record[FIELDS[at][0]] = FIELDS[at][1];
        CHECK_EQUAL(0, stored().count);
        record[FIELDS[at][0]] = kept;
    }
}

static void device_state_classifies_each_transient_condition(void)
{
    fresh();
    link = (BluetoothLink){.saved = {.enabled = false, .count = 1, .devices = {BUDS}}};
    CHECK_EQUAL(BLUETOOTH_DEVICE_IDLE, bluetooth_link_device_state(&link, 0));
    link.saved.enabled = true;
    link.dozing = true;
    CHECK_EQUAL(BLUETOOTH_DEVICE_IDLE, bluetooth_link_device_state(&link, 0));
    link.dozing = false;
    link.connected = true;
    link.linked = BUDS;
    link.streamed = false;
    CHECK_EQUAL(BLUETOOTH_DEVICE_CONNECTED, bluetooth_link_device_state(&link, 0));
    link.streamed = true;
    CHECK_EQUAL(BLUETOOTH_DEVICE_PLAYING, bluetooth_link_device_state(&link, 0));
    link.connected = false;
    link.streamed = false;
    link.target = BUDS;
    link.attempting = true;
    CHECK_EQUAL(BLUETOOTH_DEVICE_CONNECTING, bluetooth_link_device_state(&link, 0));
    link.attempting = false;
    link.paired_seen = true;
    CHECK_EQUAL(BLUETOOTH_DEVICE_CONNECTING, bluetooth_link_device_state(&link, 0));
    link.paired_seen = false;
    link.has_target = true;
    CHECK_EQUAL(BLUETOOTH_DEVICE_CONNECTING, bluetooth_link_device_state(&link, 0));
    link.has_target = false;
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_STARTING;
    CHECK_EQUAL(BLUETOOTH_DEVICE_CONNECTING, bluetooth_link_device_state(&link, 0));
    link.held = true;
    CHECK_EQUAL(BLUETOOTH_DEVICE_IDLE, bluetooth_link_device_state(&link, 0));
    link.held = false;
    link.search_now = true;
    CHECK_EQUAL(BLUETOOTH_DEVICE_IDLE, bluetooth_link_device_state(&link, 0));
}

int main(void)
{
    const TestCase cases[] = {
        TEST_CASE(starts_off_when_never_turned_on),
        TEST_CASE(turning_on_powers_the_module_and_is_remembered),
        TEST_CASE(turning_off_powers_the_module_down),
        TEST_CASE(power_on_reconnects_the_saved_device),
        TEST_CASE(a_failed_reconnect_is_retried_later),
        TEST_CASE(a_paired_reply_is_waited_for_without_searching),
        TEST_CASE(a_stalled_pairing_is_reset_and_tried_again),
        TEST_CASE(nothing_is_retried_while_connecting),
        TEST_CASE(resuming_keeps_a_live_connection),
        TEST_CASE(resuming_wakes_a_module_that_is_off),
        TEST_CASE(a_search_and_a_reconnect_take_turns),
        TEST_CASE(the_first_search_after_power_on_needs_no_restart),
        TEST_CASE(pair_new_device_after_a_connect_attempt_restarts_the_module),
        TEST_CASE(a_device_chosen_during_a_restart_connects_once_the_module_is_ready),
        TEST_CASE(leaving_the_screen_during_a_restart_drops_the_search),
        TEST_CASE(turning_bluetooth_off_during_a_restart_keeps_it_off),
        TEST_CASE(powering_off_for_usb_cancels_a_pending_scan_restart),
        TEST_CASE(powering_off_for_usb_allows_waking_on_play_and_reconnect),
        TEST_CASE(connecting_saves_the_device_and_says_so),
        TEST_CASE(playing_with_nothing_plugged_in_streams),
        TEST_CASE(a_failed_stream_start_cannot_leave_the_track_running_silently),
        TEST_CASE(a_failed_stream_start_pauses_even_when_wired_fallback_is_plugged_in),
        TEST_CASE(headphones_take_the_sound_back),
        TEST_CASE(the_buds_wait_for_the_next_play_after_headphones),
        TEST_CASE(bluetooth_preference_routes_and_falls_back_without_pausing),
        TEST_CASE(a_v1_bluetooth_record_without_preference_keeps_wired_priority),
        TEST_CASE(the_buds_pause_and_resume_playback),
        TEST_CASE(the_buds_resume_a_pause_that_went_to_standby_at_its_place),
        TEST_CASE(the_buds_resume_a_player_pause_from_standby),
        TEST_CASE(reports_right_after_the_stream_starts_are_ignored),
        TEST_CASE(a_pause_report_right_after_play_is_ignored),
        TEST_CASE(a_pause_from_the_buds_says_so),
        TEST_CASE(a_settled_play_report_resumes_what_the_player_paused),
        TEST_CASE(the_buds_skip_tracks),
        TEST_CASE(presses_from_before_the_connection_are_ignored),
        TEST_CASE(losing_the_buds_pauses_playback),
        TEST_CASE(an_unused_module_switches_itself_off),
        TEST_CASE(browsing_leaves_a_dozing_module_off_until_asked),
        TEST_CASE(browsing_searches_for_devices),
        TEST_CASE(pairing_connects_the_chosen_device),
        TEST_CASE(a_search_that_finds_remembered_headphones_connects_them),
        TEST_CASE(an_old_search_result_does_not_interrupt_a_new_search),
        TEST_CASE(after_pair_new_device_remembered_headphones_only_show_as_nearby),
        TEST_CASE(devices_are_remembered_most_recent_first),
        TEST_CASE(choosing_the_connected_device_disconnects_and_stays_off),
        TEST_CASE(an_incoming_link_cannot_undo_a_manual_disconnect),
        TEST_CASE(choosing_another_device_switches_to_it),
        TEST_CASE(searching_disconnects_and_scans_without_reconnecting),
        TEST_CASE(a_manual_search_does_not_restart_the_radio_when_the_scan_finishes),
        TEST_CASE(a_reconnect_takes_priority_over_an_ongoing_scan),
        TEST_CASE(a_store_of_another_version_loads_nothing),
        TEST_CASE(forgetting_disconnects_and_clears_the_device),
        TEST_CASE(a_forgotten_device_cannot_reconnect_until_paired_again),
        TEST_CASE(a_connected_report_without_an_address_is_rejected),
        TEST_CASE(forgetting_streaming_headphones_pauses_playback),
        TEST_CASE(forgetting_the_last_device_during_a_wait_ends_it),
        TEST_CASE(an_unknown_device_that_connects_on_its_own_is_refused),
        TEST_CASE(a_forgotten_connected_device_that_comes_back_is_refused),
        TEST_CASE(a_forgotten_idle_device_that_connects_on_its_own_is_refused),
        TEST_CASE(a_device_named_no_name_is_told_apart_by_its_address),
        TEST_CASE(sleeping_an_enabled_module_is_idempotent_and_resume_wakes_it),
        TEST_CASE(choosing_a_different_device_during_paired_confirmation_resets_the_old_one),
        TEST_CASE(a_seventh_device_evicts_only_the_least_recent_saved_device),
        TEST_CASE(discovery_skips_unknown_devices_and_connects_the_known_match),
        TEST_CASE(a_newly_found_saved_device_can_connect_while_ready),
        TEST_CASE(forgetting_another_saved_device_keeps_the_chosen_target),
        TEST_CASE(invalid_saved_device_indices_leave_the_connection_and_store_alone),
        TEST_CASE(forgetting_a_pending_connection_cancels_it_without_retrying),
        TEST_CASE(forgetting_an_unconnected_device_keeps_the_other_connection),
        TEST_CASE(a_remembered_device_updates_its_name_when_it_reconnects),
        TEST_CASE(forgetting_the_first_device_preserves_and_retries_the_next_one),
        TEST_CASE(connecting_without_a_toast_still_remembers_the_device),
        TEST_CASE(play_after_bluetooth_switched_itself_off_reconnects_and_then_plays),
        TEST_CASE(play_right_after_power_on_waits_for_the_last_headphones),
        TEST_CASE(reconnecting_keeps_the_artist_and_progress_clear),
        TEST_CASE(headphones_that_stay_away_leave_the_player_paused),
        TEST_CASE(play_during_the_wait_cancels_and_a_later_press_retries),
        TEST_CASE(changing_track_does_not_restart_the_connection_timeout),
        TEST_CASE(one_press_cancels_after_skipping_while_waiting),
        TEST_CASE(queued_skip_and_play_before_step_still_cancels_reconnect),
        TEST_CASE(adopting_a_new_order_while_waiting_does_not_cancel_reconnect),
        TEST_CASE(timeout_does_not_interrupt_manual_bluetooth_browsing),
        TEST_CASE(wired_headphones_play_at_once_instead_of_waiting),
        TEST_CASE(plugging_in_while_waiting_plays_on_the_wired_headphones),
        TEST_CASE(music_last_played_on_the_jack_starts_without_waiting),
        TEST_CASE(the_output_music_last_used_is_remembered),
        TEST_CASE(headphones_disconnected_on_purpose_are_not_waited_for),
        TEST_CASE(headphones_back_in_range_reconnect_without_playing),
        TEST_CASE(a_wait_keeps_the_module_awake),
        TEST_CASE(a_short_or_out_of_range_store_loads_nothing),
        TEST_CASE(device_state_classifies_each_transient_condition),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
