#include <stdio.h>
#include <string.h>

#include "app/app.h"
#include "app/debug_loop.h"
#include "app/extension.h"
#include "app_internal.h"
#include "app_screens.h"
#include "app_state.h"
#include "battery_model.h"
#include "board_layout.h"
#include "button_settings.h"
#include "card_files.h"
#include "check.h"
#include "core/frame_pacer.h"
#include "core/hash.h"
#include "core/headphone_audio.h"
#include "core/key_script.h"
#include "core/key_tracker.h"
#include "core/wheel_turn.h"
#include "cover_tint.h"
#include "default_theme.h"
#include "device/key_ladder.h"
#include "discovery_screen.h"
#include "equalizer_presets.h"
#include "extra_font.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "frame_overlay.h"
#include "gfx/canvas.h"
#include "gfx/text.h"
#include "hal/audio.h"
#include "hal/display.h"
#include "hal/storage.h"
#include "hal/system.h"
#include "headphone_store.h"
#include "home_art.h"
#include "library/cover_build.h"
#include "library/covers.h"
#include "library/playlist_reader.h"
#include "library_rescan.h"
#include "library_store.h"
#include "missing_fonts.h"
#include "music_check.h"
#include "music_menu.h"
#include "music_record.h"
#include "path_file.h"
#include "playback/listening_log.h"
#include "playback/listening_track.h"
#include "playback/spoken.h"
#include "plug_modes.h"
#include "scan_guard.h"
#include "screen_modules.h"
#include "screen_snapshot.h"
#include "screens/charge_screen.h"
#include "screens/meter_now_playing.h"
#include "screens/now_playing_screen.h"
#include "screens/wire_boot.h"
#include "settings/equalizer_slots.h"
#include "settings/headphone_profile.h"
#include "settings/settings.h"
#include "settings_store.h"
#include "spoken_library.h"
#include "text_spy.h"
#include "theme_runtime.h"
#include "ui/brand_mark.h"
#include "ui/header.h"
#include "ui/list_view.h"
#include "ui/slide.h"
#include "ui/status_bar.h"
#include "ui/toast.h"
#include "ui/wire_motion.h"
#include "wheel_tap.h"

enum {
    PLAYING_POSITION_MS = 60000,
    START_MS = 1000,
    KEY_HOLD_MS = 30,
    FULL_FRAME_PIXELS = HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT,
    SETTINGS_ABOUT_INDEX = 8,
    SETTINGS_GROUP_ROWS = 16,
    SETTINGS_CLOCK_FORMAT_INDEX = 2 * SETTINGS_GROUP_ROWS + 7,
    SETTINGS_DATE_TIME_INDEX = 2 * SETTINGS_GROUP_ROWS + 6,
    SETTINGS_POWER_ON_INDEX = 4 * SETTINGS_GROUP_ROWS + 2,
    SETTINGS_LIBRARY_GROUP = 7,
    LIBRARY_GENRE_ROW = SETTINGS_GENRE_VIEW_ITEM - SETTINGS_LIBRARY_FIRST,
    LIBRARY_FOLDER_ROW = SETTINGS_FOLDER_VIEW_ITEM - SETTINGS_LIBRARY_FIRST,
    LIBRARY_SCAN_ROW = SETTINGS_AUTO_SCAN_ITEM - SETTINGS_LIBRARY_FIRST,
    SETTINGS_VOLUME_STEPS_INDEX = 6,
    SETTINGS_SHUFFLE_INDEX = 16,
    DIAGNOSTICS_FRAME_TIME_INDEX = 0,
    DIAGNOSTICS_PLAYER_INDEX = 1,
    DIAGNOSTICS_FIRMWARE_INDEX = 2,
    POP_GENRE_INDEX = 2,
    BJORK_POSITION = 3,
    HOME_SETTINGS_INDEX = 6,
    HOME_NOW_PLAYING_INDEX = 0,
    HOME_UP_NEXT_INDEX = 3,
    LISTENING_EXPORT_INDEX = 4,
    HOME_RECAP_INDEX = 2,
    HOME_RECAP_PLAYING_INDEX = 4,
    SETTINGS_REPEAT_INDEX = 17,
    SETTINGS_SLEEP_INDEX = 18,
    SETTINGS_TRANSITIONS_INDEX = 19,
    SETTINGS_TIMEOUT_INDEX = 33,
    SETTINGS_BRIGHTNESS_INDEX = 32,
    SETTINGS_COLOR_INDEX = 35,
    SETTINGS_TEXT_SIZE_INDEX = 35,
    SETTINGS_ORIENTATION_INDEX = 36,
    SETTINGS_GAIN_INDEX = 4,
    SETTINGS_DAC_FILTER_INDEX = 11,
    SETTINGS_EQUALIZER_INDEX = 0,
    SETTINGS_CUSTOM_EQ_INDEX = 1,
    SETTINGS_REPLAY_GAIN_INDEX = 8,
    SETTINGS_CLIPPING_INDEX = 9,
    SETTINGS_START_INDEX = 43,
    BUTTON_ROWS_SKIPPED = BUTTON_ROW_FIRST + 1,
#if !BOARD_INPUT_HAS_WHEEL
    SETTINGS_HOLD_BACK_INDEX = SETTINGS_GROUP_BUTTONS * SETTINGS_GROUP_ROWS + BUTTON_ROW_HOLD_BACK -
        BUTTON_ROWS_SKIPPED,
#endif
    SETTINGS_BUTTON_HINTS_INDEX = SETTINGS_GROUP_BUTTONS * SETTINGS_GROUP_ROWS + BUTTON_ROW_HINTS -
        BUTTON_ROWS_SKIPPED,
    SETTINGS_SCREEN_TRANSITION_INDEX = 44,
    SETTINGS_EVERSCROLL_INDEX = 45,
    SETTINGS_RESCAN_INDEX = 112,
    SETTINGS_BUILD_COVERS_INDEX = 114,
    SETTINGS_USB_MODE_INDEX = 82,
    SETTINGS_THEME_INDEX = 34,
    SETTINGS_STATUS_BAR_INDEX = 40,
    STATUS_BAR_BATTERY_PERCENT_INDEX = 4,
    STATUS_BAR_CLOCK_INDEX = 6,
    SETTINGS_USB_ANSWER_INDEX = 83,
    MEDIUM_GAIN_STEPS = HAL_AUDIO_MEDIUM_ABOVE_LOW_DB,
    HIGH_GAIN_STEPS = HAL_AUDIO_HIGH_ABOVE_LOW_DB,
    MUSIC_LEVEL = 30,
    DAC_LEVEL = 35,
    USB_PROMPT_MS = 15000,
    CHARGE_LIT_MS = 5000,
    SETTLE_STEPS = 30,
    RED_COVER = 0xF800,
    BLUE_COVER = 0x001F,
    DEFAULT_TIMEOUT_MS = 30000,
    SHORT_TIMEOUT_MS = 10000,
    IDLE_MS = 20000,
    DIAGNOSTICS_CPU_CLOCK_INDEX = 3,
    DIAGNOSTICS_WATCHDOG_TEST_INDEX = 9 + BOARD_AUDIO_HAS_BALANCED,
    DIAGNOSTICS_STALL_TEST_INDEX = 6,
    DIAGNOSTICS_POWER_TAPS_INDEX = 7,
    DIAGNOSTICS_PROFILER_INDEX = DIAGNOSTICS_ITEM_COUNT - 2,
    DIAGNOSTICS_KEYS_INDEX = DIAGNOSTICS_ITEM_COUNT - 1,
    DEBUG_FOLLOW_MS = 100,
    SCRIPT_STEP_MS = 8,
    CHARGE_DARK_MS = 6000,
    SCRIPT_KEY_MS = KEY_SCRIPT_TAP_MS + KEY_SCRIPT_GAP_MS + 4 * SCRIPT_STEP_MS,
    FIFTEEN_MINUTES_MS = 15 * 60 * 1000,
    GOODBYE_MS = 1000,
    SPLASH_FADE_MS = 300,
    SPLASH_MS = 500,
    HALF_BATTERY = 50
};

static const char HELLS_BELLS_PATH[] = "/AC DC/Back In Black/1-01 - Hells Bells.flac";
static const char CUE_AUDIO_PATH[] = "/Cue Artist/Cue Album/Cue Album.flac";
static const char SHOOT_TO_THRILL_PATH[] = "/AC DC/Back In Black/1-02 - Shoot to Thrill.flac";
static const char SHOOTS_PATH[] = "/acloudyskye/This Won't Be The Last Time/01 - Shoots.flac";

static uint32_t now_ms;

static const DebugScriptRun *run_script(const char *text, uint32_t duration_ms);
static bool nothing_drawn_cut_off(void);

static const Theme *expected_theme(void)
{
    static Theme theme;
    SettingsStore store;
    settings_store_load(&store);
    theme = BOARD_THEME;
    default_theme_set_appearance(&theme, store.settings.appearance);
    default_theme_set_accent(&theme, store.settings.accent);
    default_theme_set_text_size(&theme, store.settings.text_size);
    default_theme_set_orientation(&theme, store.settings.orientation);
    return &theme;
}

static Settings landscape_settings(void)
{
    Settings settings = settings_defaults();
    settings_set_now_playing_style(&settings, NOW_PLAYING_COVER);
    settings.orientation = ORIENTATION_LANDSCAPE;
    return settings;
}

static bool factory_settings;

static void start_with_covers_in_landscape(void)
{
    if (factory_settings) {
        return;
    }
    uint32_t size = 0;
    if (fake_hal_internal_file_bytes(SETTINGS_STORE_PATH, &size) == NULL) {
        Settings settings = landscape_settings();
        uint8_t bytes[SETTINGS_FILE_SIZE];
        settings_encode(&settings, bytes);
        CHECK(hal_internal_file_write(SETTINGS_STORE_PATH, bytes, sizeof bytes));
    }
}

static void prefill_player_files(void)
{
    start_with_covers_in_landscape();
    use_plain_buttons();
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
    hal_internal_file_reserve(HEADPHONE_STORE_PATH, HEADPHONE_FILE_BYTES);
}

static void start_app(void)
{
    fake_hal_reset();
    prefill_player_files();
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
}

static void start_app_with_database(const uint8_t *bytes, uint32_t size)
{
    uint32_t covers_size = 0;
    const uint8_t *covers = fixture_covers_bytes(&covers_size);
    fake_hal_reset();
    app_reset_for_test();
    fake_hal_add_file("/" FIRMWARE_DATA_DIRECTORY "/library.db", bytes, size);
    fake_hal_add_file("/" FIRMWARE_DATA_DIRECTORY "/covers.bin", covers, covers_size);
    fake_hal_add_file("/" FIRMWARE_DATA_DIRECTORY "/build.tmp", NULL, 16 * 1024 * 1024);
    prefill_player_files();
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
}

static void start_app_with_library(void)
{
    uint32_t size = 0;
    const uint8_t *bytes = fixture_bytes(&size);
    start_app_with_database(bytes, size);
}

static void start_app_with_factory_settings(void)
{
    factory_settings = true;
    start_app_with_library();
    factory_settings = false;
}

static void start_app_with_cue_library(void)
{
    static FixtureLibrary cue;
    fixture_cue_library_open(&cue);
    start_app_with_database(cue.bytes, cue.size);
}

static void step(void)
{
    fake_hal_set_milliseconds(now_ms);
    app_step();
}

static void move(int direction, int times);
static bool title_is(const char *expected);

static void tap(Key key)
{
#if BOARD_INPUT_HAS_WHEEL
    if (key <= KEY_VOLUME_DOWN && fake_hal_display_on() && !title_is("Now Playing") &&
        !title_is("Keys")) {
        bool swapped = fake_hal_display_rotation() == HAL_DISPLAY_PORTRAIT;
        move((key == KEY_VOLUME_UP) != swapped ? 1 : -1, 1);
        return;
    }
#endif
    bool turning_off = key == KEY_POWER && app_power_state.display_on;
    fake_hal_queue_transition(key, true, now_ms);
    fake_hal_queue_transition(key, false, now_ms + KEY_HOLD_MS);
    now_ms += KEY_HOLD_MS + 10;
    step();
    if (turning_off) {
        now_ms += 300;
        step();
    }
}

static void hold_for(Key key, uint32_t duration_ms)
{
    fake_hal_queue_transition(key, true, now_ms);
    now_ms += duration_ms;
    step();
    fake_hal_queue_transition(key, false, now_ms);
    now_ms += 10;
    step();
}

static void hold(Key key)
{
    hold_for(key, 1000);
}

static void hold_power(void)
{
    hold_for(KEY_POWER, 2000);
}

static void hold_back(void)
{
    hold(KEY_BACK);
}

static void wait_ms(uint32_t duration_ms)
{
    now_ms += duration_ms;
    step();
}

static void settle_motion(void)
{
    for (int frame = 0; frame < 2 * FRAME_PACER_FAST_FRAMES; frame++) {
        wait_ms(FRAME_PACER_IDLE_MS);
    }
}

static void restart_app(void)
{
    now_ms += 10;
    fake_hal_set_milliseconds(now_ms);
    app_start();
}

static void turn(int direction)
{
#if BOARD_INPUT_HAS_WHEEL
    fake_hal_queue_wheel((int8_t)direction, 150, now_ms);
    now_ms += 150;
    step();
#else
    tap(direction > 0 ? KEY_VOLUME_UP : KEY_VOLUME_DOWN);
#endif
}

static void move(int direction, int times)
{
    for (int count = 0; count < times; count++) {
        turn(direction);
#if BOARD_INPUT_HAS_WHEEL
        if (app_theme()->back_selected) {
            turn(direction);
        }
#endif
    }
}

static void move_down(int times)
{
    move(1, times);
}

static void move_up(int times)
{
    move(-1, times);
}

static bool title_is(const char *expected)
{
    return strcmp(expected, app_screen_title()) == 0;
}

static bool overlay_visible(void)
{
    Rect area = frame_overlay_area(app_theme());
    return fake_hal_pixel(area.x, area.y) == frame_overlay_background();
}

static void audio_gets_a_turn_after_every_strip(void)
{
    start_app();
    int before = fake_hal_audio_service_count();
    step();
    CHECK(fake_hal_audio_service_count() - before >= HAL_DISPLAY_HEIGHT / BOARD_STRIP_HEIGHT + 1);
}

static void bluetooth_gets_a_turn_after_every_strip(void)
{
    start_app();
    int before = fake_hal_bluetooth_service_count();
    step();
    CHECK(fake_hal_bluetooth_service_count() - before >=
          HAL_DISPLAY_HEIGHT / BOARD_STRIP_HEIGHT + 1);
}

static void a_step_writes_one_full_frame_and_presents_it(void)
{
    start_app();
    step();
    CHECK_EQUAL(FULL_FRAME_PIXELS, fake_hal_pixels_written());
    CHECK_EQUAL(1, fake_hal_present_count());
}

static void steps_closer_than_the_frame_interval_draw_once(void)
{
    start_app();
    step();
    int presents = fake_hal_present_count();
    step();
    CHECK_EQUAL(presents, fake_hal_present_count());
    wait_ms(FRAME_PACER_ACTIVE_MS);
    CHECK_EQUAL(presents + 1, fake_hal_present_count());
}

static int presents_once_the_screen_rests(void)
{
    for (int frame = 0; frame < 300; frame++) {
        wait_ms(FRAME_PACER_ACTIVE_MS);
    }
    return fake_hal_present_count();
}

static void a_screen_that_stopped_changing_rests_until_a_key_arrives(void)
{
    start_app();
    int presents = presents_once_the_screen_rests();
    for (int second = 0; second < 3; second++) {
        wait_ms(FRAME_PACER_REST_MS);
    }
    CHECK_EQUAL(presents, fake_hal_present_count());
    fake_hal_queue_transition(KEY_VOLUME_UP, true, now_ms);
    wait_ms(FRAME_PACER_ACTIVE_MS);
    CHECK_EQUAL(presents + 1, fake_hal_present_count());
}

static void a_resting_screen_asks_for_slow_passes_and_input_brings_fast_ones_back(void)
{
    start_app();
    presents_once_the_screen_rests();
    CHECK_EQUAL(4, (int)app_pass_interval_ms());
    fake_hal_queue_transition(KEY_VOLUME_UP, true, now_ms);
    wait_ms(1);
    CHECK_EQUAL(1, (int)app_pass_interval_ms());
}

static void a_resting_screen_is_redrawn_soon_after_what_it_shows_changes(void)
{
    start_app();
    int presents = presents_once_the_screen_rests();
    fake_hal_set_battery(
        (HalBattery){.known = true, .percent = 41, .usb_power = true, .charging = true});
    wait_ms(FRAME_PACER_IDLE_MS);
    CHECK_EQUAL(presents + 1, fake_hal_present_count());
}

static void the_home_menu_is_the_root(void)
{
    start_app();
    step();
    CHECK(title_is("Home"));
    CHECK_EQUAL(1, app_screen_depth());
}

static void selecting_music_opens_the_music_menu(void)
{
    start_app();
    tap(KEY_PLAY);
    CHECK(title_is("Music"));
    CHECK_EQUAL(2, app_screen_depth());
}

static void back_returns_to_the_previous_screen(void)
{
    start_app();
    tap(KEY_PLAY);
    tap(KEY_BACK);
    CHECK(title_is("Home"));
}

static void repeated_play_on_a_listening_leaf_keeps_one_back_to_its_menu(void)
{
    start_app();
    move_down(2);
    tap(KEY_PLAY);
    CHECK(title_is("Recap"));
    int depth = app_screen_depth();
    for (int row = 1; row < 5; row++) {
        move_down(row);
        tap(KEY_PLAY);
        for (int press = 0; press < 4; press++) {
            tap(KEY_PLAY);
            wait_ms(200);
        }
        CHECK_EQUAL(depth, app_screen_depth());
        tap(KEY_BACK);
        CHECK(title_is("Recap"));
        CHECK_EQUAL(depth, app_screen_depth());
        move_up(row);
    }
    tap(KEY_BACK);
    CHECK(title_is("Home"));
}

static void a_storage_session_mid_slide_ends_the_slide_before_the_restart_draws(void)
{
    start_app();
    move_down(2);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Recap"));
    move_up(1);
    tap(KEY_PLAY);
    CHECK(title_is("Moments"));
    fake_hal_set_usb_cable(true);
    app_release_audio();
    fake_hal_load_usb_overlay();
    app_set_usb_renderer(NULL);
    app_leave_storage();
    app_start_after_storage();
    app_resume_after_usb();
    for (int pass = 0; pass < 8; pass++) {
        wait_ms(20);
    }
    CHECK(title_is("Home"));
}

static void exporting_without_plays_settles_at_once_and_keeps_one_back(void)
{
    start_app();
    move_down(2);
    tap(KEY_PLAY);
    int depth = app_screen_depth();
    move_down(LISTENING_EXPORT_INDEX);
    tap(KEY_PLAY);
    CHECK(title_is("Export plays"));
    int reserves = fake_hal_reserve_count();
    for (int press = 0; press < 3; press++) {
        tap(KEY_PLAY);
        wait_ms(FRAME_PACER_ACTIVE_MS);
        CHECK(title_is("Export plays"));
        CHECK_EQUAL(depth, app_screen_depth());
    }
    HalFile file;
    CHECK(!hal_file_open(&file, "/.scrobbler.log"));
    CHECK_EQUAL(reserves, fake_hal_reserve_count());
    CHECK_EQUAL(depth, app_screen_depth());
    tap(KEY_BACK);
    CHECK(title_is("Recap"));
    CHECK_EQUAL(depth, app_screen_depth());
    tap(KEY_BACK);
    CHECK(title_is("Home"));
}

static void a_long_back_returns_home_from_deep_screens(void)
{
    start_app();
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    CHECK_EQUAL(3, app_screen_depth());
    hold_back();
    CHECK_EQUAL(1, app_screen_depth());
}

static void the_frame_overlay_is_off_until_enabled_in_diagnostics(void)
{
    start_app();
    step();
    CHECK(!overlay_visible());
    move_down(HOME_SETTINGS_INDEX + (app_player_status().has_track ? 2 : 0));
    tap(KEY_PLAY);
    move_down(SETTINGS_ABOUT_INDEX);
    tap(KEY_PLAY);
    CHECK(title_is("About"));
    move_down(DIAGNOSTICS_FRAME_TIME_INDEX);
    tap(KEY_PLAY);
    CHECK(overlay_visible());
}

static void the_frame_overlay_splits_the_frame_time(void)
{
    char text[FRAME_OVERLAY_TEXT_CAPACITY];
    FrameBreakdown breakdown = {
        .total_us = 190400, .update_us = 12000, .draw_us = 119600, .send_us = 58200};
    frame_overlay_format(breakdown, text, sizeof text);
    CHECK(strcmp("190 u12 d120 s58", text) == 0);
}

static void the_frame_overlay_stays_inside_the_portrait_panel(void)
{
    static Color pixels[HAL_DISPLAY_SHORT_SIDE * HAL_DISPLAY_LONG_SIDE];
    Theme theme = BOARD_THEME;
    default_theme_set_orientation(&theme, ORIENTATION_PORTRAIT);
    Rect area = frame_overlay_area(&theme);
    CHECK(area.x > 0 && area.y > 0 && area.width > 0 && area.height > 0);
    CHECK(area.x + area.width < HAL_DISPLAY_SHORT_SIDE);
    CHECK(area.y + area.height < HAL_DISPLAY_LONG_SIDE);
    Canvas canvas =
        canvas_make(pixels, (Rect){0, 0, HAL_DISPLAY_SHORT_SIDE, HAL_DISPLAY_LONG_SIDE});
    canvas_fill_rect(&canvas, canvas.bounds, theme.colors.background);
    text_spy_reset();
    frame_overlay_draw(&canvas, &theme, (FrameBreakdown){0}, &(HalAudioStats){0});
    CHECK_EQUAL(frame_overlay_background(), canvas_pixel_at(&canvas, area.x, area.y));
    CHECK_EQUAL(theme.colors.background, canvas_pixel_at(&canvas, area.x - 1, area.y));
    CHECK(nothing_drawn_cut_off());
    screen_snapshot_write(&canvas, "frame-overlay-portrait", 0);
}

static void the_frame_overlay_splits_the_drawing(void)
{
    char text[FRAME_OVERLAY_TEXT_CAPACITY];
    uint32_t parts[DRAW_PART_COUNT] = {[DRAW_PART_COVERS] = 9400, [DRAW_PART_REFLECTIONS] = 3100,
                                       [DRAW_PART_TEXT] = 2000,   [DRAW_PART_BACKDROP] = 600,
                                       [DRAW_PART_HASH] = 1500,   [DRAW_PART_AUDIO] = 0};
    frame_overlay_format_parts(parts, text, sizeof text);
    CHECK(strcmp("c9 r3 t2 b1 h2 a0", text) == 0);
}

static void the_frame_overlay_shows_the_audio_numbers(void)
{
    char text[FRAME_OVERLAY_TEXT_CAPACITY];
    HalAudioStats stats = {.buffered_ms = 340,
                           .underruns = 2,
                           .output_underruns = 7,
                           .decode_total_us = 100000,
                           .busy_us = 640000,
                           .elapsed_us = 1000000};
    frame_overlay_format_audio(&stats, text, sizeof text);
    CHECK(strcmp("b340 x2 o7 L64%", text) == 0);
}

static void the_frame_overlay_shows_average_and_longest_block_times(void)
{
    char text[FRAME_OVERLAY_TEXT_CAPACITY];
    HalAudioStats stats = {.blocks = 4,
                           .decode_total_us = 92000,
                           .decode_max_us = 38400,
                           .read_total_us = 20000,
                           .read_max_us = 11600};
    frame_overlay_format_block_times(&stats, text, sizeof text);
    CHECK(strcmp("d23/38 c5/12", text) == 0);
}

static void the_frame_overlay_shows_zero_before_any_block(void)
{
    char text[FRAME_OVERLAY_TEXT_CAPACITY];
    frame_overlay_format_block_times(&(HalAudioStats){0}, text, sizeof text);
    CHECK(strcmp("d0/0 c0/0", text) == 0);
    frame_overlay_format_audio(&(HalAudioStats){0}, text, sizeof text);
    CHECK(strcmp("b0 x0 o0 L0%", text) == 0);
}

static void move_music(int from, int to)
{
    int rows = music_row(to) - music_row(from);
    if (rows < 0) {
        move_up(-rows);
    } else {
        move_down(rows);
    }
}

static void open_music_entry(int item)
{
    tap(KEY_PLAY);
    move_down(music_row(item));
    tap(KEY_PLAY);
}

static void portrait_down(int times);

static void open_portrait_music_entry(int item)
{
    tap(KEY_PLAY);
    portrait_down(music_row(item));
    tap(KEY_PLAY);
}

static bool columns_have_ink(int row, int first, int last)
{
    int top = expected_theme()->metrics.header_height + row * expected_theme()->metrics.row_height;
    for (int y = top; y < top + expected_theme()->metrics.row_height; y++) {
        for (int x = first; x < last; x++) {
            if (fake_hal_pixel(x, y) != expected_theme()->colors.background) {
                return true;
            }
        }
    }
    return false;
}

static bool row_shows_a_chevron(int row)
{
    int right = HAL_DISPLAY_WIDTH - expected_theme()->metrics.padding;
    int chevron = list_view_chevron_width(expected_theme());
    int gap = expected_theme()->metrics.detail_gap;
    return columns_have_ink(row, right - chevron, right) &&
           !columns_have_ink(row, right - chevron - gap, right - chevron);
}

static void album_rows_show_a_chevron_and_track_rows_do_not(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_ALBUMS);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(row_shows_a_chevron(1));
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(!row_shows_a_chevron(1));
}

static void albums_open_from_the_library(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_ALBUMS);
    CHECK(title_is("Albums"));
    tap(KEY_PLAY);
    CHECK(title_is("Back In Black"));
    CHECK_EQUAL(4, app_screen_depth());
}

static void a_cue_album_lists_its_cue_tracks_and_each_plays_its_own_part(void)
{
    start_app_with_cue_library();
    open_music_entry(MUSIC_ALBUMS);
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Cue Album"));
    tap(KEY_PLAY);
    CHECK_EQUAL(0, fake_hal_audio_play_start());
    CHECK_EQUAL(1000, fake_hal_audio_play_end());
    tap(KEY_BACK);
    move_down(2);
    tap(KEY_PLAY);
    CHECK_EQUAL(2493, fake_hal_audio_play_start());
    CHECK_EQUAL(0, fake_hal_audio_play_end());
    tap(KEY_BACK);
    move_down(1);
    tap(KEY_PLAY);
    CHECK_EQUAL(0, fake_hal_audio_play_start());
    CHECK_EQUAL(1000, fake_hal_audio_play_end());
}

static void open_cue_album_folder(void)
{
    start_app_with_cue_library();
    open_music_entry(MUSIC_FOLDERS);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    CHECK(title_is("Cue Album"));
}

static void a_cue_backed_file_in_folders_plays_the_album_from_its_first_cue_track(void)
{
    open_cue_album_folder();
    move_down(1);
    tap(KEY_PLAY);
    CHECK_EQUAL(0, fake_hal_audio_play_start());
    CHECK_EQUAL(1000, fake_hal_audio_play_end());
    CHECK_EQUAL(1000, fake_hal_audio_queued_start());
    CHECK_EQUAL(2493, fake_hal_audio_queued_end());
}

static void a_cue_sheet_in_folders_opens_its_songs_and_plays_from_the_chosen_one(void)
{
    open_cue_album_folder();
    tap(KEY_PLAY);
    CHECK(title_is("Cue Album.cue"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK_EQUAL(1000, fake_hal_audio_play_start());
    CHECK_EQUAL(2493, fake_hal_audio_play_end());
    CHECK_EQUAL(2493, fake_hal_audio_queued_start());
}

static void an_artist_leads_to_their_albums(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_ARTISTS);
    move_down(BJORK_POSITION);
    tap(KEY_PLAY);
    CHECK(title_is("Björk"));
    tap(KEY_PLAY);
    CHECK(title_is("Homogenic"));
}

static void play_first_album_track(void);
static void open_setting(int index);
static void choose_orientation(Orientation orientation);
static void headset(HalHeadsetCommand command);
static void chord_tap(Key volume);
static bool toast_is(const char *expected);

static int first_written_row_after(uint32_t duration_ms)
{
    fake_hal_forget_display_writes();
    wait_ms(duration_ms);
    FakeDisplayWrites writes = fake_hal_display_writes();
    return writes.count > 0 ? writes.first.y : -1;
}

static void a_screen_the_gate_leaves_is_replaced_by_a_whole_frame(void)
{
    start_app_with_library();
    SettingsStore store;
    settings_store_load(&store);
    store.settings.orientation = ORIENTATION_PORTRAIT;
    store.settings.text_size = TEXT_SIZE_LARGE;
    CHECK(settings_store_save(&store));
    restart_app();
    open_portrait_music_entry(MUSIC_ALBUMS);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    hold_back();
    portrait_down(HOME_UP_NEXT_INDEX);
    tap(KEY_PLAY);
    CHECK(title_is("Up Next"));
    for (int count = 0; count < 30; count++) {
        wait_ms(100);
    }
    int header = expected_theme()->metrics.header_height;
    fake_hal_evict_module();
    fake_hal_break_module(SCREEN_MODULE_PLAYING, true);
    fake_hal_break_module(SCREEN_MODULE_STAGE, true);
    int first = first_written_row_after(100);
    fake_hal_break_module(SCREEN_MODULE_PLAYING, false);
    fake_hal_break_module(SCREEN_MODULE_STAGE, false);
    CHECK(title_is("Home"));
    CHECK(first >= 0);
    CHECK(first < header);
}

enum {
    MARQUEE_ORIENTATION = HAL_DISPLAY_SHORT_SIDE == 240 ? ORIENTATION_LANDSCAPE
                                                        : ORIENTATION_PORTRAIT
};

static void play_track_with_a_scrolling_album_name(void)
{
    open_portrait_music_entry(MUSIC_ALBUMS);
    tap(MARQUEE_ORIENTATION == ORIENTATION_LANDSCAPE ? KEY_VOLUME_DOWN : KEY_VOLUME_UP);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    CHECK(strcmp(SHOOTS_PATH, fake_hal_audio_playing_path()) == 0);
}

static void a_battery_change_on_a_marquee_step_redraws_the_whole_screen(void)
{
    start_app_with_library();
    fake_hal_set_battery((HalBattery){.known = true, .percent = 80, .millivolts = 3900});
    SettingsStore store;
    settings_store_load(&store);
    store.settings.orientation = MARQUEE_ORIENTATION;
    store.settings.text_size = TEXT_SIZE_LARGE;
    store.settings.battery_percent = true;
    CHECK(settings_store_save(&store));
    restart_app();
    play_track_with_a_scrolling_album_name();
    for (int count = 0; count < 30; count++) {
        wait_ms(100);
    }
    int header = expected_theme()->metrics.header_height;
    int marquee = first_written_row_after(100);
    CHECK(marquee > header);
    fake_hal_set_battery((HalBattery){.known = true, .percent = 79, .millivolts = 3890});
    int first = first_written_row_after(100);
    CHECK(first >= 0);
    CHECK(first < header);
}

static void a_second_tick_on_now_playing_keeps_the_marquee_stepping_on_time(void)
{
    start_app_with_library();
    SettingsStore store;
    settings_store_load(&store);
    store.settings.orientation = MARQUEE_ORIENTATION;
    store.settings.text_size = TEXT_SIZE_LARGE;
    CHECK(settings_store_save(&store));
    restart_app();
    play_track_with_a_scrolling_album_name();
    for (int count = 0; count < 30; count++) {
        wait_ms(100);
    }
    int header = expected_theme()->metrics.header_height;
    int marquee = first_written_row_after(MARQUEE_STEP_MS);
    CHECK(marquee > header);
    uint32_t position_ms = 500;
    uint32_t last_text_ms = now_ms;
    uint32_t worst_gap_ms = 0;
    int text_steps = 0;
    for (int tick = 0; tick < 120; tick++) {
        position_ms += 10;
        fake_hal_audio_set_position(position_ms);
        fake_hal_forget_display_writes();
        wait_ms(10);
        FakeDisplayWrites writes = fake_hal_display_writes();
        if (writes.count > 0) {
            CHECK(writes.first.y >= header);
            if (writes.first.y == marquee) {
                uint32_t gap = now_ms - last_text_ms;
                worst_gap_ms = gap > worst_gap_ms ? gap : worst_gap_ms;
                last_text_ms = now_ms;
                text_steps++;
            }
        }
    }
    CHECK(text_steps >= 20);
    CHECK(worst_gap_ms <= MARQUEE_STEP_MS + FRAME_PACER_ACTIVE_MS);
}

static void a_scrolling_title_leaves_the_active_pace_after_a_request(void)
{
    start_app_with_library();
    SettingsStore store;
    settings_store_load(&store);
    store.settings.orientation = MARQUEE_ORIENTATION;
    store.settings.text_size = TEXT_SIZE_LARGE;
    CHECK(settings_store_save(&store));
    restart_app();
    play_track_with_a_scrolling_album_name();
    for (int count = 0; count < 30; count++) {
        wait_ms(100);
    }
    app_render_state.render_urgent = true;
    wait_ms(FRAME_PACER_ACTIVE_MS);
    CHECK_EQUAL(FRAME_PACER_FAST_FRAMES, app_render_state.pacer.fast_frames);
    for (int pass = 0; pass < 250; pass++) {
        wait_ms(4);
    }
    CHECK_EQUAL(0, app_render_state.pacer.fast_frames);
    CHECK(first_written_row_after(MARQUEE_STEP_MS) > expected_theme()->metrics.header_height);
    app_render_state.render_urgent = true;
    wait_ms(FRAME_PACER_ACTIVE_MS);
    CHECK_EQUAL(FRAME_PACER_FAST_FRAMES, app_render_state.pacer.fast_frames);
    for (int pass = 0; pass < FRAME_PACER_FAST_FRAMES + 1; pass++) {
        wait_ms(2 * MARQUEE_STEP_MS);
    }
    CHECK_EQUAL(0, app_render_state.pacer.fast_frames);
}

static void a_title_too_long_for_its_room_scrolls_only_in_the_header_once_idle(void)
{
    start_app_with_library();
    fake_hal_set_battery((HalBattery){.known = true, .percent = 80, .millivolts = 3900});
    choose_orientation(ORIENTATION_PORTRAIT);
    hold_back();
    tap(KEY_VOLUME_DOWN);
    open_portrait_music_entry(MUSIC_ALBUMS);
    tap(KEY_VOLUME_UP);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("This Won't Be The Last Time"));
    const Theme *theme = expected_theme();
    Rect room = app_header_title_area();
    CHECK(text_width(theme->fonts.header, app_screen_title()) > room.width);
    int first = first_written_row_after(theme->marquee.pause_ms / 2);
    CHECK(BOARD_INPUT_HAS_WHEEL ? first < theme->metrics.header_height : first == -1);
    wait_ms(theme->marquee.pause_ms);
    fake_hal_forget_display_writes();
    wait_ms(400);
    FakeDisplayWrites writes = fake_hal_display_writes();
    CHECK(writes.count > 0);
    CHECK(writes.first.y >= 0);
    CHECK(writes.first.y + writes.first.height <= theme->metrics.header_height);
}

static void a_title_that_fits_never_wakes_the_screen(void)
{
    start_app_with_library();
    fake_hal_set_battery((HalBattery){.known = true, .percent = 80, .millivolts = 3900});
    choose_orientation(ORIENTATION_PORTRAIT);
    hold_back();
    tap(KEY_VOLUME_DOWN);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Music"));
    const Theme *theme = expected_theme();
    Rect room = app_header_title_area();
    CHECK(text_width(theme->fonts.header, app_screen_title()) <= room.width);
    wait_ms(theme->marquee.pause_ms);
    CHECK_EQUAL(-1, first_written_row_after(3 * theme->marquee.pause_ms));
}

static void a_feedback_badge_that_ends_during_marquee_steps_is_cleared(void)
{
    start_app_with_library();
    SettingsStore store;
    settings_store_load(&store);
    store.settings.orientation = MARQUEE_ORIENTATION;
    store.settings.text_size = TEXT_SIZE_LARGE;
    CHECK(settings_store_save(&store));
    restart_app();
    play_track_with_a_scrolling_album_name();
    for (int count = 0; count < 30; count++) {
        wait_ms(100);
    }
    Rect art = now_playing_frame(app_theme(), false).art;
    int badge_x = art.x + art.width / 2 - 14;
    int badge_y = art.y + art.height / 2 - 14;
    Color cover = fake_hal_pixel(badge_x, badge_y);
    CHECK(first_written_row_after(100) > expected_theme()->metrics.header_height);
    uint32_t pressed = now_ms;
    tap(KEY_PLAY);
    wait_ms(60);
    CHECK(fake_hal_pixel(badge_x, badge_y) != cover);
    while (now_ms - pressed < NOW_PLAYING_BADGE_MS + 100) {
        wait_ms(10);
    }
    CHECK_EQUAL(cover, fake_hal_pixel(badge_x, badge_y));
}

static void an_artist_strip_opens_their_album_with_only_their_songs(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_ARTISTS);
    move_down(BJORK_POSITION);
    tap(KEY_PLAY);
    CHECK(title_is("Björk"));
    CHECK_EQUAL(SCREEN_MODULE_PLAYING, (int)fake_hal_loaded_module());
    CHECK(toast_is(BOARD_INPUT_HAS_WHEEL ? "Hold Center: play all" : "Hold Play: play all"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("The Best of Something"));
    tap(KEY_PLAY);
    CHECK(strcmp("/Various Artists/The Best of Something/02 - Army of Me.flac",
                 fake_hal_audio_playing_path()) == 0);
    CHECK_EQUAL(1u, app_player_status().place.total);
    tap(KEY_BACK);
    tap(KEY_BACK);
    CHECK(title_is("Björk"));
    tap(KEY_BACK);
    CHECK(title_is("Artists"));
}

static void an_artist_with_one_album_opens_that_album(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_ARTISTS);
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("This Won't Be The Last Time"));
    tap(KEY_BACK);
    CHECK(title_is("Artists"));
}

static void holding_play_on_an_artist_strip_plays_all_their_albums(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_ARTISTS);
    move_down(BJORK_POSITION);
    tap(KEY_PLAY);
    hold(KEY_PLAY);
    CHECK(!title_is("Now Playing"));
    CHECK_EQUAL(SCREEN_MODULE_LIBRARY, (int)fake_hal_loaded_module());
    tap(KEY_PLAY);
    for (int pass = 0; pass < 3000 && !title_is("Now Playing"); pass++) {
        wait_ms(4);
    }
    CHECK(title_is("Now Playing"));
    static FixtureLibrary reference;
    fixture_library_open(&reference);
    BrowseItem bjork;
    CHECK(
        browse_item(&reference.library, browse_root_query(BROWSE_ARTISTS), BJORK_POSITION, &bjork));
    PlayerStatus status = app_player_status();
    LibraryTrack current;
    CHECK(library_read_track(&reference.library, status.track, &current));
    CHECK_EQUAL(bjork.index, current.artist);
    CHECK_EQUAL(4u, status.place.total);
    CHECK_EQUAL(PLAYER_PLAYING, status.state);
}

static void an_artist_strip_starts_at_the_playing_album(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    move_down(1);
    tap(KEY_PLAY);
    move_music(MUSIC_ALBUMS, MUSIC_ARTISTS);
    tap(KEY_PLAY);
    CHECK(title_is("Artists"));
    tap(KEY_PLAY);
    CHECK(title_is("AC/DC"));
    tap(KEY_PLAY);
    CHECK(title_is("Back In Black"));
    tap(KEY_BACK);
    move_up(1);
    tap(KEY_PLAY);
    CHECK(title_is("High Voltage"));
}

static void back_returns_to_the_previous_list(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_ALBUMS);
    tap(KEY_PLAY);
    tap(KEY_BACK);
    CHECK(title_is("Albums"));
}

static void folders_can_be_browsed_down_to_an_album(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_FOLDERS);
    CHECK(title_is("Folders"));
    tap(KEY_PLAY);
    CHECK(title_is("AC DC"));
    tap(KEY_PLAY);
    CHECK(title_is("Back In Black"));
    CHECK_EQUAL(5, app_screen_depth());
}

static void a_song_played_from_folders_leaves_room_for_every_list_over_now_playing(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_FOLDERS);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    tap(KEY_MENU);
    tap(KEY_PLAY);
    CHECK(title_is("Up Next"));
    hold(KEY_PLAY);
    CHECK(title_is("Edit Up Next"));
}

static void without_a_library_the_lists_explain_what_is_missing(void)
{
    start_app();
    open_music_entry(MUSIC_ARTISTS);
    CHECK(title_is("No library"));
}

static bool playing_path_is(const char *expected)
{
    return strcmp(expected, fake_hal_audio_playing_path()) == 0;
}

static void play_first_album_track(void)
{
    open_music_entry(MUSIC_ALBUMS);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
}

static void record_a_listen(void)
{
    play_first_album_track();
    fake_hal_audio_set_position(2000);
    wait_ms(2000);
    app_stop();
}

static void check_listening_boot(uint16_t position, uint32_t boot)
{
    PathFile file = {LISTENING_LOG_PATH, LISTENING_LOG_FILE_BYTES};
    ListeningLog log;
    CHECK_EQUAL(STORE_READY,
                listening_log_open(&log, (ListeningLogConfig){path_file_store(&file), true}));
    ListeningCursor cursor;
    listening_cursor_begin(&cursor, &log, LISTENING_SECTOR_RECORDS);
    ListeningRecord record;
    CHECK(listening_cursor_fetch(&cursor, position, &record));
    CHECK_EQUAL(boot, record.boot);
    CHECK_EQUAL(boot, log.root.counters.boots);
}

static void listening_records_count_cold_boots_and_survive_a_storage_restart(void)
{
    start_app_with_library();
    record_a_listen();
    check_listening_boot(0, 1);
    app_leave_storage();
    app_start_after_storage();
    step();
    check_listening_boot(0, 1);
    restart_app();
    record_a_listen();
    check_listening_boot(1, 2);
}

static void add_listening_plays(uint32_t count)
{
    static FixtureLibrary reference;
    fixture_library_open(&reference);
    PathFile file = {LISTENING_LOG_PATH, LISTENING_LOG_FILE_BYTES};
    CHECK(path_file_prepare(&file, LISTENING_LOG_FILE_BYTES));
    ListeningLog log;
    StoreLoad load = listening_log_open(&log, (ListeningLogConfig){path_file_store(&file), true});
    CHECK(load == STORE_READY || load == STORE_EMPTY);
    ListeningTrack track;
    CHECK_EQUAL(STORE_READY, listening_track_read(&reference.library, 0, &track));
    ListeningPlay play = {.track = track,
                          .length_ms = 60000,
                          .listened_ms = 60000,
                          .end_ms = 60000,
                          .end = LISTENING_FINISHED,
                          .output = LISTENING_OUTPUT_SINGLE_ENDED,
                          .format = LISTENING_FORMAT_LOSSLESS};
    for (uint32_t index = 0; index < count; index++) {
        CHECK_EQUAL(STORE_DONE, listening_log_append(&log, &play));
    }
}

static bool export_file_exists_at(const char *path)
{
    HalFile file;
    if (!hal_file_open(&file, path)) {
        return false;
    }
    hal_file_close(&file);
    return true;
}

static bool export_file_exists(void)
{
    return export_file_exists_at("/.scrobbler.log");
}

static bool export_temp_exists(void)
{
    return export_file_exists_at("/" FIRMWARE_DATA_DIRECTORY "/scrobbler.tmp");
}

static int start_writing_an_export(int recap_row)
{
    int open_before = fake_hal_open_files();
    int writes_before = fake_hal_write_count();
    move_down(recap_row);
    tap(KEY_PLAY);
    move_down(LISTENING_EXPORT_INDEX);
    tap(KEY_PLAY);
    CHECK(title_is("Export plays"));
    for (int pass = 0; pass < 400 && fake_hal_open_files() == open_before; pass++) {
        wait_ms(FRAME_PACER_ACTIVE_MS);
    }
    wait_ms(FRAME_PACER_ACTIVE_MS);
    CHECK_EQUAL(open_before + 1, fake_hal_open_files());
    CHECK(fake_hal_write_count() > writes_before);
    CHECK(!export_temp_exists());
    CHECK(!export_file_exists());
    return open_before;
}

static void leaving_export_plays_with_menu_or_a_long_back_removes_the_partial_file(void)
{
    for (int menu = 0; menu < 2; menu++) {
        start_app_with_library();
        app_stop();
        add_listening_plays(LISTENING_LOG_CAPACITY / 2);
        restart_app();
        if (menu) {
            play_first_album_track();
            hold_back();
        }
        int discards_before = fake_hal_stage_discards();
        int open_before =
            start_writing_an_export(menu ? HOME_RECAP_PLAYING_INDEX : HOME_RECAP_INDEX);
        if (menu) {
            tap(KEY_MENU);
            CHECK(title_is("Now Playing"));
        } else {
            hold_back();
            CHECK(title_is("Home"));
        }
        CHECK_EQUAL(discards_before + 1, fake_hal_stage_discards());
        CHECK_EQUAL(open_before, fake_hal_open_files());
        CHECK(!export_temp_exists());
        CHECK(!export_file_exists());
    }
}

static void background_covers_defer_during_export_and_manual_covers_discards_stage(void)
{
    start_app_with_library();
    app_stop();
    add_listening_plays(LISTENING_LOG_CAPACITY);
    const uint8_t pending[8] = {'D', 'S', 'S', 'G', 0, 1, 0, 1};
    CHECK(hal_file_write_at(MUSIC_CHECK_PATH, SCAN_GUARD_OFFSET, pending, sizeof pending));
    restart_app();
    step();
    CHECK(!app_player.loaded);
    CHECK(app_jobs.covers_pending);
    int open_before = start_writing_an_export(HOME_RECAP_INDEX);
    int covers_before = fake_hal_covers_writes();
    int discards_before = fake_hal_stage_discards();
    now_ms += APP_COVERS_IDLE_MS + 1000;
    step();
    CHECK_EQUAL(covers_before, fake_hal_covers_writes());
    CHECK(app_jobs.covers_pending);
    CHECK_EQUAL(discards_before, fake_hal_stage_discards());
    CHECK_EQUAL(open_before + 1, fake_hal_open_files());
    CHECK(title_is("Export plays"));
    CHECK(!export_file_exists());
    app_jobs.covers_requested = true;
    step();
    CHECK(fake_hal_covers_writes() > covers_before);
    CHECK_EQUAL(discards_before + 1, fake_hal_stage_discards());
    CHECK_EQUAL(open_before, fake_hal_open_files());
    CHECK(!export_temp_exists());
    CHECK(!export_file_exists());
}

static void a_list_rests_without_redrawing_while_the_music_is_paused(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    tap(KEY_BACK);
    CHECK(title_is("Back In Black"));
    for (int frame = 0; frame < 300; frame++) {
        wait_ms(FRAME_PACER_ACTIVE_MS);
    }
    uint32_t frames = app_frame_stats()->recorded;
    for (int second = 0; second < 5; second++) {
        wait_ms(FRAME_PACER_REST_MS);
    }
    CHECK_EQUAL(frames, app_frame_stats()->recorded);
    fake_hal_set_battery((HalBattery){.known = true, .percent = 41, .millivolts = 4000});
    wait_ms(FRAME_PACER_IDLE_MS);
    CHECK_EQUAL(frames + 1, app_frame_stats()->recorded);
}

static void check_screen_rests(const char *title)
{
    CHECK(title_is(title));
    presents_once_the_screen_rests();
    uint32_t frames = app_frame_stats()->recorded;
    for (int second = 0; second < 5; second++) {
        wait_ms(FRAME_PACER_REST_MS);
    }
    CHECK(fake_hal_display_on());
    CHECK_EQUAL(frames, app_frame_stats()->recorded);
    fake_hal_set_battery((HalBattery){.known = true, .percent = 41, .millivolts = 4000});
    wait_ms(FRAME_PACER_IDLE_MS);
    CHECK_EQUAL(frames + 1, app_frame_stats()->recorded);
    fake_hal_set_battery((HalBattery){.known = true, .percent = 80, .millivolts = 4000});
}

static void quick_settings_choices_and_equalizers_rest_without_redrawing(void)
{
    static const int SETTINGS_ROWS[] = {SETTINGS_REPEAT_INDEX, SETTINGS_EQUALIZER_INDEX,
                                        SETTINGS_CUSTOM_EQ_INDEX, SETTINGS_CUSTOM_EQ_INDEX + 1};
    static const char *const TITLES[] = {"Repeat", "Equalizer", "Custom EQ", "Parametric EQ"};
    start_app_with_library();
    play_first_album_track();
    tap(KEY_PLAY);
    tap(KEY_MENU);
    check_screen_rests("Quick Settings");
    for (int row = 0; row < 4; row++) {
        start_app_with_library();
        open_setting(SETTINGS_ROWS[row]);
        check_screen_rests(TITLES[row]);
    }
}

static void paused_now_playing_rests_until_its_content_changes(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    presents_once_the_screen_rests();
    uint32_t frames = app_frame_stats()->recorded;
    for (int second = 0; second < 3; second++) {
        wait_ms(FRAME_PACER_REST_MS);
    }
    CHECK(fake_hal_display_on());
    CHECK_EQUAL(frames, app_frame_stats()->recorded);
    fake_hal_set_battery((HalBattery){.known = true, .percent = 41, .millivolts = 4000});
    wait_ms(FRAME_PACER_IDLE_MS);
    CHECK_EQUAL(frames + 1, app_frame_stats()->recorded);
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK(app_frame_stats()->recorded > frames + 1);
}

static void a_list_does_not_redraw_when_only_the_playback_second_changes(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_BACK);
    CHECK(title_is("Back In Black"));
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    fake_hal_set_wall(1794390060u, 0);
    for (int frame = 0; frame < 300; frame++) {
        wait_ms(FRAME_PACER_ACTIVE_MS);
    }
    uint32_t frames = app_frame_stats()->recorded;
    for (uint32_t second = 1; second <= 3; second++) {
        fake_hal_audio_set_position(second * FRAME_PACER_REST_MS);
        wait_ms(FRAME_PACER_REST_MS);
        CHECK_EQUAL(second * FRAME_PACER_REST_MS, app_player_status().position_ms);
    }
    CHECK_EQUAL(frames, app_frame_stats()->recorded);
    fake_hal_set_wall(1794390120u, 0);
    wait_ms(FRAME_PACER_IDLE_MS);
    CHECK_EQUAL(frames + 1, app_frame_stats()->recorded);
    fake_hal_set_battery((HalBattery){.known = true, .percent = 41, .millivolts = 4000});
    wait_ms(FRAME_PACER_IDLE_MS);
    CHECK_EQUAL(frames + 2, app_frame_stats()->recorded);
}

static void dismissing_view_options_keeps_the_browse_list_and_selection(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_ARTISTS);
    move_down(1);
    int depth = app_screen_depth();
    hold(KEY_MENU);
    CHECK(title_is("View options"));
    CHECK_EQUAL(SCREEN_MODULE_LIBRARY, (int)fake_hal_loaded_module());
    tap(KEY_BACK);
    CHECK(title_is("Artists"));
    CHECK_EQUAL(depth, app_screen_depth());
    tap(KEY_PLAY);
    CHECK(title_is("This Won't Be The Last Time"));
}

static void holding_an_artist_offers_whole_album_playback(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_ARTISTS);
    hold(KEY_PLAY);
    CHECK(!title_is("Now Playing"));
    tap(KEY_PLAY);
    for (int pass = 0; pass < 3000 && !title_is("Now Playing"); pass++) {
        wait_ms(4);
    }
    CHECK(title_is("Now Playing"));
    static FixtureLibrary reference;
    fixture_library_open(&reference);
    BrowseItem chosen;
    CHECK(browse_item(&reference.library, browse_root_query(BROWSE_ARTISTS), 0, &chosen));
    PlayerStatus status = app_player_status();
    LibraryTrack current;
    CHECK(library_read_track(&reference.library, status.track, &current));
    CHECK_EQUAL(chosen.index, current.artist);
    uint32_t expected = 0;
    for (uint32_t id = 0; id < library_count(&reference.library, LIBRARY_TRACKS); id++) {
        LibraryTrack candidate;
        CHECK(library_read_track(&reference.library, id, &candidate));
        expected += candidate.artist == chosen.index ? 1u : 0u;
    }
    CHECK_EQUAL(expected, status.place.total);
    CHECK_EQUAL(PLAYER_PLAYING, status.state);
}

enum {
    SAVED_VIEW_BYTES = 112
};

static void read_saved_view(uint8_t *bytes, uint32_t length)
{
    CHECK(hal_internal_file_read("/" FIRMWARE_DATA_DIRECTORY "/discovery.bin", bytes, length));
}

static uint8_t saved_view_sort(void)
{
    uint8_t bytes[8] = {0};
    read_saved_view(bytes, sizeof bytes);
    return bytes[5];
}

static void choose_view_sort(int row)
{
    hold(KEY_MENU);
    CHECK(title_is("View options"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Sort by"));
    move_down(row);
    tap(KEY_PLAY);
}

static void back_until(const char *title)
{
    for (int press = 0; press < 6 && !title_is(title); press++) {
        tap(KEY_BACK);
        wait_ms(SLIDE_DURATION_MS);
    }
    CHECK(title_is(title));
}

static void view_options_on_a_folder_include_only_its_own_tree(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_FOLDERS);
    hold(KEY_PLAY);
    CHECK(title_is("AC DC"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("View options"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Sort by"));
    move_down(LIBRARY_VIEW_SORT_TITLE);
    tap(KEY_PLAY);
    DiscoveryScreen *screen = &app_screens.modules.library.discovery;
    for (int pass = 0; pass < 100 && screen->model.count(screen) == 0; pass++) {
        wait_ms(10);
    }
    CHECK(title_is("AC DC"));
    CHECK_EQUAL(3, screen->model.count(screen));
    CHECK(strcmp(screen->model.label(screen, 0), "Hells Bells") == 0);
}

static void playing_a_genre_keeps_the_sort_chosen_for_songs(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_ALL_SONGS);
    choose_view_sort(LIBRARY_VIEW_SORT_TITLE);
    CHECK_EQUAL(LIBRARY_VIEW_SORT_TITLE, saved_view_sort());
    uint8_t chosen[SAVED_VIEW_BYTES] = {0};
    read_saved_view(chosen, sizeof chosen);
    back_until("Music");
    move_music(MUSIC_ALL_SONGS, MUSIC_GENRES);
    tap(KEY_PLAY);
    hold(KEY_PLAY);
    CHECK(!title_is("Now Playing"));
    tap(KEY_PLAY);
    for (int pass = 0; pass < 3000 && !title_is("Now Playing"); pass++) {
        wait_ms(4);
    }
    CHECK(title_is("Now Playing"));
    uint8_t after[SAVED_VIEW_BYTES] = {0};
    read_saved_view(after, sizeof after);
    CHECK(memcmp(chosen, after, sizeof chosen) == 0);
    back_until("Music");
    move_music(MUSIC_GENRES, MUSIC_ALL_SONGS);
    tap(KEY_PLAY);
    choose_view_sort(6);
    CHECK_EQUAL(LIBRARY_VIEW_SORT_TITLE, saved_view_sort());
}

static void repeated_lyrics_and_menu_shortcuts_reuse_now_playing_depth(void)
{
    start_app_with_library();
    play_first_album_track();
    int depth = app_screen_depth();
    int plays = fake_hal_audio_play_count();
    uint16_t track = app_player_status().track;
    for (int turn = 0; turn < 10; turn++) {
        hold(KEY_MENU);
        CHECK(title_is("Lyrics"));
        CHECK_EQUAL(depth + 1, app_screen_depth());
        tap(KEY_MENU);
        CHECK(title_is("Now Playing"));
        CHECK_EQUAL(depth, app_screen_depth());
    }
    CHECK_EQUAL(plays, fake_hal_audio_play_count());
    CHECK_EQUAL(track, app_player_status().track);
}

static bool saved_settings(Settings *settings);

static void playback_speed_cycles_in_quick_settings_and_is_saved(void)
{
    start_app_with_library();
    play_first_album_track();
    int depth = app_screen_depth();
    tap(KEY_MENU);
    CHECK(title_is("Quick Settings"));
    CHECK_EQUAL(SCREEN_MODULE_EQUALIZER, (int)fake_hal_loaded_module());
    move_down(8);
    tap(KEY_PLAY);
    CHECK(title_is("Playback speed"));
    CHECK_EQUAL(SCREEN_MODULE_EQUALIZER, (int)fake_hal_loaded_module());
    move_down(2);
    tap(KEY_PLAY);
    CHECK(title_is("Quick Settings"));
    CHECK_EQUAL(150, fake_hal_audio_speed());
    CHECK_EQUAL(150, app_player_status().speed);
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(4, settings.playback_speed);
    tap(KEY_BACK);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(depth, app_screen_depth());
    restart_app();
    CHECK_EQUAL(150, fake_hal_audio_speed());
}

static void queue_actions_and_menu_shortcuts_reuse_now_playing_before_home(void)
{
    start_app_with_library();
    play_first_album_track();
    int depth = app_screen_depth();
    int plays = fake_hal_audio_play_count();
    for (int turn = 0; turn < 8; turn++) {
        tap(KEY_MENU);
        if (turn == 0) {
            move_down(12);
        }
        tap(KEY_PLAY);
        CHECK(title_is("Up Next"));
        hold(KEY_PLAY);
        CHECK(title_is("Edit Up Next"));
        tap(KEY_MENU);
        CHECK(title_is("Now Playing"));
        CHECK_EQUAL(depth, app_screen_depth());
    }
    tap(KEY_MENU);
    tap(KEY_PLAY);
    hold(KEY_PLAY);
    hold_back();
    CHECK(title_is("Home"));
    CHECK_EQUAL(1, app_screen_depth());
    CHECK_EQUAL(plays, fake_hal_audio_play_count());
}

static void menu_on_up_next_opens_now_playing_from_home_and_quick_settings(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    move_down(HOME_UP_NEXT_INDEX);
    tap(KEY_PLAY);
    CHECK(title_is("Up Next"));
    tap(KEY_MENU);
    CHECK(title_is("Now Playing"));
    tap(KEY_MENU);
    CHECK(title_is("Quick Settings"));
    move_down(12);
    tap(KEY_PLAY);
    CHECK(title_is("Up Next"));
    tap(KEY_MENU);
    CHECK(title_is("Now Playing"));
}

static void holding_back_from_mixtape_name_reaches_home(void)
{
    start_app_with_library();
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("My Mixes"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Mix format"));
    tap(KEY_PLAY);
    CHECK(title_is("Mix name"));
    hold_back();
    CHECK(title_is("Home"));
    CHECK_EQUAL(1, app_screen_depth());
}

static void holding_back_from_a_busy_mixtape_save_reaches_home(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    move_down(2);
    tap(KEY_PLAY);
    CHECK(title_is("My Mixes"));
    move_down(2);
    tap(KEY_PLAY);
    CHECK(title_is("Mix name"));
    hold(KEY_PLAY);
    hold_back();
    CHECK(title_is("Home"));
    CHECK_EQUAL(1, app_screen_depth());
}

static void open_mixtape_name_while_playing(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    move_down(2);
    tap(KEY_PLAY);
    move_down(2);
    tap(KEY_PLAY);
    CHECK(title_is("Mix name"));
}

static int steps_until_toast(uint32_t interval_ms, int limit)
{
    int count = 0;
    while (app_toast_text() == NULL && count < limit) {
        wait_ms(interval_ms);
        count++;
    }
    return count;
}

static void a_slow_mixtape_save_animates_only_its_square_then_the_screen_rests(void)
{
    open_mixtape_name_while_playing();
    fake_hal_set_microseconds_per_read(9000);
    hold(KEY_PLAY);
    for (int count = 0; count < 6; count++) {
        wait_ms(100);
    }
    fake_hal_forget_display_writes();
    for (int count = 0; count < 10; count++) {
        wait_ms(100);
    }
    FakeDisplayWrites writes = fake_hal_display_writes();
    CHECK(app_toast_text() == NULL);
    CHECK_EQUAL(10, writes.count);
    CHECK(writes.same);
    CHECK(writes.first.width >= WIRE_MOTION_MIN_SIDE);
    CHECK(writes.first.width <= WIRE_MOTION_MAX_SIDE);
    CHECK_EQUAL(writes.first.width, writes.first.height);
    CHECK(steps_until_toast(100, 100) < 100);
    fake_hal_set_microseconds_per_read(0);
    CHECK(strcmp("Mix saved", app_toast_text()) == 0);
    for (int count = 0; count < 600 && app_toast_text() != NULL; count++) {
        wait_ms(10);
    }
    wait_ms(1500);
    fake_hal_forget_display_writes();
    for (int count = 0; count < 300; count++) {
        wait_ms(10);
    }
    CHECK_EQUAL(0, fake_hal_display_writes().count);
    CHECK(app_pass_interval_ms() > 1);
}

static void a_quick_mixtape_save_never_shows_its_motion(void)
{
    open_mixtape_name_while_playing();
    hold(KEY_PLAY);
    fake_hal_forget_display_writes();
    CHECK(steps_until_toast(10, 100) < 30);
    FakeDisplayWrites writes = fake_hal_display_writes();
    CHECK(writes.count > 0);
    CHECK_EQUAL(HAL_DISPLAY_WIDTH, writes.narrowest);
}

static void background_covers_defer_during_mixtape_save_and_run_while_charging_on_listening(void)
{
    open_mixtape_name_while_playing();
    app_player.loaded = false;
    app_jobs.covers_pending = true;
    fake_hal_set_microseconds_per_read(9000);
    hold(KEY_PLAY);
    CHECK(app_mixtape_busy());
    int covers_before = fake_hal_covers_writes();
    now_ms += APP_COVERS_IDLE_MS + 1000;
    step();
    CHECK_EQUAL(covers_before, fake_hal_covers_writes());
    CHECK(app_jobs.covers_pending);
    CHECK(app_mixtape_busy());
    fake_hal_set_microseconds_per_read(0);
    CHECK(steps_until_toast(100, 100) < 100);
    CHECK(strcmp("Mix saved", app_toast_text()) == 0);

    start_app_with_library();
    const uint8_t pending[8] = {'D', 'S', 'S', 'G', 0, 1, 0, 1};
    CHECK(hal_file_write_at(MUSIC_CHECK_PATH, SCAN_GUARD_OFFSET, pending, sizeof pending));
    fake_hal_set_cable(true);
    fake_hal_set_battery((HalBattery){
        .known = true, .percent = 64, .millivolts = 3900, .usb_power = true, .charging = true});
    restart_app();
    step();
    CHECK(app_jobs.covers_pending);
    move_down(HOME_RECAP_INDEX);
    tap(KEY_PLAY);
    CHECK(title_is("Recap"));
    int charge_covers = fake_hal_covers_writes();
    now_ms += APP_COVERS_IDLE_MS + 1000;
    step();
    CHECK_EQUAL(charge_covers, fake_hal_covers_writes());
    hold_power();
    wait_ms(GOODBYE_MS);
    CHECK(app_charging());
    wait_ms(CHARGE_LIT_MS + FRAME_PACER_REST_MS);
    CHECK(fake_hal_covers_writes() > charge_covers);
}

static void a_song_actions_menu_opens_its_metadata_and_personal_tags(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_ALBUMS);
    tap(KEY_PLAY);
    hold(KEY_PLAY);
    move_down(4);
    tap(KEY_PLAY);
    CHECK(title_is("Track info"));
    tap(KEY_BACK);
    tap(KEY_BACK);
    hold(KEY_PLAY);
    move_down(5);
    tap(KEY_PLAY);
    CHECK(title_is("My tags"));
}

static void track_info_opened_over_search_results_goes_back_to_the_song_then_now_playing(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_SEARCH);
    hold(KEY_PLAY);
    for (int pass = 0; pass < 100; pass++) {
        wait_ms(10);
    }
    CHECK(title_is("Results"));
    tap(KEY_PLAY);
    for (int pass = 0; pass < 3000 && !title_is("Now Playing"); pass++) {
        wait_ms(4);
    }
    CHECK(title_is("Now Playing"));
    hold(KEY_PLAY);
    char song[64];
    snprintf(song, sizeof song, "%s", app_screen_title());
    CHECK(!title_is("Now Playing"));
    move_down(4 + SONG_ACTION_EXTRA_ROWS);
    tap(KEY_PLAY);
    CHECK(title_is("Track info"));
    tap(KEY_BACK);
    CHECK(title_is(song));
    tap(KEY_BACK);
    CHECK(title_is("Now Playing"));
    tap(KEY_BACK);
    CHECK(title_is("Results"));
}

static void selecting_a_track_plays_it_and_shows_now_playing(void)
{
    start_app_with_library();
    play_first_album_track();
    CHECK(title_is("Now Playing"));
    CHECK(playing_path_is(HELLS_BELLS_PATH));
}

static void selecting_the_paused_album_track_resumes_it(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    tap(KEY_BACK);
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK(playing_path_is(HELLS_BELLS_PATH));
}

static bool text_shown(const char *text)
{
    for (int index = 0; index < text_spy_count(); index++) {
        if (strcmp(text_spy_entry(index)->shown, text) == 0) {
            return true;
        }
    }
    return false;
}

static void now_playing_without_its_module_shows_the_track_pauses_and_goes_back(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_BACK);
    fake_hal_break_module(SCREEN_MODULE_PLAYING, true);
    fake_hal_evict_module();
    step();
    text_spy_reset();
    tap(KEY_MENU);
    wait_ms(500);
    CHECK(title_is("Now Playing"));
    CHECK(text_shown("Hells Bells"));
    CHECK(text_shown("AC/DC"));
    CHECK(text_shown("Playing"));
    tap(KEY_PLAY);
    wait_ms(500);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    CHECK(text_shown("Paused"));
    tap(KEY_BACK);
    CHECK(!title_is("Now Playing"));
    fake_hal_break_module(SCREEN_MODULE_PLAYING, false);
    tap(KEY_MENU);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(SCREEN_MODULE_PLAYING, (int)fake_hal_loaded_module());
}

static void now_playing_keys_control_the_player(void)
{
    start_app_with_library();
    play_first_album_track();
    uint8_t volume = fake_hal_audio_volume();
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    chord_tap(KEY_VOLUME_UP);
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
    chord_tap(KEY_VOLUME_DOWN);
    CHECK(playing_path_is(HELLS_BELLS_PATH));
}

static void lists_still_move_as_soon_as_a_volume_key_goes_down(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_BACK);
    tap(KEY_BACK);
    CHECK(title_is("Albums"));
    fake_hal_queue_transition(KEY_VOLUME_UP, true, now_ms);
    now_ms += 10;
    step();
    tap(KEY_PLAY);
    CHECK(!title_is("Back In Black"));
}

static void the_horizon_stays_inside_its_panel(void)
{
    static Color pixels[HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT];
    for (int index = 0; index < HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT; index++) {
        pixels[index] = 0xFFFF;
    }
    Theme theme = BOARD_THEME;
    for (int appearance = 0; appearance < APPEARANCE_THEME_COUNT; appearance++) {
        default_theme_set_appearance(&theme, (AppearanceTheme)appearance);
        CHECK(!theme.horizon);
    }
    theme.horizon = true;
    Rect panel = {HAL_DISPLAY_WIDTH / 2, 30, HAL_DISPLAY_WIDTH - HAL_DISPLAY_WIDTH / 2,
                  HAL_DISPLAY_HEIGHT - 30};
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, HAL_DISPLAY_WIDTH, HAL_DISPLAY_HEIGHT});
    home_art_draw_backdrop(&canvas, panel, &theme);
    Color ink = color_between(theme.colors.divider, theme.colors.accent, 1, 3);
    int horizon_pixels = 0;
    bool outside_unchanged = true;
    for (int y = 0; y < HAL_DISPLAY_HEIGHT; y++) {
        for (int x = 0; x < panel.x; x++) {
            outside_unchanged &= pixels[y * HAL_DISPLAY_WIDTH + x] == 0xFFFF;
        }
        for (int x = panel.x;
             x < panel.x + panel.width && y >= panel.y && y < panel.y + panel.height; x++) {
            horizon_pixels += pixels[y * HAL_DISPLAY_WIDTH + x] == ink ? 1 : 0;
        }
    }
    CHECK(outside_unchanged);
    CHECK(horizon_pixels > 0);
}

static uint16_t home_art_probe(void)
{
    return fake_hal_pixel(HAL_DISPLAY_WIDTH - 72, 88);
}

static void home_art_shows_a_library_cover_when_idle(void)
{
    start_app_with_library();
    step();
    step();
    CHECK_EQUAL(RED_COVER, home_art_probe());
}

static void home_art_moves_on_and_skips_albums_without_a_cover(void)
{
    start_app_with_library();
    app_settings.settings.guide_revision = GUIDE_REVISION;
    step();
    wait_ms(HOME_ART_CYCLE_MS);
    step();
    CHECK_EQUAL(BLUE_COVER, home_art_probe());
}

static void home_art_keeps_the_playing_album(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    wait_ms(SLIDE_DURATION_MS);
    for (int cycle = 0; cycle < 3; cycle++) {
        wait_ms(HOME_ART_CYCLE_MS);
    }
    step();
    CHECK(title_is("Home"));
    CHECK_EQUAL(RED_COVER, home_art_probe());
}

static void the_home_menu_shows_now_playing_first_once_a_track_is_loaded(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    CHECK(title_is("Home"));
    move_down(HOME_NOW_PLAYING_INDEX);
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
}

static void the_home_menu_hides_now_playing_with_nothing_loaded(void)
{
    start_app_with_library();
    move_down(HOME_SETTINGS_INDEX + 1);
    tap(KEY_PLAY);
    CHECK(title_is("Music"));
}

static void open_setting(int index)
{
    move_down(HOME_SETTINGS_INDEX + (app_player_status().has_track ? 2 : 0));
    tap(KEY_PLAY);
    move_down(index / SETTINGS_GROUP_ROWS);
    tap(KEY_PLAY);
    move_down(index % SETTINGS_GROUP_ROWS);
    tap(KEY_PLAY);
}

static void settings_choose_shuffle_and_repeat(void)
{
    start_app_with_library();
    open_setting(SETTINGS_SHUFFLE_INDEX);
    CHECK(title_is("Shuffle"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Playback"));
    CHECK_EQUAL(SHUFFLE_SONGS, app_player_status().shuffle);
    move_down(SETTINGS_REPEAT_INDEX - SETTINGS_SHUFFLE_INDEX);
    tap(KEY_PLAY);
    CHECK(title_is("Repeat"));
    move_down(2);
    tap(KEY_PLAY);
    CHECK_EQUAL(REPEAT_ALL, app_player_status().repeat);
}

static bool saved_settings(Settings *settings)
{
    uint32_t size = 0;
    const uint8_t *bytes = fake_hal_internal_file_bytes(SETTINGS_STORE_PATH, &size);
    return bytes != NULL && settings_decode(bytes, size, settings);
}

static Settings saved_after_raising_the_volume(int group, int row)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_VOLUME_UP);
    tap(KEY_VOLUME_UP);
    hold_back();
    move_down(HOME_SETTINGS_INDEX + 2);
    tap(KEY_PLAY);
    move_down(group);
    tap(KEY_PLAY);
    move_down(row);
    tap(KEY_PLAY);
    if (title_is("Genre view") || title_is("Volume steps")) {
        move_down(1);
        tap(KEY_PLAY);
    }
    Settings saved;
    CHECK(saved_settings(&saved));
    CHECK_EQUAL(fake_hal_audio_volume(), saved.volume);
    CHECK_EQUAL(PLAYER_DEFAULT_VOLUME + 2, saved.volume);
    return saved;
}

static void fine_volume_genre_view_and_auto_scan_save_the_volume_playing_now(void)
{
    CHECK(saved_after_raising_the_volume(0, SETTINGS_VOLUME_STEPS_INDEX).fine_volume);
    CHECK(saved_after_raising_the_volume(SETTINGS_LIBRARY_GROUP, LIBRARY_GENRE_ROW)
              .genre_view_artists);
    CHECK(saved_after_raising_the_volume(SETTINGS_LIBRARY_GROUP, LIBRARY_SCAN_ROW).manual_scan);
}

static void choose_volume_steps(int rows)
{
    open_setting(SETTINGS_VOLUME_STEPS_INDEX);
    CHECK(title_is("Volume steps"));
    if (rows < 0) {
        move_up(-rows);
    } else {
        move_down(rows);
    }
    tap(KEY_PLAY);
}

static void leaving_fine_volume_rounds_to_a_whole_level(int rows)
{
    start_app_with_library();
    choose_volume_steps(1);
    restart_app();
    play_first_album_track();
    int volume = fake_hal_audio_volume();
    tap(KEY_VOLUME_UP);
    CHECK(fake_hal_volume_half());
    hold_back();
    choose_volume_steps(rows);
    Settings saved;
    CHECK(saved_settings(&saved));
    CHECK(!saved.fine_volume);
    CHECK_EQUAL(rows == -2, saved.large_volume);
    CHECK_EQUAL(volume, saved.volume);
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    CHECK(!fake_hal_volume_half());
}

static void turning_fine_volume_off_rounds_to_a_whole_level(void)
{
    leaving_fine_volume_rounds_to_a_whole_level(-1);
    leaving_fine_volume_rounds_to_a_whole_level(-2);
}

static void large_volume_steps_change_two_levels_with_the_screen_on_or_off(void)
{
    start_app_with_library();
    choose_volume_steps(-1);
    restart_app();
    play_first_album_track();
    int volume = fake_hal_audio_volume();
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume + 2, fake_hal_audio_volume());
    headset(HAL_HEADSET_VOLUME_UP);
    CHECK_EQUAL(volume + 4, fake_hal_audio_volume());
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    tap(KEY_VOLUME_DOWN);
    CHECK_EQUAL(volume + 2, fake_hal_audio_volume());
    CHECK(app_dac_settings().large_volume);
}

static void folder_view_and_song_lists_save_and_update_browsing(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_ALL_SONGS);
    CHECK(title_is("All songs"));
    wait_ms(SLIDE_DURATION_MS);
    text_spy_reset();
    move_down(1);
    CHECK(text_shown("AC/DC"));

    restart_app();
    open_music_entry(MUSIC_FOLDERS);
    tap(KEY_PLAY);
    text_spy_reset();
    tap(KEY_PLAY);
    CHECK(title_is("Back In Black"));
    wait_ms(SLIDE_DURATION_MS);
    CHECK(text_shown("Hells Bells"));
    CHECK(!text_shown("1-01 - Hells Bells.flac"));

    hold_back();
    move_down(HOME_SETTINGS_INDEX);
    tap(KEY_PLAY);
    move_down(SETTINGS_LIBRARY_GROUP);
    tap(KEY_PLAY);
    move_down(LIBRARY_FOLDER_ROW);
    tap(KEY_PLAY);
    CHECK(title_is("Folder view"));
    move_up(1);
    tap(KEY_PLAY);
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Song lists"));
    move_up(1);
    tap(KEY_PLAY);

    Settings saved;
    CHECK(saved_settings(&saved));
    CHECK(!saved.folder_titles);
    CHECK(!saved.song_list_artists);

    restart_app();
    open_music_entry(MUSIC_ALL_SONGS);
    CHECK(title_is("All songs"));
    wait_ms(SLIDE_DURATION_MS);
    text_spy_reset();
    move_down(1);
    CHECK(!text_shown("AC/DC"));

    restart_app();
    open_music_entry(MUSIC_FOLDERS);
    tap(KEY_PLAY);
    text_spy_reset();
    tap(KEY_PLAY);
    CHECK(title_is("Back In Black"));
    wait_ms(SLIDE_DURATION_MS);
    CHECK(text_shown("1-01 - Hells Bells.flac"));
}

static void a_restart_uses_the_saved_order_for_loose_songs(void)
{
    static FixtureLibrary loose;
    fixture_loose_library_open(&loose);
    start_app_with_database(loose.bytes, loose.size);
    move_down(HOME_SETTINGS_INDEX);
    tap(KEY_PLAY);
    move_down(SETTINGS_LIBRARY_GROUP);
    tap(KEY_PLAY);
    move_down(LIBRARY_FOLDER_ROW);
    tap(KEY_PLAY);
    CHECK(title_is("Folder view"));
    move_up(1);
    tap(KEY_PLAY);
    app_reset_for_test();
    restart_app();
    open_music_entry(MUSIC_FOLDERS);
    tap(KEY_PLAY);
    CHECK(title_is("Mix"));
    tap(KEY_PLAY);
    CHECK(playing_path_is("/Mix/Abba - Waterloo.mp3"));
    CHECK(fake_hal_audio_queued_path() != NULL &&
          strcmp(fake_hal_audio_queued_path(), "/Mix/Blur - Song 2.mp3") == 0);
}

static void genre_view_artists_is_saved_and_browses_through_a_compilation(void)
{
    start_app_with_library();
    move_down(HOME_SETTINGS_INDEX);
    tap(KEY_PLAY);
    move_down(SETTINGS_LIBRARY_GROUP);
    tap(KEY_PLAY);
    move_down(LIBRARY_GENRE_ROW);
    tap(KEY_PLAY);
    CHECK(title_is("Genre view"));
    move_down(1);
    tap(KEY_PLAY);
    Settings saved;
    CHECK(saved_settings(&saved));
    CHECK(saved.genre_view_artists);

    restart_app();
    open_music_entry(MUSIC_GENRES);
    CHECK(title_is("Genres"));
    move_down(POP_GENRE_INDEX);
    tap(KEY_PLAY);
    CHECK(title_is("Pop"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Björk"));
    tap(KEY_PLAY);
    CHECK(title_is("The Best of Something"));
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(3, app_player_status().track);
}

static void transitions_toggle_inline_and_show_length_only_when_enabled(void)
{
    start_app_with_library();
    open_setting(SETTINGS_TRANSITIONS_INDEX);
    CHECK(title_is("Playback"));
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(TRACK_TRANSITION_FADE, settings.track_transition);
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Transition length"));
    tap(KEY_BACK);
    move_up(1);
    tap(KEY_PLAY);
    CHECK(title_is("Playback"));
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(TRACK_TRANSITION_OFF, settings.track_transition);
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Playback speed"));
}

static void brightness_is_applied_and_saved(void)
{
    start_app_with_library();
    CHECK_EQUAL(landscape_settings().brightness, fake_hal_display_brightness());
    open_setting(SETTINGS_BRIGHTNESS_INDEX);
    CHECK(title_is("Brightness"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK_EQUAL(landscape_settings().brightness + 1, fake_hal_display_brightness());
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(landscape_settings().brightness + 1, settings.brightness);
}

typedef struct GainMove {
    GainLevel from;
    GainLevel to;
    int steps;
} GainMove;

static const GainMove GAIN_MOVES[] = {
    {GAIN_LOW, GAIN_MEDIUM, MEDIUM_GAIN_STEPS},
    {GAIN_MEDIUM, GAIN_HIGH, HIGH_GAIN_STEPS - MEDIUM_GAIN_STEPS},
    {GAIN_LOW, GAIN_HIGH, HIGH_GAIN_STEPS},
};

static void start_app_with_levels(GainLevel gain, int music, int dac)
{
    start_app_with_library();
    SettingsStore store;
    settings_store_load(&store);
    store.settings.gain = gain;
    store.settings.volume = (uint8_t)music;
    store.settings.dac_volume = (uint8_t)dac;
    store.settings.safe_start_volume = false;
    CHECK(settings_store_save(&store));
    restart_app();
}

static void check_levels(GainLevel gain, int music, int dac)
{
    CHECK_EQUAL(gain, fake_hal_audio_gain());
    CHECK_EQUAL(music, fake_hal_audio_volume());
    CHECK_EQUAL(music, app_player_status().volume);
    CHECK_EQUAL(dac, fake_hal_dac_volume());
    Settings saved;
    CHECK(saved_settings(&saved));
    CHECK_EQUAL(gain, saved.gain);
    CHECK_EQUAL(music, saved.volume);
    CHECK_EQUAL(dac, saved.dac_volume);
}

static int gain_row(GainLevel gain)
{
    return gain == GAIN_LOW ? 0 : gain == GAIN_MEDIUM ? 1 : 2;
}

static void choose_gain(GainLevel from, GainLevel to)
{
    move_down(gain_row(to) - gain_row(from));
    move_up(gain_row(from) - gain_row(to));
    tap(KEY_PLAY);
}

static void check_level_events(const FakeLevelEvent *expected, int count)
{
    CHECK_EQUAL(count, fake_hal_level_event_count());
    for (int index = 0; index < count; index++) {
        FakeLevelEvent event = fake_hal_level_event(index);
        CHECK_EQUAL(expected[index].call, event.call);
        CHECK_EQUAL(expected[index].value, event.value);
    }
}

static void medium_gain_is_applied_and_saved(void)
{
    start_app_with_library();
    uint8_t previous = fake_hal_audio_volume();
    uint8_t expected =
        headphone_audio_follow_gain(headphone_audio_defaults(), previous, MEDIUM_GAIN_STEPS);
    open_setting(SETTINGS_GAIN_INDEX);
    move_down(1);
    tap(KEY_PLAY);
    CHECK_EQUAL(HAL_AUDIO_GAIN_MEDIUM, fake_hal_audio_gain());
    CHECK_EQUAL(expected, fake_hal_volume_at_gain());
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(GAIN_MEDIUM, settings.gain);
}

static void each_gain_change_moves_both_volumes_by_its_steps_and_back(void)
{
    for (size_t index = 0; index < sizeof GAIN_MOVES / sizeof GAIN_MOVES[0]; index++) {
        GainMove move = GAIN_MOVES[index];
        start_app_with_levels(move.from, MUSIC_LEVEL, DAC_LEVEL);
        check_levels(move.from, MUSIC_LEVEL, DAC_LEVEL);
        open_setting(SETTINGS_GAIN_INDEX);
        choose_gain(move.from, move.to);
        check_levels(move.to, MUSIC_LEVEL - move.steps, DAC_LEVEL - move.steps);
        tap(KEY_PLAY);
        choose_gain(move.to, move.from);
        check_levels(move.from, MUSIC_LEVEL, DAC_LEVEL);
    }
}

static void a_higher_gain_is_applied_only_after_both_volumes_are_lowered(void)
{
    start_app_with_levels(GAIN_LOW, MUSIC_LEVEL, DAC_LEVEL);
    open_setting(SETTINGS_GAIN_INDEX);
    fake_hal_forget_level_events();
    choose_gain(GAIN_LOW, GAIN_HIGH);
    const FakeLevelEvent EXPECTED[] = {
        {FAKE_LEVEL_MUSIC, MUSIC_LEVEL - HIGH_GAIN_STEPS},
        {FAKE_LEVEL_DAC, DAC_LEVEL - HIGH_GAIN_STEPS},
        {FAKE_LEVEL_GAIN, HAL_AUDIO_GAIN_HIGH},
    };
    check_level_events(EXPECTED, sizeof EXPECTED / sizeof EXPECTED[0]);
}

static void both_volumes_rise_only_after_a_lower_gain_is_applied(void)
{
    start_app_with_levels(GAIN_HIGH, MUSIC_LEVEL, DAC_LEVEL);
    open_setting(SETTINGS_GAIN_INDEX);
    fake_hal_forget_level_events();
    choose_gain(GAIN_HIGH, GAIN_LOW);
    const FakeLevelEvent EXPECTED[] = {
        {FAKE_LEVEL_GAIN, HAL_AUDIO_GAIN_LOW},
        {FAKE_LEVEL_MUSIC, MUSIC_LEVEL + HIGH_GAIN_STEPS},
        {FAKE_LEVEL_DAC, DAC_LEVEL + HIGH_GAIN_STEPS},
    };
    check_level_events(EXPECTED, sizeof EXPECTED / sizeof EXPECTED[0]);
}

static void choosing_the_same_gain_touches_neither_volume(void)
{
    start_app_with_levels(GAIN_HIGH, MUSIC_LEVEL, DAC_LEVEL);
    open_setting(SETTINGS_GAIN_INDEX);
    fake_hal_forget_level_events();
    choose_gain(GAIN_HIGH, GAIN_HIGH);
    const FakeLevelEvent EXPECTED[] = {{FAKE_LEVEL_GAIN, HAL_AUDIO_GAIN_HIGH}};
    check_level_events(EXPECTED, 1);
    check_levels(GAIN_HIGH, MUSIC_LEVEL, DAC_LEVEL);
}

static void muted_volumes_stay_muted_through_every_gain(void)
{
    start_app_with_levels(GAIN_LOW, 0, 0);
    open_setting(SETTINGS_GAIN_INDEX);
    choose_gain(GAIN_LOW, GAIN_HIGH);
    check_levels(GAIN_HIGH, 0, 0);
    tap(KEY_PLAY);
    choose_gain(GAIN_HIGH, GAIN_MEDIUM);
    check_levels(GAIN_MEDIUM, 0, 0);
    tap(KEY_PLAY);
    choose_gain(GAIN_MEDIUM, GAIN_LOW);
    check_levels(GAIN_LOW, 0, 0);
}

static void a_lower_gain_stops_raising_at_full_volume(void)
{
    start_app_with_levels(GAIN_HIGH, HAL_AUDIO_VOLUME_MAX - 1, HAL_AUDIO_VOLUME_MAX);
    open_setting(SETTINGS_GAIN_INDEX);
    choose_gain(GAIN_HIGH, GAIN_LOW);
    check_levels(GAIN_LOW, HAL_AUDIO_VOLUME_MAX, HAL_AUDIO_VOLUME_MAX);
}

static void high_gain_lowers_from_the_headphone_ceiling(void)
{
    start_app_with_library();
    open_setting(SETTINGS_GAIN_INDEX);
    move_down(2);
    HeadphoneAudio capped = {REPLAY_GAIN_UNITY, REPLAY_GAIN_UNITY, 10};
    hal_audio_set_headphones(capped);
    uint8_t expected = headphone_audio_follow_gain(capped, 10, HIGH_GAIN_STEPS);
    tap(KEY_PLAY);
    CHECK_EQUAL(expected, fake_hal_volume_at_gain());
    CHECK_EQUAL(expected, fake_hal_dac_volume_at_gain());
    CHECK_EQUAL(expected, app_player_status().volume);
}

static void a_lower_gain_stops_raising_at_the_headphone_ceiling(void)
{
    start_app_with_levels(GAIN_HIGH, 9, DAC_LEVEL);
    open_setting(SETTINGS_GAIN_INDEX);
    hal_audio_set_headphones((HeadphoneAudio){REPLAY_GAIN_UNITY, REPLAY_GAIN_UNITY, 10});
    choose_gain(GAIN_HIGH, GAIN_LOW);
    check_levels(GAIN_LOW, 10, 10);
}

static void leave_dac_mode(GainLevel gain, int volume)
{
    AppDacSettings dac = app_dac_settings();
    CHECK(hal_audio_set_gain((HalAudioGain)gain));
    hal_system_set_dac_volume((uint8_t)volume);
    dac.volume = (uint8_t)volume;
    dac.gain = (uint8_t)gain;
    app_remember_dac(&dac);
    app_step();
}

static void a_dac_session_moves_the_music_volume_by_its_net_gain_change(void)
{
    for (size_t index = 0; index < sizeof GAIN_MOVES / sizeof GAIN_MOVES[0]; index++) {
        GainMove move = GAIN_MOVES[index];
        start_app_with_levels(move.from, MUSIC_LEVEL, DAC_LEVEL);
        leave_dac_mode(move.to, DAC_LEVEL - move.steps);
        check_levels(move.to, MUSIC_LEVEL - move.steps, DAC_LEVEL - move.steps);
        leave_dac_mode(move.from, DAC_LEVEL);
        check_levels(move.from, MUSIC_LEVEL, DAC_LEVEL);
        leave_dac_mode(move.from, DAC_LEVEL + 1);
        check_levels(move.from, MUSIC_LEVEL, DAC_LEVEL + 1);
    }
}

static void a_dac_session_raises_the_music_volume_only_within_its_limits(void)
{
    start_app_with_levels(GAIN_HIGH, 0, DAC_LEVEL);
    leave_dac_mode(GAIN_LOW, DAC_LEVEL);
    check_levels(GAIN_LOW, 0, DAC_LEVEL);
    start_app_with_levels(GAIN_HIGH, HAL_AUDIO_VOLUME_MAX - 1, DAC_LEVEL);
    leave_dac_mode(GAIN_LOW, DAC_LEVEL);
    check_levels(GAIN_LOW, HAL_AUDIO_VOLUME_MAX, DAC_LEVEL);
    start_app_with_levels(GAIN_HIGH, 9, DAC_LEVEL);
    hal_audio_set_headphones((HeadphoneAudio){REPLAY_GAIN_UNITY, REPLAY_GAIN_UNITY, 10});
    leave_dac_mode(GAIN_LOW, 10);
    check_levels(GAIN_LOW, 10, 10);
}

static void high_gain_chosen_in_dac_mode_lowers_the_music_volume_before_it_is_saved(void)
{
    start_app_with_library();
    uint8_t volume = app_player_status().volume;
    uint8_t expected =
        headphone_audio_follow_gain(headphone_audio_defaults(), volume, HIGH_GAIN_STEPS);
    CHECK(expected < volume);
    AppDacSettings dac = app_dac_settings();
    dac.volume = SETTINGS_DEFAULT_DAC_VOLUME - HIGH_GAIN_STEPS;
    dac.gain = GAIN_HIGH;
    app_remember_dac(&dac);
    app_step();
    CHECK_EQUAL(expected, app_player_status().volume);
    CHECK_EQUAL(expected, fake_hal_audio_volume());
    Settings saved;
    CHECK(saved_settings(&saved));
    CHECK_EQUAL(GAIN_HIGH, saved.gain);
    CHECK_EQUAL(expected, saved.volume);
    CHECK_EQUAL(SETTINGS_DEFAULT_DAC_VOLUME - HIGH_GAIN_STEPS, saved.dac_volume);
    dac = app_dac_settings();
    app_remember_dac(&dac);
    CHECK_EQUAL(expected, app_player_status().volume);
}

static void a_dac_session_moves_the_wired_volume_while_bluetooth_is_the_output(void)
{
    start_app_with_library();
    uint8_t wired = app_player_status().volume;
    HeadphoneAudio open = headphone_audio_defaults();
    uint8_t lowered = headphone_audio_follow_gain(open, wired, HIGH_GAIN_STEPS);
    CHECK(lowered < wired);
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_NONE);
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_CONNECTED;
    uint8_t bluetooth = app_player_status().volume;
    Settings saved;
    leave_dac_mode(GAIN_HIGH, DAC_LEVEL);
    CHECK(saved_settings(&saved));
    CHECK_EQUAL(lowered, saved.volume);
    CHECK_EQUAL(bluetooth, saved.bluetooth_volume);
    leave_dac_mode(GAIN_LOW, DAC_LEVEL);
    CHECK(saved_settings(&saved));
    CHECK_EQUAL(wired, saved.volume);
    CHECK_EQUAL(bluetooth, saved.bluetooth_volume);
    CHECK_EQUAL(bluetooth, fake_hal_audio_bluetooth_volume());
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_OFF;
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_SINGLE_ENDED);
    CHECK_EQUAL(wired, app_player_status().volume);
}

static void a_gain_change_moves_the_wired_volume_while_bluetooth_is_the_output(void)
{
    start_app_with_library();
    uint8_t wired = app_player_status().volume;
    HeadphoneAudio open = headphone_audio_defaults();
    uint8_t lowered = headphone_audio_follow_gain(open, wired, HIGH_GAIN_STEPS);
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_NONE);
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_CONNECTED;
    CHECK_EQUAL(SETTINGS_DEFAULT_BLUETOOTH_VOLUME, app_player_status().volume);
    open_setting(SETTINGS_GAIN_INDEX);
    choose_gain(GAIN_LOW, GAIN_HIGH);
    CHECK_EQUAL(HAL_AUDIO_GAIN_HIGH, fake_hal_audio_gain());
    CHECK_EQUAL(SETTINGS_DEFAULT_BLUETOOTH_VOLUME, app_player_status().volume);
    CHECK_EQUAL(SETTINGS_DEFAULT_BLUETOOTH_VOLUME, fake_hal_audio_bluetooth_volume());
    CHECK_EQUAL(lowered, fake_hal_audio_volume());
    tap(KEY_PLAY);
    choose_gain(GAIN_HIGH, GAIN_LOW);
    CHECK_EQUAL(SETTINGS_DEFAULT_BLUETOOTH_VOLUME, app_player_status().volume);
    CHECK_EQUAL(SETTINGS_DEFAULT_BLUETOOTH_VOLUME, fake_hal_audio_bluetooth_volume());
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_OFF;
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_SINGLE_ENDED);
    CHECK_EQUAL(wired, app_player_status().volume);
}

static void a_refused_high_gain_while_bluetooth_plays_keeps_both_volumes(void)
{
    start_app_with_library();
    uint8_t wired = app_player_status().volume;
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_NONE);
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_CONNECTED;
    uint8_t bluetooth = app_player_status().volume;
    open_setting(SETTINGS_GAIN_INDEX);
    move_down(2);
    fake_hal_fail_analog(true);
    tap(KEY_PLAY);
    CHECK(toast_is("Couldn't change gain"));
    CHECK_EQUAL(bluetooth, app_player_status().volume);
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_OFF;
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_SINGLE_ENDED);
    CHECK_EQUAL(wired, app_player_status().volume);
    SettingsStore store;
    settings_store_load(&store);
    CHECK_EQUAL(GAIN_LOW, store.settings.gain);
}

static void a_refused_higher_gain_puts_back_the_lowered_volumes(void)
{
    start_app_with_levels(GAIN_LOW, MUSIC_LEVEL, DAC_LEVEL);
    open_setting(SETTINGS_GAIN_INDEX);
    fake_hal_fail_analog(true);
    fake_hal_forget_level_events();
    choose_gain(GAIN_LOW, GAIN_HIGH);
    CHECK(toast_is("Couldn't change gain"));
    const FakeLevelEvent EXPECTED[] = {
        {FAKE_LEVEL_MUSIC, MUSIC_LEVEL - HIGH_GAIN_STEPS},
        {FAKE_LEVEL_DAC, DAC_LEVEL - HIGH_GAIN_STEPS},
        {FAKE_LEVEL_REFUSED_GAIN, HAL_AUDIO_GAIN_HIGH},
        {FAKE_LEVEL_MUSIC, MUSIC_LEVEL},
        {FAKE_LEVEL_DAC, DAC_LEVEL},
    };
    check_level_events(EXPECTED, sizeof EXPECTED / sizeof EXPECTED[0]);
    check_levels(GAIN_LOW, MUSIC_LEVEL, DAC_LEVEL);
}

static void a_refused_lower_gain_never_raises_the_volumes(void)
{
    start_app_with_levels(GAIN_HIGH, MUSIC_LEVEL, DAC_LEVEL);
    open_setting(SETTINGS_GAIN_INDEX);
    fake_hal_fail_analog(true);
    fake_hal_forget_level_events();
    choose_gain(GAIN_HIGH, GAIN_LOW);
    CHECK(toast_is("Couldn't change gain"));
    const FakeLevelEvent EXPECTED[] = {{FAKE_LEVEL_REFUSED_GAIN, HAL_AUDIO_GAIN_LOW}};
    check_level_events(EXPECTED, 1);
    check_levels(GAIN_HIGH, MUSIC_LEVEL, DAC_LEVEL);
    fake_hal_fail_analog(false);
    tap(KEY_PLAY);
    choose_gain(GAIN_HIGH, GAIN_LOW);
    check_levels(GAIN_LOW, MUSIC_LEVEL + HIGH_GAIN_STEPS, DAC_LEVEL + HIGH_GAIN_STEPS);
}

static void a_gain_the_player_cannot_apply_is_reported_and_not_saved(void)
{
    start_app_with_library();
    uint8_t volume = fake_hal_audio_volume();
    open_setting(SETTINGS_GAIN_INDEX);
    move_down(2);
    fake_hal_fail_analog(true);
    tap(KEY_PLAY);
    CHECK(toast_is("Couldn't change gain"));
    CHECK_EQUAL(HAL_AUDIO_GAIN_LOW, fake_hal_audio_gain());
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    CHECK_EQUAL(volume, app_player_status().volume);
    SettingsStore store;
    settings_store_load(&store);
    CHECK_EQUAL(GAIN_LOW, store.settings.gain);
    CHECK_EQUAL(SETTINGS_DEFAULT_DAC_VOLUME, store.settings.dac_volume);
    fake_hal_fail_analog(false);
    tap(KEY_PLAY);
    move_down(2);
    tap(KEY_PLAY);
    CHECK_EQUAL(HAL_AUDIO_GAIN_HIGH, fake_hal_audio_gain());
    settings_store_load(&store);
    CHECK_EQUAL(GAIN_HIGH, store.settings.gain);
}

static void cycle_gain_waits_while_discovery_is_busy(void)
{
    start_app_with_library();
    uint8_t start_volume = app_player_status().volume;
    open_music_entry(MUSIC_ALL_SONGS);
    choose_view_sort(LIBRARY_VIEW_SORT_TITLE);
    DiscoveryScreen *discovery = &app_screens.modules.library.discovery;
    CHECK(discovery->model.count(discovery) > 0);
    discovery->saving_tags = true;
    app_cycle_gain();
    CHECK_EQUAL(HAL_AUDIO_GAIN_LOW, fake_hal_audio_gain());
    CHECK_EQUAL(SCREEN_MODULE_LIBRARY, fake_hal_loaded_module());
    app_go_home(app.now_ms);
    CHECK(!discovery->saving_tags);
    app_cycle_gain();
    CHECK_EQUAL(HAL_AUDIO_GAIN_MEDIUM, fake_hal_audio_gain());
    app_cycle_gain();
    CHECK_EQUAL(HAL_AUDIO_GAIN_HIGH, fake_hal_audio_gain());
    app_cycle_gain();
    CHECK_EQUAL(HAL_AUDIO_GAIN_LOW, fake_hal_audio_gain());
    CHECK_EQUAL(start_volume, app_player_status().volume);

    player_set_wired_steps(&app_player, 2);
    app_cycle_gain();
    app_cycle_gain();
    app_cycle_gain();
    CHECK_EQUAL(HAL_AUDIO_GAIN_LOW, fake_hal_audio_gain());
    CHECK_EQUAL(2, app_player.wired_steps);

    start_app_with_library();
    CHECK(app_use_module(SCREEN_MODULE_LISTENING) != NULL);
    screen_stack_apply(
        &app.stack, screen_action_push(&app_screens.modules.listening.moments.screen), app.now_ms);
    app_cycle_gain();
    CHECK_EQUAL(HAL_AUDIO_GAIN_LOW, fake_hal_audio_gain());
    CHECK_EQUAL(SCREEN_MODULE_LISTENING, fake_hal_loaded_module());

    start_app_with_library();
    open_music_entry(MUSIC_ALL_SONGS);
    choose_view_sort(LIBRARY_VIEW_SORT_TITLE);
    discovery = &app_screens.modules.library.discovery;
    fake_hal_set_microseconds_per_read(2500);
    tap(KEY_PLAY);
    CHECK_EQUAL(DISCOVERY_REQUEST_PLAY, discovery->request);
    app_cycle_gain();
    CHECK_EQUAL(HAL_AUDIO_GAIN_LOW, fake_hal_audio_gain());
    CHECK_EQUAL(SCREEN_MODULE_LIBRARY, fake_hal_loaded_module());
    CHECK_EQUAL(DISCOVERY_REQUEST_PLAY, discovery->request);
    fake_hal_set_microseconds_per_read(0);
    for (int pass = 0; pass < 3000 && !title_is("Now Playing"); pass++) {
        wait_ms(4);
    }
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    app_cycle_gain();
    CHECK_EQUAL(HAL_AUDIO_GAIN_MEDIUM, fake_hal_audio_gain());

    start_app_with_library();
    open_setting(SETTINGS_GAIN_INDEX);
    CHECK(title_is("Gain"));
    app_cycle_gain();
    CHECK_EQUAL(HAL_AUDIO_GAIN_LOW, fake_hal_audio_gain());

    start_app_with_library();
    open_setting(SETTINGS_EQUALIZER_INDEX);
    CHECK(title_is("Equalizer"));
    move_down(2);
    CHECK(app_screens.modules.equalizer.browser.previewing);
    app_cycle_gain();
    CHECK_EQUAL(HAL_AUDIO_GAIN_LOW, fake_hal_audio_gain());
    CHECK(app_screens.modules.equalizer.browser.previewing);
}

static void a_dac_filter_the_player_cannot_apply_is_reported_and_not_saved(void)
{
    start_app_with_library();
    open_setting(SETTINGS_DAC_FILTER_INDEX);
    move_down(DAC_FILTER_NON_OVERSAMPLING);
    fake_hal_fail_analog(true);
    tap(KEY_PLAY);
    CHECK(toast_is("Couldn't change the filter"));
    CHECK_EQUAL(HAL_AUDIO_FILTER_FAST_LOW_LATENCY, fake_hal_audio_filter());
    SettingsStore store;
    settings_store_load(&store);
    CHECK_EQUAL(landscape_settings().dac_filter, store.settings.dac_filter);
}

static void the_dac_filter_applies_on_play_saves_and_returns_after_a_restart(void)
{
    start_app_with_library();
    CHECK_EQUAL(HAL_AUDIO_FILTER_FAST_LOW_LATENCY, fake_hal_audio_filter());
    open_setting(SETTINGS_DAC_FILTER_INDEX);
    CHECK(title_is("DAC filter"));
    move_down(DAC_FILTER_NON_OVERSAMPLING);
    CHECK_EQUAL(HAL_AUDIO_FILTER_FAST_LOW_LATENCY, fake_hal_audio_filter());
    tap(KEY_PLAY);
    CHECK(title_is("Sound"));
    CHECK_EQUAL(HAL_AUDIO_FILTER_NON_OVERSAMPLING, fake_hal_audio_filter());
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(DAC_FILTER_NON_OVERSAMPLING, settings.dac_filter);
    hal_audio_set_filter(HAL_AUDIO_FILTER_FAST_LOW_LATENCY);
    restart_app();
    CHECK_EQUAL(HAL_AUDIO_FILTER_NON_OVERSAMPLING, fake_hal_audio_filter());
}

static void brightness_previews_without_saving_and_back_restores_it(void)
{
    start_app_with_library();
    open_setting(SETTINGS_BRIGHTNESS_INDEX);
    move_down(1);
    CHECK_EQUAL(landscape_settings().brightness + 1, fake_hal_display_brightness());
    SettingsStore store;
    settings_store_load(&store);
    CHECK_EQUAL(landscape_settings().brightness, store.settings.brightness);
    tap(KEY_BACK);
    CHECK_EQUAL(landscape_settings().brightness, fake_hal_display_brightness());
    tap(KEY_PLAY);
    tap(KEY_VOLUME_UP);
    tap(KEY_PLAY);
    restart_app();
    CHECK_EQUAL(landscape_settings().brightness + 1, fake_hal_display_brightness());
}

static void a_failed_brightness_save_restores_the_saved_level(void)
{
    start_app_with_library();
    uint8_t brightness = landscape_settings().brightness;
    open_setting(SETTINGS_BRIGHTNESS_INDEX);
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(brightness + 1, fake_hal_display_brightness());
    fake_hal_fail_internal_writes(SETTINGS_STORE_PATH);
    tap(KEY_PLAY);
    CHECK(title_is("Display & text"));
    CHECK(toast_is(i18n_text(STR_SETTINGS_NOT_SAVED)));
    CHECK_EQUAL(brightness, fake_hal_display_brightness());
    tap(KEY_PLAY);
    CHECK_EQUAL(brightness, fake_hal_display_brightness());
}

static void a_brightness_preview_is_restored_when_settings_cannot_come_back(void)
{
    start_app_with_library();
    open_setting(SETTINGS_BRIGHTNESS_INDEX);
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(landscape_settings().brightness + 1, fake_hal_display_brightness());
    fake_hal_evict_module();
    fake_hal_break_module(SCREEN_MODULE_SETTINGS, true);
    step();
    CHECK(title_is("Home"));
    CHECK_EQUAL(landscape_settings().brightness, fake_hal_display_brightness());
    fake_hal_break_module(SCREEN_MODULE_SETTINGS, false);
}

static void a_brightness_preview_is_restored_through_settings_after_an_overlay(void)
{
    start_app_with_library();
    open_setting(SETTINGS_BRIGHTNESS_INDEX);
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(landscape_settings().brightness + 1, fake_hal_display_brightness());
    fake_hal_load_usb_overlay();
    hold_back();
    CHECK(title_is("Home"));
    CHECK_EQUAL(landscape_settings().brightness, fake_hal_display_brightness());
}

static void leaving_or_stopping_a_brightness_preview_restores_the_saved_level(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    open_setting(SETTINGS_BRIGHTNESS_INDEX);
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(landscape_settings().brightness + 1, fake_hal_display_brightness());
    tap(KEY_MENU);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(landscape_settings().brightness, fake_hal_display_brightness());
    hold_back();
    open_setting(SETTINGS_BRIGHTNESS_INDEX);
    tap(KEY_VOLUME_UP);
    app_stop();
    CHECK_EQUAL(landscape_settings().brightness, fake_hal_display_brightness());
    SettingsStore store;
    settings_store_load(&store);
    CHECK_EQUAL(landscape_settings().brightness, store.settings.brightness);
}

static void preview_brighter_in_quick_settings(bool settings_bound)
{
    start_app_with_library();
    play_first_album_track();
    if (settings_bound) {
        hold_back();
        open_setting(SETTINGS_BRIGHTNESS_INDEX);
        CHECK(title_is("Brightness"));
        tap(KEY_MENU);
        CHECK(title_is("Now Playing"));
    }
    tap(KEY_MENU);
    CHECK(title_is("Quick Settings"));
    move_down(5);
    tap(KEY_PLAY);
    CHECK(title_is("Brightness"));
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(landscape_settings().brightness + 1, fake_hal_display_brightness());
    SettingsStore store;
    settings_store_load(&store);
    CHECK_EQUAL(landscape_settings().brightness, store.settings.brightness);
}

static void quick_settings_brightness_previews_and_back_restores_it(void)
{
    for (int bound = 0; bound < 2; bound++) {
        preview_brighter_in_quick_settings(bound != 0);
        int writes = fake_hal_brightness_writes();
        for (int frame = 0; frame < 5; frame++) {
            wait_ms(40);
        }
        CHECK_EQUAL(writes, fake_hal_brightness_writes());
        CHECK_EQUAL(landscape_settings().brightness + 1, fake_hal_display_brightness());
        int loads = fake_hal_module_loads();
        tap(KEY_BACK);
        CHECK(title_is("Quick Settings"));
        CHECK_EQUAL(landscape_settings().brightness, fake_hal_display_brightness());
        CHECK_EQUAL(loads, fake_hal_module_loads());
    }
}

static void play_keeps_a_quick_settings_brightness_only_once_it_is_saved(void)
{
    preview_brighter_in_quick_settings(false);
    fake_hal_fail_internal_writes(SETTINGS_STORE_PATH);
    tap(KEY_PLAY);
    CHECK(title_is("Quick Settings"));
    CHECK(toast_is(i18n_text(STR_SETTINGS_NOT_SAVED)));
    CHECK_EQUAL(landscape_settings().brightness, fake_hal_display_brightness());
    preview_brighter_in_quick_settings(false);
    tap(KEY_PLAY);
    CHECK(title_is("Quick Settings"));
    CHECK_EQUAL(landscape_settings().brightness + 1, fake_hal_display_brightness());
    restart_app();
    CHECK_EQUAL(landscape_settings().brightness + 1, fake_hal_display_brightness());
}

static void every_way_out_of_a_quick_settings_brightness_preview_restores_the_level(void)
{
    uint8_t saved = landscape_settings().brightness;
    preview_brighter_in_quick_settings(false);
    tap(KEY_MENU);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(saved, fake_hal_display_brightness());
    preview_brighter_in_quick_settings(true);
    hold_back();
    CHECK(title_is("Home"));
    CHECK_EQUAL(saved, fake_hal_display_brightness());
    preview_brighter_in_quick_settings(false);
    app_stop();
    CHECK_EQUAL(saved, fake_hal_display_brightness());
    preview_brighter_in_quick_settings(false);
    hold_power();
    CHECK_EQUAL(saved, fake_hal_display_brightness());
    wait_ms(100);
    CHECK_EQUAL(saved, fake_hal_display_brightness());
    preview_brighter_in_quick_settings(false);
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    tap(KEY_POWER);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(saved, fake_hal_display_brightness());
    preview_brighter_in_quick_settings(false);
    fake_hal_load_usb_overlay();
    hold_back();
    CHECK(title_is("Home"));
    CHECK_EQUAL(saved, fake_hal_display_brightness());
    preview_brighter_in_quick_settings(false);
    fake_hal_evict_module();
    fake_hal_break_module(SCREEN_MODULE_EQUALIZER, true);
    step();
    CHECK(!title_is("Brightness"));
    CHECK_EQUAL(saved, fake_hal_display_brightness());
    fake_hal_break_module(SCREEN_MODULE_EQUALIZER, false);
    SettingsStore store;
    settings_store_load(&store);
    CHECK_EQUAL(saved, store.settings.brightness);
}

static void gain_waits_for_play_and_output_previews_without_restarting_music(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    open_setting(SETTINGS_GAIN_INDEX);
    int plays = fake_hal_audio_play_count();
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(HAL_AUDIO_GAIN_LOW, fake_hal_audio_gain());
    SettingsStore store;
    settings_store_load(&store);
    CHECK_EQUAL(GAIN_LOW, store.settings.gain);
    tap(KEY_BACK);
    CHECK_EQUAL(HAL_AUDIO_GAIN_LOW, fake_hal_audio_gain());
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Output"));
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(HAL_AUDIO_OUTPUT_SINGLE_ENDED, fake_hal_audio_output());
    settings_store_load(&store);
    CHECK_EQUAL(OUTPUT_AUTO, store.settings.output);
    hold_back();
    CHECK_EQUAL(HAL_AUDIO_OUTPUT_AUTO, fake_hal_audio_output());
    CHECK_EQUAL(plays, fake_hal_audio_play_count());
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
}

static void shaping_is_reachable_from_equalizer_and_cancels_when_leaving_the_module(void)
{
    start_app_with_library();
    open_setting(SETTINGS_EQUALIZER_INDEX);
    tap(KEY_VOLUME_DOWN);
    tap(KEY_PLAY);
    CHECK(title_is("Sound shaping"));
    tap(KEY_PLAY);
    tap(KEY_VOLUME_UP);
    CHECK(fake_hal_audio_equalizer().is_parametric);
    CHECK_EQUAL(10, fake_hal_audio_equalizer().parametric.filters[0].gain);
    hold(KEY_BACK);
    CHECK_EQUAL(0, fake_hal_audio_equalizer().band_count);
    CHECK(!fake_hal_audio_equalizer().is_parametric);
    SettingsStore store;
    settings_store_load(&store);
    CHECK_EQUAL(EQUALIZER_OFF, store.settings.equalizer);
}

static void an_equalizer_preset_reaches_the_audio_and_survives_a_restart(void)
{
    start_app_with_library();
    CHECK_EQUAL(0, fake_hal_audio_equalizer().band_count);
    open_setting(SETTINGS_EQUALIZER_INDEX);
    CHECK(title_is("Equalizer"));
    move_down(EQUALIZER_POP);
    tap(KEY_PLAY);
    CHECK(title_is("Sound"));
    HalAudioEqualizer pop = fake_hal_audio_equalizer();
    CHECK_EQUAL(3, pop.band_count);
    CHECK_EQUAL(100, pop.band_hz[0]);
    CHECK_EQUAL(8, pop.gain_half_db[0]);
    CHECK_EQUAL(20480, pop.pre_gain);
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(EQUALIZER_POP, settings.equalizer);
    hal_audio_set_equalizer(&(HalAudioEqualizer){.pre_gain = HAL_AUDIO_UNITY_PRE_GAIN});
    restart_app();
    CHECK_EQUAL(3, fake_hal_audio_equalizer().band_count);
}

static void browsing_equalizer_presets_previews_audio_but_saves_only_on_play(void)
{
    start_app_with_library();
    open_setting(SETTINGS_EQUALIZER_INDEX);
    move_down(EQUALIZER_POP);
    CHECK_EQUAL(3, fake_hal_audio_equalizer().band_count);
    CHECK_EQUAL(8, fake_hal_audio_equalizer().gain_half_db[0]);
    SettingsStore store;
    settings_store_load(&store);
    CHECK_EQUAL(EQUALIZER_OFF, store.settings.equalizer);
    tap(KEY_BACK);
    CHECK(title_is("Sound"));
    CHECK_EQUAL(0, fake_hal_audio_equalizer().band_count);
    tap(KEY_PLAY);
    move_down(EQUALIZER_POP);
    tap(KEY_PLAY);
    CHECK_EQUAL(3, fake_hal_audio_equalizer().band_count);
    settings_store_load(&store);
    CHECK_EQUAL(EQUALIZER_POP, store.settings.equalizer);
}

static void stopping_during_an_equalizer_preview_keeps_the_committed_curve(void)
{
    start_app_with_library();
    open_setting(SETTINGS_EQUALIZER_INDEX);
    move_down(EQUALIZER_POP);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(14336, fake_hal_audio_equalizer().pre_gain);
    Settings before;
    CHECK(saved_settings(&before));
    CHECK_EQUAL(EQUALIZER_POP, before.equalizer);
    app_stop();
    CHECK_EQUAL(20480, fake_hal_audio_equalizer().pre_gain);
    restart_app();
    CHECK_EQUAL(3, fake_hal_audio_equalizer().band_count);
    CHECK_EQUAL(8, fake_hal_audio_equalizer().gain_half_db[0]);
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(EQUALIZER_POP, settings.equalizer);
}

static void leaving_an_equalizer_preview_restores_the_curve_without_interrupting_music(void)
{
    start_app_with_library();
    play_first_album_track();
    fake_hal_audio_set_position(5432);
    PlayerStatus before = app_player_status();
    uint8_t volume = fake_hal_audio_volume();
    int gain = fake_hal_audio_gain();
    int output = fake_hal_audio_output();
    int dac_volume = fake_hal_dac_volume();
    hold_back();
    open_setting(SETTINGS_EQUALIZER_INDEX);
    move_down(EQUALIZER_POP);
    CHECK_EQUAL(3, fake_hal_audio_equalizer().band_count);
    tap(KEY_MENU);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(0, fake_hal_audio_equalizer().band_count);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK_EQUAL(before.track, app_player_status().track);
    CHECK_EQUAL(5432, app_player_status().position_ms);
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    CHECK_EQUAL(gain, fake_hal_audio_gain());
    CHECK_EQUAL(output, fake_hal_audio_output());
    CHECK_EQUAL(dac_volume, fake_hal_dac_volume());
    tap(KEY_MENU);
    CHECK(title_is("Quick Settings"));
    CHECK_EQUAL(0, fake_hal_audio_equalizer().band_count);
    tap(KEY_BACK);
    tap(KEY_BACK);
    CHECK(title_is("Equalizer"));
    move_down(EQUALIZER_POP);
    CHECK_EQUAL(3, fake_hal_audio_equalizer().band_count);
    tap(KEY_MENU);
    CHECK_EQUAL(0, fake_hal_audio_equalizer().band_count);
}

static void home_and_shutdown_discard_uncommitted_equalizer_previews(void)
{
    start_app_with_library();
    open_setting(SETTINGS_EQUALIZER_INDEX);
    move_down(EQUALIZER_POP);
    CHECK_EQUAL(3, fake_hal_audio_equalizer().band_count);
    hold_back();
    CHECK(title_is("Home"));
    CHECK_EQUAL(0, fake_hal_audio_equalizer().band_count);
    restart_app();
    wait_ms(SPLASH_MS);
    open_setting(SETTINGS_EQUALIZER_INDEX);
    move_down(EQUALIZER_POP);
    hold_power();
    CHECK_EQUAL(0, fake_hal_audio_equalizer().band_count);
    SettingsStore store;
    settings_store_load(&store);
    CHECK_EQUAL(EQUALIZER_OFF, store.settings.equalizer);
}

static void preview_pop_from_quick_settings(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_MENU);
    CHECK(title_is("Quick Settings"));
    move_down(6);
    tap(KEY_PLAY);
    CHECK(title_is("Equalizer"));
    move_down(EQUALIZER_POP);
    CHECK_EQUAL(3, fake_hal_audio_equalizer().band_count);
    CHECK_EQUAL(8, fake_hal_audio_equalizer().gain_half_db[0]);
    SettingsStore store;
    settings_store_load(&store);
    CHECK_EQUAL(EQUALIZER_OFF, store.settings.equalizer);
}

static void a_new_parametric_curve_is_reachable_from_both_lists_without_saving_on_open(void)
{
    preview_pop_from_quick_settings();
    move_down(EQUALIZER_PRESET_COUNT - EQUALIZER_POP);
    tap(KEY_PLAY);
    CHECK(title_is("Parametric EQ"));
    CHECK_EQUAL(0, fake_hal_audio_equalizer().band_count);
    tap(KEY_BACK);
    CHECK(title_is("Quick Settings"));
    SettingsStore store;
    settings_store_load(&store);
    CHECK_EQUAL(EQUALIZER_OFF, store.settings.equalizer);
    hold_back();
    open_setting(SETTINGS_EQUALIZER_INDEX);
    tap(KEY_VOLUME_DOWN);
    tap(KEY_VOLUME_DOWN);
    tap(KEY_PLAY);
    CHECK(title_is("Parametric EQ"));
    tap(KEY_PLAY);
    CHECK(fake_hal_audio_equalizer().is_parametric);
    CHECK_EQUAL(1, fake_hal_audio_equalizer().parametric.count);
    tap(KEY_BACK);
    tap(KEY_BACK);
    CHECK(title_is("Sound"));
}

static void compare_a_new_parametric_filter_with_off(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    open_setting(SETTINGS_EQUALIZER_INDEX);
    move_up(2);
    tap(KEY_PLAY);
    CHECK(title_is("Parametric EQ"));
    tap(KEY_PLAY);
    move_down(3);
    tap(KEY_PLAY);
    turn(1);
    CHECK_EQUAL(1, fake_hal_audio_equalizer().parametric.filters[0].gain);
    hold(KEY_PLAY);
    CHECK(strcmp("A \xC2\xB7 Off", app_top_screen()->header_status) == 0);
    CHECK(!fake_hal_audio_equalizer().is_parametric);
    CHECK_EQUAL(0, fake_hal_audio_equalizer().band_count);
}

static void a_new_song_keeps_the_side_that_is_playing(void)
{
    compare_a_new_parametric_filter_with_off();
    PlayerStatus before = app_player_status();
    fake_hal_audio_finish_track();
    wait_ms(100);
    CHECK(app_player_status().track != before.track);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK(title_is("Parametric EQ"));
    CHECK(!fake_hal_audio_equalizer().is_parametric);
    CHECK(strcmp("A \xC2\xB7 Off", app_top_screen()->header_status) == 0);
    hold(KEY_PLAY);
    CHECK(strcmp("B \xC2\xB7 Edited", app_top_screen()->header_status) == 0);
    CHECK_EQUAL(1, fake_hal_audio_equalizer().parametric.filters[0].gain);
    fake_hal_audio_finish_track();
    wait_ms(100);
    CHECK_EQUAL(1, fake_hal_audio_equalizer().parametric.filters[0].gain);
    tap(KEY_BACK);
    CHECK_EQUAL(0, fake_hal_audio_equalizer().parametric.filters[0].gain);
}

static void usb_audio_starts_with_the_kept_curve_after_a_comparison(void)
{
    for (int flips = 1; flips <= 2; flips++) {
        compare_a_new_parametric_filter_with_off();
        if (flips == 2) {
            hold(KEY_PLAY);
        }
        app_save_session();
        CHECK(fake_hal_audio_equalizer().is_parametric);
        CHECK(!fake_hal_audio_equalizer().preview);
        CHECK_EQUAL(1, fake_hal_audio_equalizer().parametric.count);
        CHECK_EQUAL(0, fake_hal_audio_equalizer().parametric.filters[0].gain);
        step();
        CHECK(app_top_screen()->header_status == NULL);
        SettingsStore store;
        settings_store_load(&store);
        CHECK_EQUAL(EQUALIZER_PARAMETRIC, store.settings.equalizer);
    }
}

static void quick_settings_compares_a_highlighted_equalizer_with_the_one_in_use(void)
{
    preview_pop_from_quick_settings();
    hold(KEY_PLAY);
    CHECK(strcmp("A \xC2\xB7 Off", app_top_screen()->header_status) == 0);
    CHECK_EQUAL(0, fake_hal_audio_equalizer().band_count);
    hold(KEY_PLAY);
    CHECK(strcmp("B \xC2\xB7 Pop", app_top_screen()->header_status) == 0);
    CHECK_EQUAL(3, fake_hal_audio_equalizer().band_count);
    hold(KEY_PLAY);
    move_down(1);
    CHECK(app_top_screen()->header_status == NULL);
    CHECK(fake_hal_audio_equalizer().band_count > 0);
    hold(KEY_PLAY);
    tap(KEY_BACK);
    CHECK(title_is("Quick Settings"));
    CHECK_EQUAL(0, fake_hal_audio_equalizer().band_count);
    Settings saved;
    CHECK(!saved_settings(&saved) || saved.equalizer == EQUALIZER_OFF);
}

static void quick_settings_equalizer_previews_end_like_the_settings_ones(void)
{
    preview_pop_from_quick_settings();
    tap(KEY_MENU);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(0, fake_hal_audio_equalizer().band_count);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    preview_pop_from_quick_settings();
    hold_back();
    CHECK(title_is("Home"));
    CHECK_EQUAL(0, fake_hal_audio_equalizer().band_count);
    preview_pop_from_quick_settings();
    app_stop();
    CHECK_EQUAL(0, fake_hal_audio_equalizer().band_count);
    preview_pop_from_quick_settings();
    hold_power();
    CHECK_EQUAL(0, fake_hal_audio_equalizer().band_count);
    preview_pop_from_quick_settings();
    tap(KEY_PLAY);
    CHECK(title_is("Quick Settings"));
    CHECK_EQUAL(3, fake_hal_audio_equalizer().band_count);
    Settings saved;
    CHECK(saved_settings(&saved));
    CHECK_EQUAL(EQUALIZER_POP, saved.equalizer);
}

static void open_quick_equalizer_over_the_settings_browser(int presets)
{
    start_app_with_library();
    SettingsStore store;
    settings_store_load(&store);
    store.settings.long_press_action = 1;
    CHECK(settings_store_save(&store));
    restart_app();
    wait_ms(SPLASH_MS);
    open_setting(SETTINGS_EQUALIZER_INDEX);
    move_down(presets);
    hold(KEY_MENU);
    CHECK(title_is("Quick Settings"));
    move_down(6);
    tap(KEY_PLAY);
    CHECK(title_is("Equalizer"));
}

static void the_quick_settings_list_ends_a_browser_preview_beneath_it(void)
{
    open_quick_equalizer_over_the_settings_browser(EQUALIZER_POP);
    CHECK_EQUAL(0, fake_hal_audio_equalizer().band_count);
    tap(KEY_BACK);
    CHECK(title_is("Quick Settings"));
    CHECK_EQUAL(0, fake_hal_audio_equalizer().band_count);
    hold_back();
    CHECK(title_is("Home"));
    CHECK_EQUAL(0, fake_hal_audio_equalizer().band_count);
}

static void the_browser_beneath_restores_a_preset_kept_in_quick_settings(void)
{
    open_quick_equalizer_over_the_settings_browser(0);
    move_down(EQUALIZER_POP);
    tap(KEY_PLAY);
    CHECK(title_is("Quick Settings"));
    tap(KEY_BACK);
    CHECK(title_is("Equalizer"));
    move_down(1);
    HalAudioEqualizer next = fake_hal_audio_equalizer();
    CHECK(next.band_count != 3 || next.gain_half_db[0] != 8);
    tap(KEY_BACK);
    CHECK_EQUAL(3, fake_hal_audio_equalizer().band_count);
    CHECK_EQUAL(8, fake_hal_audio_equalizer().gain_half_db[0]);
}

static void custom_eq_adjusts_a_band_with_the_volume_keys(void)
{
    start_app_with_library();
    open_setting(SETTINGS_CUSTOM_EQ_INDEX);
    CHECK(title_is("Custom EQ"));
    move_down(5);
    tap(KEY_PLAY);
    tap(KEY_VOLUME_UP);
    tap(KEY_VOLUME_UP);
    tap(KEY_VOLUME_UP);
    tap(KEY_VOLUME_DOWN);
    HalAudioEqualizer custom = fake_hal_audio_equalizer();
    CHECK_EQUAL(1, custom.band_count);
    CHECK_EQUAL(1000, custom.band_hz[0]);
    CHECK_EQUAL(2, custom.gain_half_db[0]);
    tap(KEY_PLAY);
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(EQUALIZER_CUSTOM, settings.equalizer);
    CHECK_EQUAL(2, settings.equalizer_gains[5]);
    CHECK_EQUAL(0, settings.equalizer_gains[1]);
    tap(KEY_BACK);
    CHECK(title_is("Sound"));
}

static void custom_eq_stops_at_ten_decibels(void)
{
    start_app_with_library();
    open_setting(SETTINGS_CUSTOM_EQ_INDEX);
    tap(KEY_PLAY);
    for (int press = 0; press < 24; press++) {
        tap(KEY_VOLUME_DOWN);
    }
    CHECK_EQUAL(-20, fake_hal_audio_equalizer().gain_half_db[0]);
    tap(KEY_PLAY);
    CHECK(title_is("Custom EQ"));
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(-20, settings.equalizer_gains[0]);
}

static void custom_eq_back_discards_the_audible_draft_without_saving_it(void)
{
    start_app_with_library();
    open_setting(SETTINGS_CUSTOM_EQ_INDEX);
    tap(KEY_PLAY);
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(1, fake_hal_audio_equalizer().band_count);
    CHECK_EQUAL(1, fake_hal_audio_equalizer().gain_half_db[0]);
    SettingsStore store;
    settings_store_load(&store);
    CHECK_EQUAL(EQUALIZER_OFF, store.settings.equalizer);
    CHECK_EQUAL(0, store.settings.equalizer_gains[0]);
    tap(KEY_BACK);
    CHECK(title_is("Custom EQ"));
    CHECK_EQUAL(0, fake_hal_audio_equalizer().band_count);
    tap(KEY_PLAY);
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(1, fake_hal_audio_equalizer().band_count);
    hold_back();
    CHECK(title_is("Home"));
    CHECK_EQUAL(0, fake_hal_audio_equalizer().band_count);
    restart_app();
    settings_store_load(&store);
    CHECK_EQUAL(EQUALIZER_OFF, store.settings.equalizer);
    CHECK_EQUAL(0, store.settings.equalizer_gains[0]);
}

static void save_band_five_to_the_second_slot(void)
{
    open_setting(SETTINGS_CUSTOM_EQ_INDEX);
    move_down(5);
    tap(KEY_PLAY);
    for (int press = 0; press < 3; press++) {
        tap(KEY_VOLUME_UP);
    }
    tap(KEY_PLAY);
    move_down(SETTINGS_EQUALIZER_BANDS - 5);
    tap(KEY_PLAY);
    tap(KEY_VOLUME_UP);
    tap(KEY_PLAY);
}

static bool saved_slots(EqualizerSlots *slots)
{
    uint32_t size = 0;
    const uint8_t *bytes = fake_hal_internal_file_bytes(EQUALIZER_SLOTS_PATH, &size);
    return bytes != NULL && equalizer_slots_decode(bytes, size, slots);
}

static void custom_eq_saves_the_curve_into_a_numbered_slot(void)
{
    start_app_with_library();
    save_band_five_to_the_second_slot();
    CHECK(title_is("Custom EQ"));
    EqualizerSlots slots;
    CHECK(saved_slots(&slots));
    CHECK(!equalizer_slots_used(&slots, 0));
    CHECK(equalizer_slots_used(&slots, 1));
    CHECK_EQUAL(3, slots.gains[1][5]);
    CHECK_EQUAL(0, slots.gains[1][4]);
}

static void a_saved_slot_is_listed_after_the_presets_and_restores_its_curve(void)
{
    start_app_with_library();
    save_band_five_to_the_second_slot();
    move_up(SETTINGS_EQUALIZER_BANDS - 5);
    tap(KEY_PLAY);
    tap(KEY_VOLUME_UP);
    tap(KEY_VOLUME_UP);
    tap(KEY_PLAY);
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(5, settings.equalizer_gains[5]);
    tap(KEY_BACK);
    move_up(SETTINGS_CUSTOM_EQ_INDEX - SETTINGS_EQUALIZER_INDEX);
    tap(KEY_PLAY);
    CHECK(title_is("Equalizer"));
    move_down(2);
    tap(KEY_PLAY);
    CHECK(title_is("Custom EQ"));
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(EQUALIZER_CUSTOM, settings.equalizer);
    CHECK_EQUAL(3, settings.equalizer_gains[5]);
    CHECK_EQUAL(3, fake_hal_audio_equalizer().gain_half_db[0]);
    CHECK_EQUAL(1000, fake_hal_audio_equalizer().band_hz[0]);
}

static void a_chosen_slot_opens_its_editor_and_saves_back_into_it(void)
{
    start_app_with_library();
    save_band_five_to_the_second_slot();
    tap(KEY_BACK);
    move_up(SETTINGS_CUSTOM_EQ_INDEX - SETTINGS_EQUALIZER_INDEX);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    CHECK(title_is("Custom EQ"));
    move_down(5);
    tap(KEY_PLAY);
    tap(KEY_VOLUME_UP);
    tap(KEY_PLAY);
    move_down(SETTINGS_EQUALIZER_BANDS - 5);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    EqualizerSlots slots;
    CHECK(saved_slots(&slots));
    CHECK(!equalizer_slots_used(&slots, 0));
    CHECK_EQUAL(4, slots.gains[1][5]);
    tap(KEY_BACK);
    CHECK(title_is("Sound"));
}

static void the_equalizer_row_names_the_matching_slot(void)
{
    fake_hal_reset();
    EqualizerPresets presets = {0};
    int8_t gains[SETTINGS_EQUALIZER_BANDS] = {0};
    gains[5] = 3;
    equalizer_slots_put(&presets.slots, 2, gains);
    equalizer_slots_put(&presets.slots, 5, gains);
    CHECK_EQUAL(2, equalizer_presets_matching_slot(&presets, gains));
    CHECK_EQUAL(EQUALIZER_PRESET_COUNT + 1, equalizer_presets_slot_option(&presets, 5));
    gains[5] = 4;
    CHECK_EQUAL(-1, equalizer_presets_matching_slot(&presets, gains));
    CHECK(strcmp(equalizer_presets_slot_label(2), "Slot 3") == 0);
}

static void quick_settings_loads_a_companion_profile_and_new_starts_from_a_blank_curve(void)
{
    start_app_with_library();
    fake_hal_add_eq_file("Evening.txt", "Preamp: -3.5 dB\n"
                                        "Filter 1: ON LS Fc 90 Hz Gain 2.5 dB Q 0.71\n"
                                        "Filter 2: OFF PK Fc 1000 Hz Gain 4.0 dB Q 1.00\n"
                                        "Filter 3: ON HS Fc 8200 Hz Gain -1.0 dB Q 0.80\n");
    play_first_album_track();
    tap(KEY_MENU);
    move_down(6);
    tap(KEY_PLAY);
    move_down(EQUALIZER_PRESET_COUNT);
    tap(KEY_PLAY);
    CHECK(title_is("Quick Settings"));
    HalAudioEqualizer curve = fake_hal_audio_equalizer();
    CHECK(curve.is_parametric);
    CHECK_EQUAL(2, curve.parametric.count);
    CHECK_EQUAL(-35, curve.parametric.preamp);
    CHECK_EQUAL(25, curve.parametric.filters[0].gain);
    CHECK_EQUAL(8200, curve.parametric.filters[1].hz);
    tap(KEY_PLAY);
    move_down(2);
    tap(KEY_PLAY);
    CHECK(title_is("Parametric EQ"));
    CHECK_EQUAL(2, fake_hal_audio_equalizer().parametric.count);
    tap(KEY_PLAY);
    CHECK_EQUAL(1, fake_hal_audio_equalizer().parametric.count);
    CHECK_EQUAL(0, fake_hal_audio_equalizer().parametric.preamp);
}

static void an_eq_file_is_listed_by_name_and_loaded_on_choosing(void)
{
    start_app_with_library();
    fake_hal_add_eq_file("warm.txt", "GraphicEQ: 20 2; 20000 2\n");
    open_setting(SETTINGS_EQUALIZER_INDEX);
    move_down(EQUALIZER_PRESET_COUNT);
    tap(KEY_PLAY);
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(EQUALIZER_CUSTOM, settings.equalizer);
    for (int band = 0; band < SETTINGS_EQUALIZER_BANDS; band++) {
        CHECK_EQUAL(4, settings.equalizer_gains[band]);
    }
}

static void an_unreadable_eq_file_changes_nothing(void)
{
    start_app_with_library();
    fake_hal_add_eq_file("empty.txt", "no curve here\n");
    open_setting(SETTINGS_EQUALIZER_INDEX);
    move_down(EQUALIZER_PRESET_COUNT);
    tap(KEY_PLAY);
    Settings settings;
    CHECK(saved_settings(&settings) == false || settings.equalizer == EQUALIZER_OFF);
    CHECK_EQUAL(0, fake_hal_audio_equalizer().band_count);
}

static void saved_settings_are_restored_at_start(void)
{
    start_app_with_library();
    open_setting(SETTINGS_BRIGHTNESS_INDEX);
    move_down(2);
    tap(KEY_PLAY);
    restart_app();
    CHECK_EQUAL(landscape_settings().brightness + 2, fake_hal_display_brightness());
}

static void headset_hold_mode_is_applied_at_start_and_after_a_settings_restore(void)
{
    start_app_with_library();
    CHECK(!fake_hal_headset_hold_volume());
    SettingsStore saved = {.settings = landscape_settings()};
    saved.settings.headset_hold_volume = true;
    CHECK(settings_store_save(&saved));
    CHECK(settings_store_save_buttons(&saved, &saved.settings));
    restart_app();
    CHECK(fake_hal_headset_hold_volume());

    saved.settings.headset_hold_volume = false;
    CHECK(settings_store_save(&saved));
    CHECK(settings_store_save_buttons(&saved, &saved.settings));
    app_reload(STR_SETTINGS_RESTORED);
    step();
    CHECK(!fake_hal_headset_hold_volume());
}

static bool selection_is_red(void)
{
    const ThemeMetrics *metrics = &expected_theme()->metrics;
    uint16_t pixel =
        fake_hal_pixel(metrics->padding / 2, metrics->header_height + metrics->row_height / 2);
    return (pixel >> 11) > (pixel & 0x1F);
}

static void the_color_setting_recolors_the_selection_and_is_saved(void)
{
    start_app_with_library();
    Settings chosen = landscape_settings();
    chosen.appearance = APPEARANCE_GRAPHITE;
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&chosen, bytes);
    CHECK(hal_internal_file_write(SETTINGS_STORE_PATH, bytes, sizeof bytes));
    restart_app();
    wait_ms(1000);
    CHECK(!selection_is_red());
    open_setting(SETTINGS_COLOR_INDEX);
    CHECK(title_is("Accent color"));
    move_down(ACCENT_RED);
    tap(KEY_PLAY);
    CHECK(title_is("Display & text"));
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(ACCENT_RED, settings.accent);
    restart_app();
    wait_ms(1000);
    CHECK(title_is("Home"));
    CHECK(selection_is_red());
}

static void open_theme_with_a_saved_graphite_palette(void)
{
    start_app_with_library();
    SettingsStore store;
    settings_store_load(&store);
    store.settings.appearance = APPEARANCE_GRAPHITE;
    CHECK(settings_store_save(&store));
    restart_app();
    wait_ms(SPLASH_MS);
    open_setting(SETTINGS_THEME_INDEX);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Theme"));
}

static void check_theme_header(AppearanceTheme appearance)
{
    Theme theme = *expected_theme();
    default_theme_set_appearance(&theme, appearance);
    Color divider = theme.header_rule ? theme.colors.accent : theme.colors.divider;
    CHECK_EQUAL(divider, fake_hal_pixel(2, theme.metrics.header_height - 1));
}

static void accent_color_previews_and_back_restores_the_saved_selection(void)
{
    open_theme_with_a_saved_graphite_palette();
    tap(KEY_BACK);
    move_down(SETTINGS_COLOR_INDEX - SETTINGS_THEME_INDEX);
    tap(KEY_PLAY);
    tap(KEY_VOLUME_UP);
    wait_ms(SLIDE_DURATION_MS);
    Theme theme = *expected_theme();
    default_theme_set_accent(&theme, ACCENT_RED);
    int y = theme.metrics.header_height + theme.metrics.row_height / 2;
    CHECK_EQUAL(theme_selection_fill(&theme),
                fake_hal_pixel(theme.metrics.padding / 2, y + theme.metrics.row_height));
    SettingsStore store;
    settings_store_load(&store);
    CHECK_EQUAL(ACCENT_BLUE, store.settings.accent);
    tap(KEY_BACK);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    CHECK_EQUAL(theme_selection_fill(expected_theme()),
                fake_hal_pixel(theme.metrics.padding / 2, y));
    tap(KEY_VOLUME_UP);
    tap(KEY_PLAY);
    settings_store_load(&store);
    CHECK_EQUAL(ACCENT_RED, store.settings.accent);
}

static void text_size_previews_without_saving_and_back_restores_the_layout(void)
{
    start_app_with_library();
    open_setting(SETTINGS_TEXT_SIZE_INDEX);
    tap(KEY_VOLUME_UP);
    wait_ms(SLIDE_DURATION_MS);
    Theme theme = *expected_theme();
    default_theme_set_text_size(&theme, TEXT_SIZE_LARGE);
    CHECK_EQUAL(
        theme.colors.background,
        fake_hal_pixel(2, theme.metrics.header_height + 2 * BOARD_THEME.metrics.row_height + 2));
    int y = theme.metrics.header_height + 2 * theme.metrics.row_height + 2;
    CHECK(fake_hal_pixel(2, y) != theme.colors.background);
    SettingsStore store;
    settings_store_load(&store);
    CHECK_EQUAL(TEXT_SIZE_MEDIUM, store.settings.text_size);
    tap(KEY_BACK);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    CHECK_EQUAL(expected_theme()->colors.background, fake_hal_pixel(2, y));
}

static void orientation_previews_and_back_restores_the_display_rotation(void)
{
    start_app_with_library();
    open_setting(SETTINGS_ORIENTATION_INDEX);
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(HAL_DISPLAY_LANDSCAPE_FLIPPED, fake_hal_display_rotation());
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(HAL_DISPLAY_PORTRAIT, fake_hal_display_rotation());
    SettingsStore store;
    settings_store_load(&store);
    CHECK_EQUAL(ORIENTATION_LANDSCAPE, store.settings.orientation);
    tap(KEY_BACK);
    CHECK_EQUAL(HAL_DISPLAY_LANDSCAPE, fake_hal_display_rotation());
    tap(KEY_PLAY);
    move_down(orientation_row(ORIENTATION_PORTRAIT));
    tap(KEY_PLAY);
    settings_store_load(&store);
    CHECK_EQUAL(ORIENTATION_PORTRAIT, store.settings.orientation);
}

static void scrolling_themes_previews_each_palette_without_saving(void)
{
    open_theme_with_a_saved_graphite_palette();
    for (int index = 0; index < APPEARANCE_THEME_COUNT; index++) {
        check_theme_header((AppearanceTheme)index);
        Settings settings;
        CHECK(saved_settings(&settings));
        CHECK_EQUAL(APPEARANCE_GRAPHITE, settings.appearance);
        tap(KEY_VOLUME_UP);
    }
    check_theme_header(APPEARANCE_GRAPHITE);
    tap(KEY_VOLUME_DOWN);
    check_theme_header(APPEARANCE_SLEEVE);
}

static void back_from_a_theme_preview_restores_the_saved_palette(void)
{
    open_theme_with_a_saved_graphite_palette();
    tap(KEY_VOLUME_UP);
    check_theme_header(APPEARANCE_NEON_NOIR);
    tap(KEY_BACK);
    CHECK(title_is("Display & text"));
    check_theme_header(APPEARANCE_GRAPHITE);
    tap(KEY_PLAY);
    CHECK(title_is("Theme"));
    check_theme_header(APPEARANCE_GRAPHITE);
    tap(KEY_BACK);
    tap(KEY_BACK);
    move_up(SETTINGS_THEME_INDEX / SETTINGS_GROUP_ROWS -
            SETTINGS_CUSTOM_EQ_INDEX / SETTINGS_GROUP_ROWS);
    tap(KEY_PLAY);
    move_down(SETTINGS_CUSTOM_EQ_INDEX % SETTINGS_GROUP_ROWS);
    tap(KEY_PLAY);
    CHECK(title_is("Custom EQ"));
    check_theme_header(APPEARANCE_GRAPHITE);
}

static void check_saved_theme_selection(AppearanceTheme appearance)
{
    static const uint8_t NO_PACK[16] = {0};
    static ThemeRuntime saved;
    fake_hal_borrow_module(SCREEN_MODULE_VIEWS);
    theme_runtime_boot(&saved);
    CHECK(saved.stored);
    CHECK_EQUAL(appearance, saved.saved_base);
    CHECK(memcmp(NO_PACK, saved.saved_id, sizeof NO_PACK) == 0);
    CHECK(!saved.active);
    theme_runtime_close(&saved);
}

static void choosing_a_preview_saves_it_and_keeps_it_after_restart(void)
{
    open_theme_with_a_saved_graphite_palette();
    move_down(APPEARANCE_SUNSET);
    tap(KEY_PLAY);
    CHECK(title_is("Display & text"));
    check_saved_theme_selection(APPEARANCE_SUNSET);
    check_theme_header(APPEARANCE_SUNSET);
    restart_app();
    wait_ms(SPLASH_MS);
    check_theme_header(APPEARANCE_SUNSET);
}

static void check_theme_after_boot(AppearanceTheme expected)
{
    restart_app();
    wait_ms(SPLASH_MS);
    CHECK_EQUAL(expected, app_theme()->appearance);
    CHECK_EQUAL(expected == APPEARANCE_SLEEVE, app_theme()->solid_selection);
}

static void a_new_player_starts_in_sleeve_and_a_saved_theme_is_kept(void)
{
    start_app_with_library();
    wait_ms(SPLASH_MS);
    CHECK_EQUAL(APPEARANCE_SLEEVE, app_theme()->appearance);
    for (int saved = 0; saved < APPEARANCE_THEME_COUNT; saved++) {
        SettingsStore store;
        settings_store_load(&store);
        store.settings.appearance = (AppearanceTheme)saved;
        CHECK(settings_store_save(&store));
        check_theme_after_boot((AppearanceTheme)saved);
    }
}

static void a_theme_chosen_in_the_picker_is_kept_over_the_settings_byte(void)
{
    static ThemeRuntime runtime;
    for (int chosen = 0; chosen < APPEARANCE_THEME_COUNT; chosen++) {
        start_app_with_library();
        fake_hal_borrow_module(SCREEN_MODULE_VIEWS);
        theme_runtime_boot(&runtime);
        CHECK(theme_runtime_save(&runtime, chosen));
        theme_runtime_close(&runtime);
        check_theme_after_boot((AppearanceTheme)chosen);
    }
}

static void unreadable_settings_start_in_sleeve(void)
{
    start_app_with_library();
    SettingsStore store;
    settings_store_load(&store);
    store.settings.appearance = APPEARANCE_CLASSIC;
    CHECK(settings_store_save(&store));
    check_theme_after_boot(APPEARANCE_CLASSIC);
    static const uint8_t damaged[SETTINGS_FILE_SIZE] = {1, 2, 3};
    CHECK(hal_internal_file_write(SETTINGS_STORE_PATH, damaged, sizeof damaged));
    check_theme_after_boot(APPEARANCE_SLEEVE);
}

static uint16_t header_probe(void)
{
    return fake_hal_pixel(1, 1);
}

static uint16_t content_probe(void)
{
    return fake_hal_pixel(1, HAL_DISPLAY_HEIGHT - 1);
}

static uint16_t home_card_probe(void)
{
    return fake_hal_pixel(HAL_DISPLAY_WIDTH - 2, HAL_DISPLAY_HEIGHT - 2);
}

static Color sleeve_background(void)
{
    Theme theme = BOARD_THEME;
    default_theme_set_appearance(&theme, APPEARANCE_SLEEVE);
    return theme.colors.background;
}

static void start_sleeve_playback(void)
{
    start_app_with_library();
    wait_ms(SPLASH_MS);
    play_first_album_track();
    CHECK(title_is("Now Playing"));
    wait_ms(SLIDE_DURATION_MS);
}

static void sleeve_colors_now_playing_and_home_from_the_cover(void)
{
    start_sleeve_playback();
    Color ground = content_probe();
    CHECK(ground != sleeve_background());
    CHECK((ground >> 11) > 2 * (ground & 31));
    CHECK_EQUAL(ground, header_probe());
    CHECK_EQUAL(sleeve_background(), app_theme()->colors.background);
    hold_back();
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Home"));
    CHECK_EQUAL(ground, home_card_probe());
    CHECK_EQUAL(sleeve_background(), header_probe());
    CHECK_EQUAL(sleeve_background(), app_theme()->colors.background);
}

static void sleeve_meter_stages_keep_the_theme_and_only_home_is_tinted(void)
{
    static const NowPlayingStyle STYLES[] = {NOW_PLAYING_VU, NOW_PLAYING_SPECTRUM,
                                             NOW_PLAYING_CASSETTE};
    for (int index = 0; index < 3; index++) {
        start_app_with_library();
        SettingsStore store;
        settings_store_load(&store);
        settings_set_now_playing_style(&store.settings, STYLES[index]);
        CHECK(settings_store_save(&store));
        restart_app();
        wait_ms(SPLASH_MS);
        play_first_album_track();
        CHECK(title_is("Now Playing"));
        wait_ms(SLIDE_DURATION_MS);
        CHECK_EQUAL(STYLES[index] != NOW_PLAYING_CASSETTE || BOARD_OPEN_REEL,
                    sleeve_background() == header_probe());
        CHECK_EQUAL(sleeve_background(), app_theme()->colors.background);
        hold_back();
        wait_ms(SLIDE_DURATION_MS);
        CHECK(title_is("Home"));
        CHECK(home_card_probe() != sleeve_background());
        CHECK_EQUAL(sleeve_background(), header_probe());
    }
}

static void other_themes_keep_their_own_ground_on_now_playing(void)
{
    start_app_with_library();
    SettingsStore store;
    settings_store_load(&store);
    store.settings.appearance = APPEARANCE_INSTRUMENT;
    CHECK(settings_store_save(&store));
    restart_app();
    wait_ms(SPLASH_MS);
    play_first_album_track();
    wait_ms(SLIDE_DURATION_MS);
    CHECK_EQUAL(app_theme()->colors.background, content_probe());
}

static void a_new_album_changes_every_sleeve_color_in_one_frame(void)
{
    start_app_with_library();
    wait_ms(SPLASH_MS);
    open_music_entry(MUSIC_ALL_SONGS);
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    wait_ms(SLIDE_DURATION_MS);
    Color ground = content_probe();
    int changes = 0;
    for (int skip = 0; skip < 24 && changes < 2; skip++) {
        chord_tap(KEY_VOLUME_UP);
        for (int pass = 0; pass < 20; pass++) {
            wait_ms(10);
            CHECK_EQUAL(content_probe(), header_probe());
            changes += content_probe() != ground ? 1 : 0;
            ground = content_probe();
        }
    }
    CHECK_EQUAL(2, changes);
}

static void home_takes_the_cover_colors_after_another_screen_was_loaded(void)
{
    start_sleeve_playback();
    Color ground = content_probe();
    hold_back();
    open_setting(SETTINGS_THEME_INDEX);
    cover_tint.record = 0;
    hold_back();
    wait_ms(SLIDE_DURATION_MS + 10);
    CHECK(title_is("Home"));
    CHECK_EQUAL(ground, home_card_probe());
    CHECK_EQUAL(SCREEN_MODULE_PLAYING, (int)fake_hal_loaded_module());
}

static void opening_the_covers_again_forgets_the_last_covers_colors(void)
{
    start_sleeve_playback();
    CHECK(cover_tint.tinted);
    CHECK(cover_tint.record != 0);
    app_stop();
    app_start();
    CHECK(!cover_tint.tinted);
    CHECK_EQUAL(0, cover_tint.record);
}

static void leaving_or_stopping_during_a_preview_keeps_the_saved_palette(void)
{
    open_theme_with_a_saved_graphite_palette();
    tap(KEY_VOLUME_UP);
    check_theme_header(APPEARANCE_NEON_NOIR);
    hold_back();
    CHECK(title_is("Home"));
    check_theme_header(APPEARANCE_GRAPHITE);
    restart_app();
    wait_ms(SPLASH_MS);
    open_setting(SETTINGS_THEME_INDEX);
    tap(KEY_VOLUME_DOWN);
    check_theme_header(APPEARANCE_SLEEVE);
    app_stop();
    restart_app();
    wait_ms(SPLASH_MS);
    check_theme_header(APPEARANCE_GRAPHITE);
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(APPEARANCE_GRAPHITE, settings.appearance);
}

static bool selected_at(int y)
{
    return fake_hal_pixel(expected_theme()->metrics.padding / 2, y) !=
           expected_theme()->colors.background;
}

static void choose_text_size(TextSize size)
{
    open_setting(SETTINGS_TEXT_SIZE_INDEX);
    CHECK(title_is("Text size"));
    move_down((int)size - (int)TEXT_SIZE_MEDIUM);
    move_up((int)TEXT_SIZE_MEDIUM - (int)size);
    tap(KEY_PLAY);
    CHECK(title_is("Display & text"));
    wait_ms(SLIDE_DURATION_MS);
    step();
}

static int highlighted_row_height(void)
{
    const Theme *theme = expected_theme();
    Rect content = theme_content_area(theme);
    int x = content.x + theme->metrics.padding / 2;
    int height = 0;
    for (int y = content.y; y < content.y + content.height; y++) {
        height += fake_hal_pixel(x, y) == theme_selection_fill(theme);
    }
    return height;
}

static void large_text_resizes_the_open_list_at_once_and_is_saved(void)
{
    start_app_with_library();
    choose_text_size(TEXT_SIZE_LARGE);
    CHECK_EQUAL(expected_theme()->metrics.row_height, highlighted_row_height());
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(TEXT_SIZE_LARGE, settings.text_size);
}

static void small_text_resizes_the_open_list_at_once(void)
{
    start_app_with_library();
    choose_text_size(TEXT_SIZE_SMALL);
    CHECK_EQUAL(expected_theme()->metrics.row_height, highlighted_row_height());
}

static void the_text_size_survives_a_restart(void)
{
    start_app_with_library();
    choose_text_size(TEXT_SIZE_LARGE);
    restart_app();
    wait_ms(1000);
    CHECK(title_is("Home"));
    int header = expected_theme()->metrics.header_height;
    int row = expected_theme()->metrics.row_height;
    CHECK(selected_at(header + row - 2));
    CHECK(!selected_at(header + row + 2));
}

static void the_home_menu_fits_its_rows_to_the_new_size_when_shown_again(void)
{
    start_app_with_library();
    choose_text_size(TEXT_SIZE_LARGE);
    tap(KEY_BACK);
    tap(KEY_BACK);
    wait_ms(SLIDE_DURATION_MS);
    step();
    CHECK(title_is("Home"));
    int header = expected_theme()->metrics.header_height;
    int height = expected_theme()->metrics.row_height;
    int rows = theme_content_area(expected_theme()).height / height;
    int row = rows - 1 < HOME_SETTINGS_INDEX ? rows - 1 : HOME_SETTINGS_INDEX;
    CHECK(selected_at(header + row * height + height - 2));
    CHECK(!selected_at(header + (row + 1) * height));
}

static void settle(void);

static void choose_orientation(Orientation orientation)
{
    open_setting(SETTINGS_ORIENTATION_INDEX);
    CHECK(title_is("Orientation"));
    move_down(orientation_row(orientation));
    tap(KEY_PLAY);
    CHECK(title_is("Display & text"));
    wait_ms(SLIDE_DURATION_MS);
    step();
}

static void portrait_down(int times)
{
#if BOARD_INPUT_HAS_WHEEL
    move_down(times);
#else
    for (int count = 0; count < times; count++) {
        tap(KEY_VOLUME_DOWN);
    }
#endif
}

static bool drew_the_bottom_of_a_portrait_screen(void)
{
    return fake_hal_pixel(2, HAL_DISPLAY_LONG_SIDE - 1) != 0;
}

static void the_orientation_setting_is_saved(void)
{
    start_app_with_library();
    CHECK_EQUAL(HAL_DISPLAY_LANDSCAPE, fake_hal_display_rotation());
    choose_orientation(ORIENTATION_PORTRAIT_FLIPPED);
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(ORIENTATION_PORTRAIT_FLIPPED, settings.orientation);
}

static void choosing_portrait_turns_the_screen_and_redraws_it_upright(void)
{
    start_app_with_library();
    choose_orientation(ORIENTATION_PORTRAIT);
    CHECK_EQUAL(HAL_DISPLAY_PORTRAIT, fake_hal_display_rotation());
    CHECK(drew_the_bottom_of_a_portrait_screen());
}

static void the_flipped_portrait_turns_the_panel_the_other_way(void)
{
    start_app_with_library();
    choose_orientation(ORIENTATION_PORTRAIT_FLIPPED);
    CHECK_EQUAL(HAL_DISPLAY_PORTRAIT_FLIPPED, fake_hal_display_rotation());
    CHECK(drew_the_bottom_of_a_portrait_screen());
}

static void choosing_landscape_again_turns_the_screen_back(void)
{
    start_app_with_library();
    choose_orientation(ORIENTATION_PORTRAIT);
    tap(KEY_PLAY);
    CHECK(title_is("Orientation"));
#if BOARD_INPUT_HAS_WHEEL
    move_up(orientation_row(ORIENTATION_PORTRAIT));
#else
    tap(KEY_VOLUME_UP);
    tap(KEY_VOLUME_UP);
#endif
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    step();
    CHECK_EQUAL(HAL_DISPLAY_LANDSCAPE, fake_hal_display_rotation());
}

static bool area_has_color(Rect area, Color color)
{
    for (int y = area.y; y < area.y + area.height; y++) {
        for (int x = area.x; x < area.x + area.width; x++) {
            if (fake_hal_pixel(x, y) == color) {
                return true;
            }
        }
    }
    return false;
}

static void the_screen_starts_in_the_saved_orientation(void)
{
    start_app_with_library();
    choose_orientation(ORIENTATION_PORTRAIT);
    restart_app();
    settle();
    CHECK_EQUAL(HAL_DISPLAY_PORTRAIT, fake_hal_display_rotation());
    CHECK(drew_the_bottom_of_a_portrait_screen());
}

static void portrait_lists_put_their_title_on_the_one_header_line_after_the_logo(void)
{
    start_app_with_library();
    choose_orientation(ORIENTATION_PORTRAIT);
    hold_back();
    wait_ms(SLIDE_DURATION_MS);
    step();
    Theme theme = *expected_theme();
    default_theme_set_orientation(&theme, ORIENTATION_PORTRAIT);
    CHECK(fake_hal_pixel(HAL_DISPLAY_SHORT_SIDE - 1, theme.metrics.header_height - 1) ==
          (theme.header_rule ? theme.colors.accent : theme.colors.divider));
    tap(KEY_VOLUME_DOWN);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    step();
    CHECK(title_is("Music"));
    CHECK(fake_hal_pixel(HAL_DISPLAY_SHORT_SIDE - 1, theme.metrics.header_height - 1) ==
          (theme.header_rule ? theme.colors.accent : theme.colors.divider));
    Rect logo = app_status_item_area(STATUS_BAR_LOGO);
    Rect title = app_header_title_area();
    CHECK_EQUAL(theme.metrics.padding, logo.x);
    CHECK(title.x >= logo.x + logo.width + theme.metrics.padding);
    CHECK(area_has_color(title, theme.colors.header_text));
}

static void in_portrait_the_volume_down_key_moves_down_the_list(void)
{
    start_app_with_library();
    choose_orientation(ORIENTATION_PORTRAIT);
    portrait_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Cover Flow"));
}

static void in_the_flipped_portrait_the_rocker_keeps_its_landscape_direction(void)
{
    start_app_with_library();
    choose_orientation(ORIENTATION_PORTRAIT_FLIPPED);
    tap(KEY_VOLUME_DOWN);
    tap(KEY_PLAY);
    CHECK(title_is("Text size"));
}

static void the_flipped_landscape_turns_the_panel_and_is_saved(void)
{
    start_app_with_library();
    choose_orientation(ORIENTATION_LANDSCAPE_FLIPPED);
    CHECK_EQUAL(HAL_DISPLAY_LANDSCAPE_FLIPPED, fake_hal_display_rotation());
    CHECK(fake_hal_pixel(HAL_DISPLAY_LONG_SIDE - 1, 2) != 0);
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(ORIENTATION_LANDSCAPE_FLIPPED, settings.orientation);
    restart_app();
    settle();
    CHECK_EQUAL(HAL_DISPLAY_LANDSCAPE_FLIPPED, fake_hal_display_rotation());
}

static void in_the_flipped_landscape_the_right_volume_key_still_moves_down_the_list(void)
{
    start_app_with_library();
    choose_orientation(ORIENTATION_LANDSCAPE_FLIPPED);
#if BOARD_INPUT_HAS_WHEEL
    move_down(1);
#else
    tap(KEY_VOLUME_DOWN);
#endif
    tap(KEY_PLAY);
    CHECK(title_is("Player style"));
}

static void in_the_flipped_landscape_the_right_volume_key_is_louder_on_now_playing(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    wait_ms(SLIDE_DURATION_MS);
    choose_orientation(ORIENTATION_LANDSCAPE_FLIPPED);
    tap(KEY_MENU);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Now Playing"));
    uint8_t volume = fake_hal_audio_volume();
    tap(BOARD_INPUT_HAS_WHEEL ? KEY_VOLUME_UP : KEY_VOLUME_DOWN);
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
}

static void a_key_held_across_the_turn_keeps_the_direction_it_started_with(void)
{
    if (BOARD_INPUT_HAS_WHEEL) {
        return;
    }
    start_app_with_library();
    choose_orientation(ORIENTATION_PORTRAIT);
    fake_hal_queue_transition(KEY_VOLUME_DOWN, true, now_ms);
    now_ms += KEY_HOLD_MS;
    step();
    fake_hal_queue_transition(KEY_VOLUME_DOWN, false, now_ms);
    now_ms += 10;
    step();
    tap(KEY_PLAY);
    CHECK(title_is("Cover Flow"));
}

static int portrait_home_rows(const Theme *theme)
{
    int room = (theme_content_area(theme).height - BOARD_LAYOUT.home_art_min_height) /
               theme->metrics.row_height;
    return room < HOME_SETTINGS_INDEX + 1 ? room : HOME_SETTINGS_INDEX + 1;
}

static void home_puts_the_album_art_above_the_menu_in_portrait(void)
{
    start_app_with_library();
    choose_orientation(ORIENTATION_PORTRAIT);
    hold_back();
    settle();
    Theme theme = *expected_theme();
    default_theme_set_orientation(&theme, ORIENTATION_PORTRAIT);
    int list_top =
        theme.metrics.screen_height - portrait_home_rows(&theme) * theme.metrics.row_height;
    int cover_middle = theme.metrics.header_height + 8 + COVER_FULL_SIZE / 2;
    CHECK_EQUAL(RED_COVER, fake_hal_pixel(HAL_DISPLAY_SHORT_SIDE / 2, cover_middle));
    CHECK(cover_tint_shown(app_theme(), &app_covers));
    CHECK_EQUAL(cover_tint.colors.divider, fake_hal_pixel(2, list_top - 1));
}

static void now_playing_centres_the_cover_under_the_status_row_in_portrait(void)
{
    start_app_with_library();
    choose_orientation(ORIENTATION_PORTRAIT);
    hold_back();
    tap(KEY_VOLUME_DOWN);
    tap(KEY_PLAY);
    portrait_down(music_row(MUSIC_ALBUMS));
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    step();
    CHECK(title_is("Now Playing"));
    Rect art = now_playing_frame(app_theme(), false).art;
    CHECK_EQUAL(0xF800, fake_hal_pixel(HAL_DISPLAY_SHORT_SIDE / 2, art.y + art.height / 2));
    CHECK(fake_hal_pixel(2, art.y + art.height / 2) != RED_COVER);
}

static void cover_flow_stacks_the_albums_in_portrait(void)
{
    start_app_with_library();
    choose_orientation(ORIENTATION_PORTRAIT);
    hold_back();
    tap(KEY_VOLUME_DOWN);
    tap(KEY_PLAY);
    portrait_down(music_row(MUSIC_COVER_FLOW));
    tap(KEY_PLAY);
    settle();
    CHECK(title_is("Cover Flow"));
    const CoverHeroLayout *hero = &BOARD_COVER_LAYOUT.cover_hero[0];
    CHECK_EQUAL(BLUE_COVER, fake_hal_pixel(hero->still, hero->middle));
    CHECK_EQUAL(BLUE_COVER, fake_hal_pixel(hero->still, hero->middle + hero->size / 2 - 4));
    portrait_down(1);
    settle();
    CHECK_EQUAL(RED_COVER, fake_hal_pixel(hero->still, hero->middle));
}

static void portrait_cover_flow_runs_left_to_right_when_chosen(void)
{
    start_app_with_library();
    choose_orientation(ORIENTATION_PORTRAIT);
    CHECK(!app_theme()->covers_across);
    portrait_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Cover Flow"));
    portrait_down(1);
    tap(KEY_PLAY);
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK(settings.covers_across);
    CHECK(app_theme()->covers_across);
    hold_back();
    tap(KEY_VOLUME_DOWN);
    tap(KEY_PLAY);
    portrait_down(music_row(MUSIC_COVER_FLOW));
    tap(KEY_PLAY);
    settle();
    CHECK(title_is("Cover Flow"));
    const CoverHeroLayout *hero = &BOARD_COVER_LAYOUT.cover_hero[1];
    CHECK_EQUAL(BLUE_COVER, fake_hal_pixel(hero->middle, hero->still));
    CHECK_EQUAL(BLUE_COVER, fake_hal_pixel(hero->middle + hero->size / 2 - 4, hero->still));
    restart_app();
    CHECK(app_theme()->covers_across);
}

static void hold_play_and_power(void)
{
    fake_hal_queue_transition(KEY_PLAY, true, now_ms);
    fake_hal_queue_transition(KEY_POWER, true, now_ms + 40);
    for (int index = 0; index < 24; index++) {
        now_ms += 50;
        step();
    }
    fake_hal_queue_transition(KEY_PLAY, false, now_ms);
    fake_hal_queue_transition(KEY_POWER, false, now_ms + 20);
    now_ms += 30;
    step();
}

static void play_on_now_playing(void)
{
    start_app_with_library();
    play_first_album_track();
    CHECK(title_is("Now Playing"));
}

static void press_key(Key key)
{
    fake_hal_queue_transition(key, true, now_ms);
    now_ms += 40;
    step();
}

static void release_key(Key key)
{
    fake_hal_queue_transition(key, false, now_ms);
    now_ms += 40;
    step();
}

static void keep_holding(uint32_t duration_ms)
{
    for (uint32_t elapsed = 0; elapsed < duration_ms; elapsed += 50) {
        now_ms += 50;
        step();
    }
}

static void chord_tap(Key volume)
{
    press_key(KEY_PLAY);
    tap(volume);
    release_key(KEY_PLAY);
}

static void chord_hold(Key volume, uint32_t duration_ms)
{
    press_key(KEY_PLAY);
    press_key(volume);
    keep_holding(duration_ms);
    release_key(volume);
    release_key(KEY_PLAY);
}

static void menu_chord_tap(Key volume)
{
    press_key(KEY_MENU);
    tap(volume);
    release_key(KEY_MENU);
}

static void menu_chord_hold(Key volume, uint32_t duration_ms)
{
    press_key(KEY_MENU);
    press_key(volume);
    keep_holding(duration_ms);
    release_key(volume);
    release_key(KEY_MENU);
}

static void holding_play_and_tapping_volume_skips_tracks_with_a_toast(void)
{
    play_on_now_playing();
    uint8_t volume = fake_hal_audio_volume();
    chord_tap(KEY_VOLUME_UP);
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    CHECK(toast_is("Next track"));
    wait_ms(TOAST_DURATION_MS + 100);
    chord_tap(KEY_VOLUME_DOWN);
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    CHECK(toast_is("Previous track"));
    CHECK_EQUAL(volume, fake_hal_audio_volume());
}

static void releasing_play_after_a_chord_does_not_pause(void)
{
    play_on_now_playing();
    chord_tap(KEY_VOLUME_UP);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    chord_hold(KEY_VOLUME_UP, 1000);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
}

enum {
    SCRUB_LONG_PRESS_MS = 600
};

typedef struct ScrubHold {
    int seeks_during;
    int seeks_after;
    uint32_t held_ms;
} ScrubHold;

static ScrubHold menu_scrub_held(Key volume, uint32_t pace_ms, uint32_t hold_ms)
{
    press_key(KEY_MENU);
    fake_hal_queue_transition(volume, true, now_ms);
    uint32_t pressed_ms = now_ms;
    int seeks = fake_hal_audio_seek_count();
    while (now_ms - pressed_ms < hold_ms) {
        now_ms += pace_ms;
        step();
    }
    ScrubHold hold = {.seeks_during = fake_hal_audio_seek_count() - seeks,
                      .held_ms = now_ms - pressed_ms - SCRUB_LONG_PRESS_MS};
    fake_hal_queue_transition(volume, false, now_ms);
    now_ms += pace_ms;
    step();
    keep_holding(500);
    release_key(KEY_MENU);
    hold.seeks_after = fake_hal_audio_seek_count() - seeks - hold.seeks_during;
    return hold;
}

static bool scrub_moved_within(uint32_t moved, ScrubHold hold, uint32_t pace_ms)
{
    uint32_t duration = app_player_status().duration_ms;
    uint32_t least = now_playing_scrub_distance(duration, hold.held_ms - pace_ms - 120);
    uint32_t most = now_playing_scrub_distance(duration, hold.held_ms + 10);
    return hold.seeks_during == 0 && hold.seeks_after == 1 && moved >= least && moved <= most;
}

static void menu_scrub_forward_at_pace(uint32_t pace_ms)
{
    fake_hal_audio_set_position(0);
    step();
    ScrubHold hold = menu_scrub_held(KEY_VOLUME_UP, pace_ms, 2600);
    CHECK(hold.held_ms >= 2000 && hold.held_ms < 2000 + pace_ms);
    CHECK(scrub_moved_within(fake_hal_audio_last_seek(), hold, pace_ms));
}

static void holding_menu_and_volume_previews_then_seeks_once_on_release(void)
{
    play_on_now_playing();
    uint8_t volume = fake_hal_audio_volume();
    CHECK_EQUAL(PLAYING_POSITION_MS, app_player_status().duration_ms);
    menu_scrub_forward_at_pace(10);
    menu_scrub_forward_at_pace(35);
    CHECK(fake_hal_audio_last_seek() >= 9000 + 9500);
    fake_hal_audio_set_position(50000);
    step();
    ScrubHold back = menu_scrub_held(KEY_VOLUME_DOWN, 10, 1600);
    CHECK(scrub_moved_within(50000 - fake_hal_audio_last_seek(), back, 10));
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK(app_toast_text() == NULL);
    CHECK(title_is("Now Playing"));
}

static void a_menu_preview_stops_at_the_start_of_the_track(void)
{
    play_on_now_playing();
    fake_hal_audio_set_position(PLAYING_POSITION_MS - 5000);
    step();
    ScrubHold hold = menu_scrub_held(KEY_VOLUME_DOWN, 10, 600 + 4000);
    CHECK_EQUAL(1, hold.seeks_after);
    CHECK_EQUAL(0, fake_hal_audio_last_seek());
    CHECK(playing_path_is(HELLS_BELLS_PATH));
}

static void a_menu_preview_stops_a_second_before_the_end_of_the_track(void)
{
    play_on_now_playing();
    fake_hal_audio_set_position(PLAYING_POSITION_MS - 20000);
    step();
    ScrubHold hold = menu_scrub_held(KEY_VOLUME_UP, 10, 600 + 4000);
    CHECK_EQUAL(1, hold.seeks_after);
    CHECK_EQUAL(PLAYING_POSITION_MS - 1000, fake_hal_audio_last_seek());
    fake_hal_audio_set_position(PLAYING_POSITION_MS - 3000);
    step();
    menu_chord_tap(KEY_VOLUME_UP);
    CHECK_EQUAL(PLAYING_POSITION_MS - 1000, fake_hal_audio_last_seek());
    fake_hal_audio_set_position(PLAYING_POSITION_MS - 500);
    step();
    int seeks = fake_hal_audio_seek_count();
    menu_chord_tap(KEY_VOLUME_UP);
    CHECK_EQUAL(seeks, fake_hal_audio_seek_count());
    CHECK(playing_path_is(HELLS_BELLS_PATH));
}

static void a_menu_preview_commits_the_last_target_shown(void)
{
    play_on_now_playing();
    fake_hal_audio_set_position(0);
    step();
    press_key(KEY_MENU);
    fake_hal_queue_transition(KEY_VOLUME_UP, true, now_ms);
    uint32_t pressed_ms = now_ms;
    while (now_ms - pressed_ms < 2600) {
        now_ms += 10;
        step();
    }
    uint32_t duration = app_player_status().duration_ms;
    uint32_t shown_most = now_playing_scrub_distance(duration, now_ms - pressed_ms - 600 + 10);
    now_ms += 400;
    fake_hal_queue_transition(KEY_VOLUME_UP, false, now_ms);
    step();
    release_key(KEY_MENU);
    CHECK(fake_hal_audio_last_seek() <= shown_most);
    CHECK(fake_hal_audio_last_seek() + 2000 <= now_playing_scrub_distance(duration, 2400));
}

static int menu_preview_cancelled_by(Key key, bool menu_first)
{
    Key volume = key == KEY_POWER ? KEY_VOLUME_DOWN : KEY_VOLUME_UP;
    fake_hal_audio_set_position(20000);
    step();
    int seeks = fake_hal_audio_seek_count();
    press_key(KEY_MENU);
    press_key(volume);
    keep_holding(1500);
    if (menu_first) {
        release_key(KEY_MENU);
    }
    press_key(key);
    keep_holding(100);
    release_key(volume);
    keep_holding(300);
    release_key(key);
    keep_holding(300);
    if (!menu_first) {
        release_key(KEY_MENU);
    }
    wait_ms(SLIDE_DURATION_MS);
    return fake_hal_audio_seek_count() - seeks;
}

static int menu_preview_with_back_under_menu(void)
{
    return menu_preview_cancelled_by(KEY_BACK, false);
}

static void back_or_play_during_a_menu_preview_cancels_it_and_does_nothing_else(void)
{
    play_on_now_playing();
    CHECK_EQUAL(0, menu_preview_cancelled_by(KEY_PLAY, false));
    CHECK(title_is("Now Playing"));
    CHECK(fake_hal_audio_queued_path() != NULL);
    CHECK_EQUAL(0, menu_preview_cancelled_by(KEY_PLAY, true));
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(0, menu_preview_cancelled_by(KEY_BACK, true));
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(1, menu_preview_with_back_under_menu());
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK(playing_path_is(HELLS_BELLS_PATH));
}

static int menu_preview_with_play_after_release(uint32_t play_ms)
{
    fake_hal_audio_set_position(20000);
    step();
    int seeks = fake_hal_audio_seek_count();
    press_key(KEY_MENU);
    press_key(KEY_VOLUME_UP);
    keep_holding(1500);
    fake_hal_queue_transition(KEY_PLAY, true, now_ms);
    now_ms += 20;
    step();
    fake_hal_queue_transition(KEY_VOLUME_UP, false, now_ms);
    uint32_t released_ms = now_ms;
    while (now_ms - released_ms < play_ms) {
        now_ms += 10;
        step();
    }
    fake_hal_queue_transition(KEY_PLAY, false, now_ms);
    now_ms += 10;
    step();
    keep_holding(400);
    release_key(KEY_MENU);
    wait_ms(SLIDE_DURATION_MS);
    return fake_hal_audio_seek_count() - seeks;
}

static void a_play_cancel_needs_play_held_a_quarter_second_after_volume(void)
{
    play_on_now_playing();
    CHECK_EQUAL(1, menu_preview_with_play_after_release(80));
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(1, menu_preview_with_play_after_release(200));
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(0, menu_preview_with_play_after_release(400));
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
}

static void play_and_power_after_a_menu_preview_leave_no_stuck_volume_key(void)
{
    play_on_now_playing();
    fake_hal_audio_set_position(20000);
    step();
    int seeks = fake_hal_audio_seek_count();
    press_key(KEY_MENU);
    press_key(KEY_VOLUME_UP);
    keep_holding(1500);
    fake_hal_queue_transition(KEY_PLAY, true, now_ms);
    now_ms += 20;
    step();
    fake_hal_queue_transition(KEY_VOLUME_UP, false, now_ms);
    now_ms += 40;
    step();
    fake_hal_queue_transition(KEY_POWER, true, now_ms);
    now_ms += 40;
    step();
    release_key(KEY_POWER);
    release_key(KEY_MENU);
    release_key(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(seeks, fake_hal_audio_seek_count());
    uint8_t volume = fake_hal_audio_volume();
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
    menu_chord_tap(KEY_VOLUME_UP);
    CHECK_EQUAL(seeks + 1, fake_hal_audio_seek_count());
}

static void ladder_samples(uint16_t reading, int count, int per_step)
{
    for (int sample = 0; sample < count; sample++) {
        fake_hal_queue_reading_sample(reading, now_ms);
        now_ms += 5;
        if ((sample + 1) % per_step == 0) {
            step();
        }
    }
    step();
}

static void a_menu_tap_held_back_past_the_long_press_by_the_play_band_is_a_tap(void)
{
    play_on_now_playing();
    app_settings.settings.button_actions[PLAYBACK_MENU_HOLD] = BUTTON_ACTION_HOME;
    app_use_screen_key_behaviors();
    fake_hal_audio_set_position(20000);
    step();
    int seeks = fake_hal_audio_seek_count();
    press_key(KEY_MENU);
    ladder_samples(122, 8, 8);
    uint32_t pressed_ms = now_ms - 40;
    while (now_ms - pressed_ms < 550) {
        now_ms += 10;
        step();
    }
    ladder_samples(250, 20, 2);
    ladder_samples(365, 8, 8);
    keep_holding(300);
    release_key(KEY_MENU);
    wait_ms(SLIDE_DURATION_MS);
    CHECK_EQUAL(seeks + 1, fake_hal_audio_seek_count());
    CHECK_EQUAL(30000, fake_hal_audio_last_seek());
    CHECK(title_is("Now Playing"));
}

static uint32_t menu_preview_then_batch(bool whole_tap)
{
    fake_hal_audio_set_position(0);
    step();
    press_key(KEY_MENU);
    press_key(KEY_VOLUME_UP);
    keep_holding(1600);
    uint32_t at = now_ms;
    fake_hal_queue_transition(KEY_VOLUME_UP, false, at);
    fake_hal_queue_transition(KEY_VOLUME_UP, true, at + 20);
    if (whole_tap) {
        fake_hal_queue_transition(KEY_VOLUME_UP, false, at + 40);
    }
    now_ms = at + 60;
    step();
    return fake_hal_audio_last_seek();
}

static void a_new_volume_press_in_the_same_pass_starts_a_new_preview(void)
{
    play_on_now_playing();
    int seeks = fake_hal_audio_seek_count();
    uint32_t first = menu_preview_then_batch(false);
    CHECK_EQUAL(seeks + 1, fake_hal_audio_seek_count());
    CHECK(first > 0);
    fake_hal_audio_set_position(first);
    keep_holding(1000);
    release_key(KEY_VOLUME_UP);
    release_key(KEY_MENU);
    CHECK_EQUAL(seeks + 2, fake_hal_audio_seek_count());
    CHECK(fake_hal_audio_last_seek() > first);
}

static void a_whole_tap_in_the_same_pass_follows_the_preview_it_ends(void)
{
    play_on_now_playing();
    int seeks = fake_hal_audio_seek_count();
    menu_preview_then_batch(true);
    release_key(KEY_MENU);
    CHECK_EQUAL(seeks + 2, fake_hal_audio_seek_count());
    CHECK(fake_hal_audio_last_seek() > 10000);
}

static void a_cable_plugged_during_a_menu_preview_cancels_it(void)
{
    play_on_now_playing();
    fake_hal_set_cable(false);
    fake_hal_audio_set_position(20000);
    step();
    int seeks = fake_hal_audio_seek_count();
    press_key(KEY_MENU);
    press_key(KEY_VOLUME_UP);
    keep_holding(1500);
    fake_hal_set_cable(true);
    now_ms += 20;
    step();
    release_key(KEY_VOLUME_UP);
    release_key(KEY_MENU);
    CHECK_EQUAL(seeks, fake_hal_audio_seek_count());
}

static void release_as_the_sleep_timer_runs_out(uint32_t after_ms)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    open_setting(SETTINGS_SLEEP_INDEX);
    move_down(1);
    tap(KEY_PLAY);
    uint32_t set_ms = now_ms;
    tap(KEY_MENU);
    wait_ms(SLIDE_DURATION_MS);
    while (now_ms - set_ms < FIFTEEN_MINUTES_MS - 3000) {
        wait_ms(500);
    }
    if (!fake_hal_display_on()) {
        tap(KEY_POWER);
    }
    int seeks = fake_hal_audio_seek_count();
    press_key(KEY_MENU);
    press_key(KEY_VOLUME_UP);
    while (fake_hal_audio_sleep_remaining() > 10) {
        now_ms += 10;
        step();
    }
    for (uint32_t waited = 0; waited < after_ms; waited += 10) {
        now_ms += 10;
        step();
    }
    CHECK_EQUAL(0, fake_hal_power_off_count());
    fake_hal_queue_transition(KEY_VOLUME_UP, false, now_ms + 10);
    now_ms += 10;
    step();
    release_key(KEY_MENU);
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(seeks, fake_hal_audio_seek_count());
    CHECK_EQUAL(1, fake_hal_power_off_count());
}

static void a_release_as_the_sleep_timer_runs_out_does_not_seek(void)
{
    release_as_the_sleep_timer_runs_out(0);
    release_as_the_sleep_timer_runs_out(300);
}

static void power_during_a_menu_preview_cancels_it_and_turns_the_screen_off(void)
{
    play_on_now_playing();
    fake_hal_audio_set_position(20000);
    step();
    int seeks = fake_hal_audio_seek_count();
    press_key(KEY_MENU);
    press_key(KEY_VOLUME_DOWN);
    keep_holding(1500);
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    keep_holding(300);
    release_key(KEY_VOLUME_DOWN);
    keep_holding(300);
    release_key(KEY_MENU);
    CHECK_EQUAL(seeks, fake_hal_audio_seek_count());
    CHECK(!fake_hal_display_on());
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
}

static void a_menu_preview_keeps_the_screen_awake(void)
{
    play_on_now_playing();
    Settings defaults = landscape_settings();
    uint32_t timeout = settings_screen_timeout_ms(&defaults);
    fake_hal_audio_set_position(0);
    step();
    ScrubHold hold = menu_scrub_held(KEY_VOLUME_UP, 50, timeout + 2000);
    CHECK(fake_hal_display_on());
    CHECK_EQUAL(1, hold.seeks_after);
}

static void a_usb_session_during_a_menu_preview_cancels_it(void)
{
    play_on_now_playing();
    fake_hal_audio_set_position(20000);
    step();
    int seeks = fake_hal_audio_seek_count();
    press_key(KEY_MENU);
    press_key(KEY_VOLUME_UP);
    keep_holding(1500);
    app_resume_after_usb();
    keep_holding(300);
    release_key(KEY_VOLUME_UP);
    release_key(KEY_MENU);
    CHECK_EQUAL(seeks, fake_hal_audio_seek_count());
}

static void the_sleep_timer_wins_over_a_pending_menu_preview(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    open_setting(SETTINGS_SLEEP_INDEX);
    move_down(1);
    tap(KEY_PLAY);
    uint32_t set_ms = now_ms;
    tap(KEY_MENU);
    wait_ms(SLIDE_DURATION_MS);
    while (now_ms - set_ms < FIFTEEN_MINUTES_MS - 3000) {
        wait_ms(500);
    }
    if (!fake_hal_display_on()) {
        tap(KEY_POWER);
    }
    CHECK(fake_hal_audio_sleep_remaining() <= 3000);
    CHECK(title_is("Now Playing"));
    int seeks = fake_hal_audio_seek_count();
    press_key(KEY_MENU);
    press_key(KEY_VOLUME_UP);
    keep_holding(3500 + GOODBYE_MS);
    release_key(KEY_VOLUME_UP);
    release_key(KEY_MENU);
    CHECK_EQUAL(seeks, fake_hal_audio_seek_count());
    CHECK_EQUAL(1, fake_hal_power_off_count());
}

static void a_menu_hold_with_the_screen_off_rewinds_in_steps(void)
{
    play_on_now_playing();
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    fake_hal_audio_set_position(40000);
    step();
    ScrubHold hold = menu_scrub_held(KEY_VOLUME_DOWN, 10, 2600);
    CHECK(hold.seeks_during > 1);
    CHECK_EQUAL(0, hold.seeks_after);
    CHECK_EQUAL(0, fake_hal_audio_last_seek());
    CHECK(!fake_hal_display_on());
}

static void a_menu_preview_ends_when_the_next_track_begins(void)
{
    play_on_now_playing();
    CHECK(fake_hal_audio_queued_path() != NULL);
    fake_hal_audio_set_position(20000);
    step();
    int seeks = fake_hal_audio_seek_count();
    press_key(KEY_MENU);
    press_key(KEY_VOLUME_UP);
    keep_holding(1000);
    CHECK(fake_hal_audio_queued_path() != NULL);
    fake_hal_audio_finish_track();
    keep_holding(1000);
    release_key(KEY_VOLUME_UP);
    keep_holding(500);
    release_key(KEY_MENU);
    CHECK_EQUAL(seeks, fake_hal_audio_seek_count());
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    CHECK(title_is("Now Playing"));
}

static void a_menu_hold_let_go_before_the_long_press_moves_ten_seconds(void)
{
    play_on_now_playing();
    fake_hal_audio_set_position(20000);
    step();
    int seeks = fake_hal_audio_seek_count();
    press_key(KEY_MENU);
    press_key(KEY_VOLUME_UP);
    keep_holding(400);
    release_key(KEY_VOLUME_UP);
    keep_holding(400);
    release_key(KEY_MENU);
    CHECK_EQUAL(seeks + 1, fake_hal_audio_seek_count());
    CHECK_EQUAL(30000, fake_hal_audio_last_seek());
}

static void a_menu_tap_as_the_next_track_begins_seeks_within_the_track_that_plays(void)
{
    int on_next = 0;
    for (int reads = 1; reads <= 30; reads++) {
        play_on_now_playing();
        fake_hal_audio_set_position(40000);
        step();
        uint32_t first = fake_hal_audio_token();
        press_key(KEY_MENU);
        press_key(KEY_VOLUME_UP);
        fake_hal_audio_finish_track_after_reads(reads);
        release_key(KEY_VOLUME_UP);
        fake_hal_audio_finish_track_after_reads(0);
        release_key(KEY_MENU);
        bool next = fake_hal_audio_last_seek_token() != first;
        CHECK_EQUAL(next ? 10000u : 50000u, fake_hal_audio_last_seek());
        on_next += next ? 1 : 0;
    }
    CHECK(on_next > 0 && on_next < 30);
}

static void holding_menu_and_tapping_volume_moves_ten_seconds_each_way(void)
{
    play_on_now_playing();
    fake_hal_audio_set_position(PLAYING_POSITION_MS / 2);
    step();
    uint8_t volume = fake_hal_audio_volume();
    int seeks = fake_hal_audio_seek_count();
    menu_chord_tap(KEY_VOLUME_UP);
    CHECK_EQUAL(seeks + 1, fake_hal_audio_seek_count());
    CHECK_EQUAL(PLAYING_POSITION_MS / 2 + 10000, fake_hal_audio_last_seek());
    fake_hal_audio_set_position(PLAYING_POSITION_MS / 2);
    step();
    menu_chord_tap(KEY_VOLUME_DOWN);
    CHECK_EQUAL(seeks + 2, fake_hal_audio_seek_count());
    CHECK_EQUAL(PLAYING_POSITION_MS / 2 - 10000, fake_hal_audio_last_seek());
    fake_hal_audio_set_position(4000);
    step();
    menu_chord_tap(KEY_VOLUME_DOWN);
    CHECK_EQUAL(0, fake_hal_audio_last_seek());
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    CHECK(title_is("Now Playing"));
    CHECK(app_toast_text() == NULL);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
}

static void a_menu_scrub_while_paused_stays_paused_at_the_new_place(void)
{
    play_on_now_playing();
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    fake_hal_audio_set_position(PLAYING_POSITION_MS / 2);
    step();
    ScrubHold hold = menu_scrub_held(KEY_VOLUME_UP, 10, 1600);
    CHECK(scrub_moved_within(fake_hal_audio_last_seek() - PLAYING_POSITION_MS / 2, hold, 10));
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    CHECK_EQUAL(HAL_AUDIO_PAUSED, fake_hal_audio_state());
    CHECK(title_is("Now Playing"));
}

static void menu_held_long_around_a_volume_press_opens_neither_lyrics_nor_quick_settings(void)
{
    play_on_now_playing();
    int depth = app_screen_depth();
    int seeks = fake_hal_audio_seek_count();
    press_key(KEY_MENU);
    keep_holding(1200);
    CHECK(title_is("Now Playing"));
    tap(KEY_VOLUME_UP);
    keep_holding(1200);
    release_key(KEY_MENU);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(depth, app_screen_depth());
    CHECK_EQUAL(seeks + 1, fake_hal_audio_seek_count());
    menu_chord_tap(KEY_VOLUME_DOWN);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Now Playing"));
    tap(KEY_MENU);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Quick Settings"));
}

static void holding_menu_alone_opens_lyrics_when_it_is_let_go(void)
{
    play_on_now_playing();
    press_key(KEY_MENU);
    keep_holding(1200);
    CHECK(title_is("Now Playing"));
    release_key(KEY_MENU);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Lyrics"));
}

static const char SYNCED_LYRICS[] = "[00:00]Before\n[00:01]Middle\n[00:01.500]After\n";

static void open_synced_lyrics(uint32_t position_ms)
{
    play_on_now_playing();
    static char path[PLAYER_PATH_CAPACITY];
    snprintf(path, sizeof path, "%s", fake_hal_audio_playing_path());
    char *extension = strrchr(path, '.');
    CHECK(extension != NULL);
    if (extension != NULL) {
        memcpy(extension, ".lrc", 5);
        fake_hal_add_file(path, (const uint8_t *)SYNCED_LYRICS, sizeof SYNCED_LYRICS - 1);
    }
    fake_hal_audio_set_position(position_ms);
    hold(KEY_MENU);
    CHECK(title_is("Lyrics"));
    presents_once_the_screen_rests();
}

static void a_synced_lyric_line_appears_without_waiting_for_the_next_second(void)
{
    open_synced_lyrics(1100);
    uint32_t frames = app_frame_stats()->recorded;
    fake_hal_audio_set_position(1600);
    for (uint32_t waited = 0; waited < 3 * FRAME_PACER_ACTIVE_MS; waited += 4) {
        wait_ms(4);
    }
    CHECK(app_frame_stats()->recorded > frames);
}

static void a_playing_lyrics_screen_draws_one_footer_band_each_second(void)
{
    open_synced_lyrics(3000);
    uint32_t frames = app_frame_stats()->recorded;
    long pixels = fake_hal_pixels_written();
    for (uint32_t second = 4; second <= 6; second++) {
        fake_hal_audio_set_position(second * FRAME_PACER_REST_MS);
        for (uint32_t waited = 0; waited < FRAME_PACER_REST_MS; waited += 4) {
            wait_ms(4);
        }
    }
    CHECK_EQUAL(frames + 3, app_frame_stats()->recorded);
    long band = (long)BOARD_THEME.metrics.screen_width * 24;
    CHECK(fake_hal_pixels_written() - pixels <= 3 * band);
}

static void a_paused_lyrics_screen_rests(void)
{
    open_synced_lyrics(3000);
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    presents_once_the_screen_rests();
    uint32_t frames = app_frame_stats()->recorded;
    for (int second = 0; second < 3; second++) {
        wait_ms(FRAME_PACER_REST_MS);
    }
    CHECK_EQUAL(frames, app_frame_stats()->recorded);
}

static void a_menu_to_volume_reading_that_crosses_the_play_band_still_scrubs(void)
{
    play_on_now_playing();
    uint8_t volume = fake_hal_audio_volume();
    uint16_t track = app_player_status().track;
    int seeks = fake_hal_audio_seek_count();
    press_key(KEY_MENU);
    for (int sample = 0; sample < 3; sample++) {
        fake_hal_queue_reading_sample(250, now_ms);
        now_ms += 5;
    }
    for (int sample = 0; sample < 8; sample++) {
        fake_hal_queue_reading_sample(122, now_ms);
        now_ms += 5;
    }
    step();
    for (int sample = 0; sample < 8; sample++) {
        fake_hal_queue_reading_sample(365, now_ms);
        now_ms += 5;
    }
    step();
    release_key(KEY_MENU);
    wait_ms(SLIDE_DURATION_MS);
    CHECK_EQUAL(track, app_player_status().track);
    CHECK_EQUAL(seeks + 1, fake_hal_audio_seek_count());
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK(title_is("Now Playing"));
}

static void cross_the_play_band(uint16_t reading, int play_samples)
{
    for (int sample = 0; sample < play_samples; sample++) {
        fake_hal_queue_reading_sample(250, now_ms);
        now_ms += 5;
        step();
    }
    for (int sample = 0; sample < 8; sample++) {
        fake_hal_queue_reading_sample(reading, now_ms);
        now_ms += 5;
        step();
    }
}

static void slow_crossings_scrub_without_skipping_or_opening_a_screen(bool screen_off)
{
    static const int crossings[] = {4, 6, 10};
    for (int index = 0; index < 3; index++) {
        play_on_now_playing();
        if (screen_off) {
            tap(KEY_POWER);
            CHECK(!fake_hal_display_on());
        }
        uint8_t volume = fake_hal_audio_volume();
        uint16_t track = app_player_status().track;
        int seeks = fake_hal_audio_seek_count();
        press_key(KEY_MENU);
        cross_the_play_band(122, crossings[index]);
        cross_the_play_band(365, crossings[index]);
        release_key(KEY_MENU);
        wait_ms(SLIDE_DURATION_MS);
        CHECK_EQUAL(track, app_player_status().track);
        CHECK_EQUAL(seeks + 1, fake_hal_audio_seek_count());
        CHECK_EQUAL(volume, fake_hal_audio_volume());
        CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
        CHECK_EQUAL(!screen_off, fake_hal_display_on());
        CHECK(screen_off || title_is("Now Playing"));
    }
}

static void slow_play_band_crossings_both_ways_still_scrub(void)
{
    slow_crossings_scrub_without_skipping_or_opening_a_screen(false);
    slow_crossings_scrub_without_skipping_or_opening_a_screen(true);
}

static void a_power_shortcut_under_a_held_menu_runs_only_the_shortcut(void)
{
    play_on_now_playing();
    fake_hal_audio_set_position(PLAYING_POSITION_MS / 2);
    step();
    press_key(KEY_MENU);
    press_key(KEY_POWER);
    tap(KEY_VOLUME_DOWN);
    release_key(KEY_POWER);
    release_key(KEY_MENU);
    wait_ms(SLIDE_DURATION_MS);
    CHECK_EQUAL(0, fake_hal_audio_last_seek());
    CHECK(title_is("Now Playing"));
    CHECK(fake_hal_display_on());
}

static void the_menu_chord_does_not_seek_in_lists(void)
{
    play_on_now_playing();
    hold_back();
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Home"));
    uint16_t track = app_player_status().track;
    int seeks = fake_hal_audio_seek_count();
    press_key(KEY_MENU);
    tap(KEY_VOLUME_UP);
    release_key(KEY_MENU);
    CHECK_EQUAL(seeks, fake_hal_audio_seek_count());
    CHECK_EQUAL(track, app_player_status().track);
}

static void use_default_volume_holds(void)
{
    app_settings.settings.button_actions[PLAYBACK_VOLUME_UP_HOLD] = BUTTON_ACTION_DEFAULT;
    app_settings.settings.button_actions[PLAYBACK_VOLUME_DOWN_HOLD] = BUTTON_ACTION_DEFAULT;
    app_use_screen_key_behaviors();
}

static void volume_keys_alone_change_the_volume_without_skipping(void)
{
    play_on_now_playing();
    use_default_volume_holds();
    uint8_t volume = fake_hal_audio_volume();
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume + 2, fake_hal_audio_volume());
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    wait_ms(500);
    press_key(KEY_VOLUME_UP);
    keep_holding(1200);
    release_key(KEY_VOLUME_UP);
    CHECK(fake_hal_audio_volume() > volume + 4);
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    uint8_t raised = fake_hal_audio_volume();
    wait_ms(500);
    press_key(KEY_VOLUME_DOWN);
    keep_holding(1200);
    release_key(KEY_VOLUME_DOWN);
    CHECK(fake_hal_audio_volume() + 3 < raised);
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    uint8_t before_skip = fake_hal_audio_volume();
    wait_ms(500);
    press_key(KEY_VOLUME_UP);
    release_key(KEY_VOLUME_UP);
    press_key(KEY_VOLUME_UP);
    keep_holding(400);
    release_key(KEY_VOLUME_UP);
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    CHECK(toast_is("Next track"));
    CHECK_EQUAL(before_skip, fake_hal_audio_volume());
    wait_ms(500);
    press_key(KEY_VOLUME_DOWN);
    release_key(KEY_VOLUME_DOWN);
    press_key(KEY_VOLUME_DOWN);
    keep_holding(400);
    release_key(KEY_VOLUME_DOWN);
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    CHECK(toast_is("Previous track"));
    CHECK_EQUAL(before_skip, fake_hal_audio_volume());
    wait_ms(500);
    int seeks = fake_hal_audio_seek_count();
    press_key(KEY_VOLUME_UP);
    release_key(KEY_VOLUME_UP);
    press_key(KEY_VOLUME_UP);
    keep_holding(1000);
    CHECK(app_screens.now_playing.scrub.active);
    CHECK_EQUAL(before_skip, fake_hal_audio_volume());
    release_key(KEY_VOLUME_UP);
    wait_ms(NOW_PLAYING_SCRUB_CANCEL_MS + 40);
    CHECK(!app_screens.now_playing.scrub.active);
    CHECK_EQUAL(seeks + 1, fake_hal_audio_seek_count());
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    CHECK_EQUAL(before_skip, fake_hal_audio_volume());

    // Exact undo at clamped ceiling and half-step fine volume.
    player_set_volume(&app_player, PLAYER_OUTPUT_WIRED, HAL_AUDIO_VOLUME_MAX);
    uint8_t top_steps = app_player.wired_steps;
    wait_ms(500);
    press_key(KEY_VOLUME_UP);
    release_key(KEY_VOLUME_UP);
    press_key(KEY_VOLUME_UP);
    keep_holding(400);
    release_key(KEY_VOLUME_UP);
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    CHECK_EQUAL(top_steps, app_player.wired_steps);

    app_settings.settings.fine_volume = true;
    player_set_wired_steps(&app_player, 21);
    wait_ms(500);
    press_key(KEY_VOLUME_DOWN);
    release_key(KEY_VOLUME_DOWN);
    press_key(KEY_VOLUME_DOWN);
    keep_holding(400);
    release_key(KEY_VOLUME_DOWN);
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    CHECK_EQUAL(21, app_player.wired_steps);
}

static void both_chords_work_the_same_with_the_screen_off(void)
{
    play_on_now_playing();
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    uint8_t volume = fake_hal_audio_volume();
    chord_tap(KEY_VOLUME_UP);
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    CHECK(app_toast_text() == NULL);
    fake_hal_audio_set_position(0);
    step();
    menu_chord_tap(KEY_VOLUME_UP);
    CHECK_EQUAL(10000, fake_hal_audio_last_seek());
    ScrubHold hold = menu_scrub_held(KEY_VOLUME_UP, 35, 2600);
    CHECK(hold.seeks_during > 1);
    CHECK_EQUAL(0, hold.seeks_after);
    CHECK(app_toast_text() == NULL);
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK(!fake_hal_display_on());
}

static void the_play_chord_is_refused_while_locked(void)
{
    play_on_now_playing();
    hold_play_and_power();
    uint16_t track = app_player_status().track;
    chord_tap(KEY_VOLUME_UP);
    CHECK_EQUAL(track, app_player_status().track);
    CHECK(toast_is("Press Power twice"));
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    hold_play_and_power();
}

static void track_actions_on_now_playing_skip_to_the_next_song_and_back(void)
{
    play_on_now_playing();
    const char *paths[] = {SHOOT_TO_THRILL_PATH, HELLS_BELLS_PATH};
    const char *rows[] = {"Next track", "Previous track"};
    for (int skip = 0; skip < 2; skip++) {
        hold(KEY_PLAY);
        CHECK(!title_is("Now Playing"));
        const MenuItem *items = app_screens.browse.song_actions.menu.config.items;
        int row = skip + SONG_ACTION_WHEEL_ROWS;
        CHECK(strcmp(rows[skip], items[row].label) == 0);
        wait_ms(3000);
        for (int step_count = 0; step_count < row; step_count++) {
            tap(KEY_VOLUME_UP);
        }
        tap(KEY_PLAY);
        CHECK(title_is("Now Playing"));
        CHECK(app_toast_text() != NULL);
        CHECK(playing_path_is(paths[skip]));
        settle();
    }
}

static int track_action_count(void)
{
    return app_screens.browse.song_actions.menu.config.item_count;
}

static bool track_actions_offer_the_folder(void)
{
    const SongActions *actions = &app_screens.browse.song_actions;
    for (int row = 0; row < track_action_count(); row++) {
        if (strcmp("Show in folder", actions->items[row].label) == 0) {
            CHECK_EQUAL(SONG_ACTION_FOLDER + SONG_ACTION_EXTRA_ROWS, row);
            CHECK_EQUAL(ICON_FOLDER, actions->items[row].icon);
            return true;
        }
    }
    return false;
}

static void show_in_folder(void)
{
    hold(KEY_PLAY);
    CHECK(track_actions_offer_the_folder());
    wait_ms(SLIDE_DURATION_MS);
    move_down(SONG_ACTION_FOLDER + SONG_ACTION_EXTRA_ROWS);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
}

static bool playing_song_selected(void)
{
    const BrowseScreen *browse = app.stack.screens[app.stack.depth - 1]->context;
    BrowseItem item;
    CHECK_EQUAL(BROWSE_FOLDER, browse->query.kind);
    return browse_screen_item(browse, browse->list.selected, &item) &&
           item.kind == BROWSE_ITEM_TRACK && item.index == app_player_status().track &&
           browse->list.selected >= browse->list.top &&
           browse->list.selected < browse->list.top + browse->list.visible_rows &&
           browse->model.label(browse, browse->list.selected)[0] != '\0';
}

static void show_in_folder_selects_the_song_and_back_returns_to_now_playing(void)
{
    play_on_now_playing();
    chord_tap(KEY_VOLUME_UP);
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    int depth = app_screen_depth();
    show_in_folder();
    CHECK(title_is("Back In Black"));
    CHECK(playing_song_selected());
    CHECK_EQUAL(depth + 1, app_screen_depth());
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    tap(KEY_BACK);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(depth, app_screen_depth());
    tap(KEY_BACK);
    CHECK(title_is("Back In Black"));
}

static void show_in_folder_works_from_home_and_plays_on_without_growing_the_path(void)
{
    play_on_now_playing();
    hold_back();
    CHECK(title_is("Home"));
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    for (int round = 0; round < 3; round++) {
        show_in_folder();
        CHECK(playing_song_selected());
        CHECK_EQUAL(3, app_screen_depth());
        tap(KEY_PLAY);
        CHECK(title_is("Now Playing"));
        CHECK_EQUAL(2, app_screen_depth());
    }
    tap(KEY_BACK);
    CHECK(title_is("Home"));
}

static void show_in_folder_keeps_the_folders_already_open_under_now_playing(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_FOLDERS);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    show_in_folder();
    CHECK(title_is("Back In Black"));
    CHECK(playing_song_selected());
    tap(KEY_BACK);
    tap(KEY_BACK);
    CHECK(title_is("Back In Black"));
    tap(KEY_BACK);
    CHECK(title_is("AC DC"));
    tap(KEY_BACK);
    CHECK(title_is("Folders"));
}

static void show_in_folder_opens_the_cue_sheet_that_lists_the_song(void)
{
    open_cue_album_folder();
    tap(KEY_PLAY);
    move_down(1);
    tap(KEY_PLAY);
    CHECK_EQUAL(1000, fake_hal_audio_play_start());
    show_in_folder();
    CHECK(title_is("Cue Album.cue"));
    CHECK(playing_song_selected());
}

static void show_in_folder_starts_over_when_no_deeper_list_is_free(void)
{
    play_on_now_playing();
    app.stack.screens[3] =
        browse_pool_open(&app_screens.browse, BROWSE_DEPTH - 2, browse_root_query(BROWSE_ALBUMS));
    show_in_folder();
    CHECK(title_is("Back In Black"));
    CHECK(playing_song_selected());
    CHECK_EQUAL(3, app_screen_depth());
    tap(KEY_BACK);
    CHECK(title_is("Music"));
}

static uint32_t first_link_to(const Library *library, uint16_t track)
{
    uint16_t value = 0;
    uint32_t link = 0;
    while (library_read_index(library, LIBRARY_LINKS, link, &value) && value != track) {
        link++;
    }
    return link;
}

static uint8_t *library_section(FixtureLibrary *fixture, LibrarySection section)
{
    const uint8_t *entry = fixture->bytes + 8 + section * 12;
    return fixture->bytes + (entry[0] | (uint32_t)entry[1] << 8);
}

static void show_in_folder_scrolls_a_long_folder_to_the_song(void)
{
    static FixtureLibrary crowded;
    Library *library = fixture_library_open(&crowded);
    LibraryTrack song;
    CHECK(library_read_track(library, FIXTURE_TRACKS - 1, &song));
    uint32_t row = first_link_to(library, FIXTURE_TRACKS - 1);
    CHECK(row > 10 && row < 200);
    uint8_t *record = library_section(&crowded, LIBRARY_FOLDERS) + song.folder * 16u;
    memset(record + 6, 0, 10);
    record[12] = (uint8_t)(row + 1);
    start_app_with_database(crowded.bytes, crowded.size);
    CHECK(player_play_from(&app_player, (PlayerListStart){.source = {.kind = BROWSE_SINGLE_TRACK,
                                                                     .subject = FIXTURE_TRACKS - 1,
                                                                     .artist = LIBRARY_NONE}}));
    wait_ms(10);
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    show_in_folder();
    CHECK(playing_song_selected());
    const BrowseScreen *browse = app.stack.screens[app.stack.depth - 1]->context;
    CHECK_EQUAL((int)row, browse->list.selected);
    CHECK(browse->list.top > 0);
}

static void track_actions_leave_the_folder_out_when_it_cannot_be_found(void)
{
    static FixtureLibrary lost;
    Library *library = fixture_library_open(&lost);
    for (uint32_t track = 0; track < FIXTURE_TRACKS; track++) {
        uint8_t *folder = library_section(&lost, LIBRARY_TRACKS) + track * 32 + 14;
        folder[0] = 0xFF;
        folder[1] = 0xFF;
    }
    LibraryTrack song;
    CHECK(library_read_track(library, 0, &song));
    CHECK_EQUAL(LIBRARY_NONE, song.folder);
    start_app_with_database(lost.bytes, lost.size);
    play_first_album_track();
    CHECK(title_is("Now Playing"));
    hold(KEY_PLAY);
    CHECK(!track_actions_offer_the_folder());
    CHECK_EQUAL(SONG_ACTION_COUNT - 1, track_action_count());
}

static void show_in_folder_asks_for_a_rescan_when_the_folder_does_not_list_the_song(void)
{
    static FixtureLibrary emptied;
    fixture_library_open(&emptied);
    for (uint32_t folder = 0; folder < FIXTURE_FOLDERS; folder++) {
        library_section(&emptied, LIBRARY_FOLDERS)[folder * 16 + 12] = 0;
    }
    start_app_with_database(emptied.bytes, emptied.size);
    play_first_album_track();
    show_in_folder();
    CHECK(title_is("Now Playing"));
    CHECK(toast_is("Rescan the library first"));
}

static void track_actions_in_a_list_have_no_folder_row(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_ALL_SONGS);
    hold(KEY_PLAY);
    CHECK(!track_actions_offer_the_folder());
}

static void holding_play_opens_track_actions_and_back_restores_volume_keys(void)
{
    play_on_now_playing();
    uint8_t volume = fake_hal_audio_volume();
    hold(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK(title_is("Hells Bells"));
    tap(KEY_BACK);
    CHECK(title_is("Now Playing"));
    tap(KEY_VOLUME_UP);
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume + 2, fake_hal_audio_volume());
    CHECK_EQUAL(0, fake_hal_audio_seek_count());
    CHECK_EQUAL(0, app_player_status().ab_repeat);
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
}

static void play_held_long_still_skips_once_for_each_volume_press(void)
{
    play_on_now_playing();
    uint8_t volume = fake_hal_audio_volume();
    static const Key presses[] = {KEY_VOLUME_UP, KEY_VOLUME_DOWN, KEY_VOLUME_UP};
    static const char *const paths[] = {SHOOT_TO_THRILL_PATH, HELLS_BELLS_PATH,
                                        SHOOT_TO_THRILL_PATH};
    press_key(KEY_PLAY);
    keep_holding(1500);
    for (int press = 0; press < 3; press++) {
        tap(presses[press]);
        keep_holding(200);
        CHECK(playing_path_is(paths[press]));
    }
    int plays = fake_hal_audio_play_count();
    press_key(KEY_VOLUME_DOWN);
    keep_holding(1500);
    release_key(KEY_VOLUME_DOWN);
    release_key(KEY_PLAY);
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    CHECK_EQUAL(plays + 1, fake_hal_audio_play_count());
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK(title_is("Now Playing"));
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
}

static void play_and_volume_together_do_not_skip_in_lists(void)
{
    play_on_now_playing();
    hold_back();
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Home"));
    uint16_t track = app_player_status().track;
    press_key(KEY_PLAY);
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(track, app_player_status().track);
    CHECK(app_toast_text() == NULL);
    release_key(KEY_PLAY);
}

static void holding_play_and_tapping_volume_jumps_in_a_book(void)
{
    static SpokenLibrary spoken;
    spoken_library_open(&spoken);
    start_app_with_database(spoken.bytes, spoken.size);
    open_music_entry(MUSIC_FOLDERS);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    CHECK(app_player_status().spoken);
    fake_hal_audio_set_position(100000);
    step();
    chord_tap(KEY_VOLUME_UP);
    CHECK_EQUAL(100000 + SPOKEN_JUMP_FORWARD_MS, fake_hal_audio_last_seek());
    CHECK(toast_is("+30 s"));
    fake_hal_audio_set_position(100000);
    step();
    chord_tap(KEY_VOLUME_DOWN);
    CHECK_EQUAL(100000 - SPOKEN_JUMP_BACK_MS, fake_hal_audio_last_seek());
    CHECK(toast_is("-15 s"));
    spoken_library_close(&spoken);
}

static void power_after_a_chord_with_play_let_go_does_not_lock_the_keys(void)
{
    play_on_now_playing();
    press_key(KEY_PLAY);
    press_key(KEY_VOLUME_UP);
    release_key(KEY_PLAY);
    press_key(KEY_POWER);
    keep_holding(1300);
    release_key(KEY_VOLUME_UP);
    release_key(KEY_POWER);
    CHECK(!toast_is("Buttons locked"));
    uint8_t volume = fake_hal_audio_volume();
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
}

static void a_one_sample_idle_blip_under_play_still_allows_a_chord(void)
{
    play_on_now_playing();
    uint8_t volume = fake_hal_audio_volume();
    press_key(KEY_PLAY);
    fake_hal_queue_reading_sample(KEY_LADDER_IDLE_READING, now_ms);
    now_ms += 5;
    for (int sample = 0; sample < 4; sample++) {
        fake_hal_queue_reading_sample(242, now_ms);
        now_ms += 5;
    }
    step();
    tap(KEY_VOLUME_UP);
    release_key(KEY_PLAY);
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
}

static void a_menu_press_between_play_and_volume_makes_a_menu_chord(void)
{
    play_on_now_playing();
    uint8_t volume = fake_hal_audio_volume();
    int seeks = fake_hal_audio_seek_count();
    press_key(KEY_PLAY);
    press_key(KEY_MENU);
    release_key(KEY_PLAY);
    press_key(KEY_VOLUME_UP);
    release_key(KEY_VOLUME_UP);
    release_key(KEY_MENU);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    CHECK_EQUAL(seeks + 1, fake_hal_audio_seek_count());
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    CHECK(title_is("Now Playing"));
}

static void play_and_volume_in_a_list_select_before_moving_as_before(void)
{
    start_app_with_library();
    press_key(KEY_PLAY);
    press_key(KEY_VOLUME_UP);
    release_key(KEY_PLAY);
    release_key(KEY_VOLUME_UP);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Music"));
}

static void a_screen_change_during_a_chord_keeps_the_chord_tap(void)
{
    play_on_now_playing();
    press_key(KEY_PLAY);
    press_key(KEY_VOLUME_UP);
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    release_key(KEY_VOLUME_UP);
    release_key(KEY_PLAY);
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
}

static void a_later_plain_press_in_the_same_batch_keeps_the_earlier_chord_tap(void)
{
    play_on_now_playing();
    uint8_t volume = fake_hal_audio_volume();
    press_key(KEY_PLAY);
    uint32_t at = now_ms;
    fake_hal_queue_transition(KEY_VOLUME_UP, true, at + 10);
    fake_hal_queue_transition(KEY_VOLUME_UP, false, at + 60);
    fake_hal_queue_transition(KEY_PLAY, false, at + 110);
    fake_hal_queue_transition(KEY_VOLUME_UP, true, at + 160);
    fake_hal_queue_transition(KEY_VOLUME_UP, false, at + 200);
    now_ms = at + 250;
    step();
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
}

static void a_play_release_drained_by_a_usb_session_leaves_no_chord_behind(void)
{
    play_on_now_playing();
    press_key(KEY_PLAY);
    fake_hal_queue_transition(KEY_PLAY, false, now_ms);
    fake_hal_drop_transitions();
    app_resume_after_usb();
    uint8_t volume = fake_hal_audio_volume();
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
    CHECK(playing_path_is(HELLS_BELLS_PATH));
}

static void play_the_first_cue_part_on_now_playing(void)
{
    open_cue_album_folder();
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(0, fake_hal_audio_play_start());
    CHECK_EQUAL(1000, fake_hal_audio_queued_start());
}

static void a_chord_skip_as_the_next_part_begins_moves_past_that_part(void)
{
    play_the_first_cue_part_on_now_playing();
    press_key(KEY_PLAY);
    fake_hal_audio_finish_track();
    tap(KEY_VOLUME_UP);
    release_key(KEY_PLAY);
    CHECK_EQUAL(2493, fake_hal_audio_play_start());
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
}

static void a_chord_seek_as_the_next_part_begins_seeks_within_that_part(void)
{
    play_the_first_cue_part_on_now_playing();
    press_key(KEY_MENU);
    press_key(KEY_VOLUME_UP);
    int seeks = fake_hal_audio_seek_count();
    now_ms += 700;
    fake_hal_audio_finish_track();
    step();
    CHECK_EQUAL(seeks, fake_hal_audio_seek_count());
    keep_holding(500);
    release_key(KEY_VOLUME_UP);
    release_key(KEY_MENU);
    CHECK_EQUAL(seeks + 1, fake_hal_audio_seek_count());
    CHECK_EQUAL(fake_hal_audio_token(), fake_hal_audio_last_seek_token());
    CHECK(fake_hal_audio_last_seek() > 1000);
}

static uint32_t gesture_seed;

static uint32_t gesture_next(uint32_t range)
{
    gesture_seed = gesture_seed * 1664525u + 1013904223u;
    return (gesture_seed >> 8) % range;
}

static Key gesture_volume_key(void)
{
    return gesture_next(2) == 0 ? KEY_VOLUME_UP : KEY_VOLUME_DOWN;
}

static void gesture_split_chord(Key volume)
{
    press_key(KEY_PLAY);
    press_key(volume);
    release_key(KEY_PLAY);
    keep_holding(gesture_next(900));
    release_key(volume);
}

static void gesture_long_menu_then_volume(Key volume)
{
    press_key(KEY_MENU);
    keep_holding(600 + gesture_next(600));
    tap(volume);
    release_key(KEY_MENU);
}

static void gesture_long_play_then_volume(Key volume)
{
    press_key(KEY_PLAY);
    keep_holding(600 + gesture_next(600));
    tap(volume);
    release_key(KEY_PLAY);
}

static void gesture_act(void)
{
    Key volume = gesture_volume_key();
    switch (gesture_next(17)) {
    case 0:
    case 1:
        tap(KEY_PLAY);
        break;
    case 2:
        hold_for(KEY_PLAY, 700 + gesture_next(600));
        break;
    case 3:
        tap(volume);
        break;
    case 4:
        hold_for(volume, 300 + gesture_next(1500));
        break;
    case 5:
        chord_tap(volume);
        break;
    case 6:
        chord_hold(volume, 300 + gesture_next(1500));
        break;
    case 7:
        gesture_split_chord(volume);
        break;
    case 8:
        gesture_long_play_then_volume(volume);
        break;
    case 9:
        tap(KEY_POWER);
        break;
    case 10:
        fake_hal_audio_set_position(fake_hal_audio_play_start() + gesture_next(200000));
        wait_ms(50 + gesture_next(400));
        break;
    case 11:
        fake_hal_audio_refuse_plays(1 + (int)gesture_next(3));
        break;
    case 12:
        fake_hal_audio_fail_track();
        wait_ms(50);
        break;
    case 13:
        menu_chord_tap(volume);
        break;
    case 14:
        menu_chord_hold(volume, 300 + gesture_next(2500));
        break;
    case 15:
        gesture_long_menu_then_volume(volume);
        break;
    default:
        fake_hal_audio_finish_track();
        wait_ms(50);
        break;
    }
}

static bool gesture_states_agree(void)
{
    PlayerStatus status = app_player_status();
    HalAudioState engine = (HalAudioState)fake_hal_audio_state();
    bool app_playing = status.state == PLAYER_PLAYING;
    return app_playing == (engine == HAL_AUDIO_PLAYING) &&
           fake_hal_audio_volume() == status.wired_volume;
}

static void random_play_and_volume_gestures_keep_the_player_and_engine_together(void)
{
    for (uint32_t run = 0; run < 24; run++) {
        play_on_now_playing();
        gesture_seed = 0x5eed0000u + run;
        for (int action = 0; action < 60; action++) {
            gesture_act();
            wait_ms(20);
            if (!gesture_states_agree()) {
                printf("seed %u action %d app %d engine %d volume %u/%u\n", (unsigned)run, action,
                       (int)app_player_status().state, fake_hal_audio_state(),
                       (unsigned)app_player_status().wired_volume,
                       (unsigned)fake_hal_audio_volume());
            }
            CHECK(gesture_states_agree());
        }
    }
}

static void a_play_hold_cut_short_by_a_usb_session_does_not_act_afterwards(void)
{
    play_on_now_playing();
    press_key(KEY_PLAY);
    fake_hal_queue_transition(KEY_PLAY, false, now_ms);
    fake_hal_drop_transitions();
    app_resume_after_usb();
    wait_ms(1500);
    uint8_t volume = fake_hal_audio_volume();
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
    press_key(KEY_POWER);
    keep_holding(1300);
    release_key(KEY_POWER);
    CHECK(!toast_is("Buttons locked"));
}

static void a_chord_back_late_in_a_song_says_it_went_back_to_the_start(void)
{
    play_on_now_playing();
    fake_hal_audio_set_position(PLAYING_POSITION_MS / 2);
    step();
    chord_tap(KEY_VOLUME_DOWN);
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    CHECK_EQUAL(0, fake_hal_audio_last_seek());
    CHECK(toast_is("Back to start"));
}

static void a_chord_skip_at_the_end_of_the_queue_says_there_is_no_next_track(void)
{
    play_on_now_playing();
    for (int count = 0;
         count < 40 && app_player_status().place.number < app_player_status().place.total;
         count++) {
        chord_tap(KEY_VOLUME_UP);
    }
    CHECK_EQUAL(app_player_status().place.total, app_player_status().place.number);
    wait_ms(TOAST_DURATION_MS + 100);
    uint16_t track = app_player_status().track;
    chord_tap(KEY_VOLUME_UP);
    CHECK_EQUAL(track, app_player_status().track);
    CHECK(toast_is("No next track"));
}

static void the_fallback_now_playing_skips_on_a_chord(void)
{
    play_on_now_playing();
    tap(KEY_BACK);
    fake_hal_break_module(SCREEN_MODULE_PLAYING, true);
    fake_hal_evict_module();
    step();
    tap(KEY_MENU);
    wait_ms(500);
    CHECK(title_is("Now Playing"));
    CHECK(fake_hal_loaded_module() != SCREEN_MODULE_PLAYING);
    chord_tap(KEY_VOLUME_UP);
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    fake_hal_audio_set_position(20000);
    step();
    CHECK_EQUAL(0, menu_scrub_held(KEY_VOLUME_UP, 35, 2600).seeks_after);
    menu_chord_tap(KEY_VOLUME_UP);
    CHECK_EQUAL(30000, fake_hal_audio_last_seek());
    CHECK(fake_hal_loaded_module() != SCREEN_MODULE_PLAYING);
    fake_hal_break_module(SCREEN_MODULE_PLAYING, false);
}

static void play_held_through_a_usb_session_does_not_start_a_chord(void)
{
    play_on_now_playing();
    press_key(KEY_PLAY);
    app_resume_after_usb();
    uint8_t volume = fake_hal_audio_volume();
    press_key(KEY_VOLUME_UP);
    release_key(KEY_VOLUME_UP);
    release_key(KEY_PLAY);
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
}

static void a_chord_keeps_an_earlier_play_tap_from_the_same_batch(void)
{
    play_on_now_playing();
    int seeks = fake_hal_audio_seek_count();
    uint32_t at = now_ms;
    fake_hal_queue_transition(KEY_PLAY, true, at + 10);
    fake_hal_queue_transition(KEY_PLAY, false, at + 40);
    fake_hal_queue_transition(KEY_PLAY, true, at + 100);
    fake_hal_queue_transition(KEY_VOLUME_UP, true, at + 150);
    fake_hal_queue_transition(KEY_VOLUME_UP, false, at + 900);
    fake_hal_queue_transition(KEY_PLAY, false, at + 950);
    now_ms = at + 1000;
    step();
    CHECK_EQUAL(seeks, fake_hal_audio_seek_count());
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
}

static void a_chord_tap_never_reaches_a_list_woken_mid_chord(void)
{
    start_app_with_library();
    move_down(HOME_SETTINGS_INDEX);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Settings"));
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    press_key(KEY_PLAY);
    press_key(KEY_VOLUME_UP);
    tap(KEY_POWER);
    CHECK(fake_hal_display_on());
    release_key(KEY_VOLUME_UP);
    release_key(KEY_PLAY);
    CHECK(title_is("Settings"));
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Sound"));
}

static void a_chord_hold_stops_seeking_once_power_wakes_a_list(void)
{
    start_app_with_library();
    move_down(HOME_SETTINGS_INDEX);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    tap(KEY_POWER);
    press_key(KEY_PLAY);
    press_key(KEY_VOLUME_UP);
    wait_ms(1500);
    tap(KEY_POWER);
    CHECK(fake_hal_display_on());
    wait_ms(1500);
    release_key(KEY_VOLUME_UP);
    release_key(KEY_PLAY);
    CHECK(title_is("Settings"));
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Sound"));
}

static void a_menu_seek_begun_in_the_dark_keeps_stepping_on_now_playing(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    wait_ms(SLIDE_DURATION_MS);
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    int seeks = fake_hal_audio_seek_count();
    press_key(KEY_MENU);
    press_key(KEY_VOLUME_UP);
    wait_ms(1500);
    CHECK(fake_hal_audio_seek_count() > seeks);
    tap(KEY_POWER);
    CHECK(fake_hal_display_on());
    CHECK(title_is("Now Playing"));
    seeks = fake_hal_audio_seek_count();
    wait_ms(1500);
    CHECK(fake_hal_audio_seek_count() > seeks);
    seeks = fake_hal_audio_seek_count();
    release_key(KEY_VOLUME_UP);
    release_key(KEY_MENU);
    CHECK_EQUAL(seeks, fake_hal_audio_seek_count());
}

static void a_toast_over_the_meter_stage_is_sent_whole_and_cleared_whole(void)
{
    start_app_with_library();
    SettingsStore store;
    settings_store_load(&store);
    settings_set_now_playing_style(&store.settings, NOW_PLAYING_VU);
    store.settings.appearance = APPEARANCE_INSTRUMENT;
    CHECK(settings_store_save(&store));
    restart_app();
    wait_ms(SPLASH_MS);
    play_first_album_track();
    CHECK(title_is("Now Playing"));
    wait_ms(500);
    wait_ms(500);
    Rect stage = meter_now_playing_layout(app_theme()).stage;
    Toast locked = {.visible = true};
    strcpy(locked.text, "Buttons locked");
    Rect area = toast_area(&locked, app_theme());
    bool over = !rect_is_empty(rect_intersection(area, stage));
    long before = fake_hal_pixels_written();
    hold_play_and_power();
    CHECK(toast_is("Buttons locked"));
    CHECK(!over || fake_hal_pixels_written() - before >= (long)stage.width * stage.height);
    CHECK_EQUAL(app_theme()->colors.header_background, fake_hal_pixel(area.x + 2, area.y + 2));
    for (int pass = 0; pass < 40; pass++) {
        wait_ms(50);
    }
    CHECK(app_toast_text() == NULL);
    CHECK(app_theme()->colors.header_background != fake_hal_pixel(area.x + 2, area.y + 2));
    CHECK(app_theme()->colors.divider != fake_hal_pixel(area.x, area.y + 2));
}

static void play_and_power_lock_and_unlock_the_buttons(void)
{
    start_app_with_library();
    play_first_album_track();
    CHECK(title_is("Now Playing"));
    hold_play_and_power();
    CHECK(title_is("Now Playing"));
    uint8_t volume = fake_hal_audio_volume();
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    tap(KEY_VOLUME_UP);
    hold(KEY_VOLUME_UP);
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    tap(KEY_BACK);
    tap(KEY_MENU);
    CHECK(title_is("Now Playing"));
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    tap(KEY_POWER);
    CHECK(fake_hal_display_on());
    hold_play_and_power();
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
}

static void power_rocker_skips_while_locked_without_a_power_tap(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_play_and_power();
    uint16_t track = app_player_status().track;
    uint8_t volume = fake_hal_audio_volume();
    fake_hal_queue_transition(KEY_POWER, true, now_ms);
    step();
    fake_hal_queue_transition(KEY_VOLUME_UP, true, now_ms + 20);
    wait_ms(30);
    CHECK(app_player_status().track != track);
    fake_hal_queue_transition(KEY_POWER, false, now_ms);
    fake_hal_queue_transition(KEY_VOLUME_UP, false, now_ms + 20);
    wait_ms(30);
    CHECK(fake_hal_display_on());
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    hold_play_and_power();
}

static void check_paused_on(const char *path)
{
    CHECK(playing_path_is(path));
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    CHECK_EQUAL(HAL_AUDIO_PAUSED, fake_hal_audio_state());
}

static void a_paused_chord_skip_loads_the_track_and_waits_for_play(void)
{
    play_on_now_playing();
    tap(KEY_PLAY);
    chord_tap(KEY_VOLUME_UP);
    check_paused_on(SHOOT_TO_THRILL_PATH);
    chord_tap(KEY_VOLUME_DOWN);
    check_paused_on(HELLS_BELLS_PATH);
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK_EQUAL(HAL_AUDIO_PLAYING, fake_hal_audio_state());
}

static void a_paused_skip_with_the_screen_off_waits_for_play(void)
{
    play_on_now_playing();
    tap(KEY_PLAY);
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    chord_tap(KEY_VOLUME_UP);
    check_paused_on(SHOOT_TO_THRILL_PATH);
    chord_tap(KEY_VOLUME_DOWN);
    check_paused_on(HELLS_BELLS_PATH);
    CHECK(!fake_hal_display_on());
}

static void a_paused_power_rocker_skip_while_locked_waits_for_play(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    hold_play_and_power();
    fake_hal_queue_transition(KEY_POWER, true, now_ms);
    step();
    fake_hal_queue_transition(KEY_VOLUME_UP, true, now_ms + 20);
    wait_ms(30);
    fake_hal_queue_transition(KEY_POWER, false, now_ms);
    fake_hal_queue_transition(KEY_VOLUME_UP, false, now_ms + 20);
    wait_ms(30);
    check_paused_on(SHOOT_TO_THRILL_PATH);
    hold_play_and_power();
}

static void a_paused_headset_skip_waits_for_play(void)
{
    start_app_with_library();
    play_first_album_track();
    headset(HAL_HEADSET_TOGGLE_PAUSE);
    headset(HAL_HEADSET_NEXT);
    check_paused_on(SHOOT_TO_THRILL_PATH);
    headset(HAL_HEADSET_PREVIOUS);
    check_paused_on(HELLS_BELLS_PATH);
    headset(HAL_HEADSET_TOGGLE_PAUSE);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
}

static void configured_menu_hold_opens_quick_settings(void)
{
    start_app_with_library();
    SettingsStore store;
    settings_store_load(&store);
    store.settings.long_press_action = 1;
    CHECK(settings_store_save(&store));
    restart_app();
    wait_ms(SPLASH_MS);
    hold_play_and_power();
    hold(KEY_MENU);
    CHECK(!title_is("Quick Settings"));
    hold_play_and_power();
    hold(KEY_MENU);
    CHECK(title_is("Quick Settings"));
}

static void configured_menu_hold_selects_the_other_destinations(void)
{
    const uint8_t actions[] = {2, 3, 5};
    const char *titles[] = {"Up Next", "My Mixes", "Sleep timer"};
    for (int index = 0; index < 3; index++) {
        start_app_with_library();
        SettingsStore store;
        settings_store_load(&store);
        store.settings.long_press_action = actions[index];
        CHECK(settings_store_save(&store));
        restart_app();
        wait_ms(SPLASH_MS);
        play_first_album_track();
        hold(KEY_MENU);
        CHECK(title_is(titles[index]));
    }
}

static void configured_menu_hold_toggles_shuffle(void)
{
    start_app_with_library();
    SettingsStore store;
    settings_store_load(&store);
    store.settings.long_press_action = 4;
    CHECK(settings_store_save(&store));
    restart_app();
    wait_ms(SPLASH_MS);
    hold(KEY_MENU);
    CHECK_EQUAL(SHUFFLE_SONGS, app_player_status().shuffle);
    hold(KEY_MENU);
    CHECK_EQUAL(SHUFFLE_OFF, app_player_status().shuffle);
}

static void power_menu_saves_a_screenshot_without_a_debug_script(void)
{
    start_app();
    wait_ms(SPLASH_MS);
    fake_hal_queue_transition(KEY_POWER, true, now_ms);
    step();
    fake_hal_queue_transition(KEY_MENU, true, now_ms + 20);
    wait_ms(30);
    const char *path = NULL;
    uint32_t size = 0;
    wait_ms(30);
    const uint8_t *shot = fake_hal_screenshot(&path, &size);
    CHECK(shot != NULL);
    CHECK(size > 32);
    fake_hal_queue_transition(KEY_MENU, false, now_ms);
    fake_hal_queue_transition(KEY_POWER, false, now_ms + 20);
    wait_ms(30);
    CHECK(fake_hal_display_on());
}

static void the_lock_works_with_the_screen_off(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    hold_play_and_power();
    CHECK(fake_hal_display_on());
    CHECK(app_toast_text() != NULL && strcmp(app_toast_text(), "Buttons locked") == 0);
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    hold_play_and_power();
    CHECK(app_toast_text() != NULL && strcmp(app_toast_text(), "Buttons unlocked") == 0);
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
}

static void the_lock_toasts_fit_a_portrait_screen_in_large_text(void)
{
    Theme theme = *expected_theme();
    default_theme_set_text_size(&theme, TEXT_SIZE_LARGE);
    default_theme_set_orientation(&theme, ORIENTATION_PORTRAIT);
    const char *const texts[] = {"Press Power twice", "Buttons unlocked"};
    for (int index = 0; index < 2; index++) {
        Toast toast;
        toast_show(&toast, texts[index], 0);
        Rect area = toast_area(&toast, &theme);
        int width = text_width(theme.fonts.small, texts[index]) + 2 * theme.metrics.padding;
        CHECK(width <= area.width);
        CHECK(area.width < theme.metrics.screen_width);
    }
}

static void in_the_flipped_portrait_the_top_volume_key_is_louder_on_now_playing(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    wait_ms(SLIDE_DURATION_MS);
    choose_orientation(ORIENTATION_PORTRAIT_FLIPPED);
    tap(KEY_MENU);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Now Playing"));
    uint8_t volume = fake_hal_audio_volume();
    tap(KEY_VOLUME_DOWN);
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
}

static void in_the_flipped_portrait_the_top_volume_key_stays_louder_with_the_screen_off(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    wait_ms(SLIDE_DURATION_MS);
    choose_orientation(ORIENTATION_PORTRAIT_FLIPPED);
    tap(KEY_MENU);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Now Playing"));
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    uint8_t volume = fake_hal_audio_volume();
    tap(KEY_VOLUME_DOWN);
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    tap(KEY_POWER);
    CHECK(fake_hal_display_on());
    tap(KEY_BACK);
    wait_ms(SLIDE_DURATION_MS);
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    tap(KEY_VOLUME_DOWN);
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
}

static void in_portrait_the_volume_keys_keep_their_labels_on_now_playing(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    wait_ms(SLIDE_DURATION_MS);
    choose_orientation(ORIENTATION_PORTRAIT);
    tap(KEY_MENU);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Now Playing"));
    uint8_t volume = fake_hal_audio_volume();
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
}

static void in_portrait_the_volume_keys_keep_their_labels_with_the_screen_off(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    wait_ms(SLIDE_DURATION_MS);
    choose_orientation(ORIENTATION_PORTRAIT);
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    uint8_t volume = fake_hal_audio_volume();
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
    tap(KEY_VOLUME_DOWN);
    CHECK_EQUAL(volume, fake_hal_audio_volume());
}

static Color thumb_ink(void)
{
    return color_between(expected_theme()->colors.scrollbar_thumb, expected_theme()->colors.text, 1,
                         3);
}

static uint16_t scrollbar_probe(void)
{
    return fake_hal_pixel(HAL_DISPLAY_WIDTH - expected_theme()->metrics.scrollbar_inset - 1, 40);
}

static void a_new_screen_slides_in_from_the_right(void)
{
    start_app();
    step();
    tap(KEY_PLAY);
    CHECK(title_is("Music"));
    CHECK(scrollbar_probe() != thumb_ink());
    wait_ms(SLIDE_DURATION_MS / 2);
    CHECK(scrollbar_probe() != thumb_ink());
    wait_ms(SLIDE_DURATION_MS / 2);
    CHECK_EQUAL(thumb_ink(), scrollbar_probe());
}

static void a_navigation_key_cancels_an_active_slide_immediately(void)
{
    start_app();
    step();
    tap(KEY_PLAY);
    CHECK(title_is("Music"));
    CHECK(app_slide_running());
    CHECK(scrollbar_probe() != thumb_ink());
    wait_ms(40);
    CHECK(app_slide_running());
#if BOARD_INPUT_HAS_WHEEL
    fake_hal_queue_wheel(1, 20, now_ms);
    wait_ms(20);
#else
    tap(KEY_VOLUME_UP);
#endif
    CHECK(!app_slide_running());
    CHECK(title_is("Music"));
    CHECK_EQUAL(thumb_ink(), scrollbar_probe());
    CHECK_EQUAL(1, app_screens.music.list.selected);
}

static void going_back_slides_the_screen_out_to_the_right(void)
{
    start_app();
    step();
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    tap(KEY_BACK);
    CHECK(title_is("Home"));
    CHECK_EQUAL(thumb_ink(), scrollbar_probe());
    wait_ms(SLIDE_DURATION_MS);
    CHECK(scrollbar_probe() != thumb_ink());
}

static void a_slide_draws_at_the_full_clock_and_the_screen_clock_returns_after(void)
{
    start_app();
    step();
    settle_motion();
    CHECK_EQUAL(96, hal_system_clock_mhz());
    tap(KEY_PLAY);
    CHECK(title_is("Music"));
    CHECK_EQUAL(200, hal_system_clock_mhz());
    wait_ms(SLIDE_DURATION_MS / 2);
    CHECK_EQUAL(200, hal_system_clock_mhz());
    settle_motion();
    CHECK_EQUAL(96, hal_system_clock_mhz());
}

static void the_full_clock_stays_for_the_active_frames_after_a_movement(void)
{
    start_app();
    step();
    settle_motion();
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    for (int frame = 0; frame < FRAME_PACER_FAST_FRAMES / 2; frame++) {
        wait_ms(FRAME_PACER_ACTIVE_MS);
        CHECK_EQUAL(200, hal_system_clock_mhz());
    }
    settle_motion();
    CHECK_EQUAL(96, hal_system_clock_mhz());
}

static void a_repeat_frame_after_a_coasted_pass_draws_without_the_coast(void)
{
    start_app();
    step();
    settle_motion();
    fake_hal_queue_transition(KEY_VOLUME_DOWN, true, now_ms);
    step();
    for (int frame = 0; frame < FRAME_PACER_FAST_FRAMES; frame++) {
        wait_ms(FRAME_PACER_ACTIVE_MS);
    }
    hal_system_coast(true);
    int drawn = fake_hal_present_count();
    wait_ms(FRAME_PACER_REST_MS);
    CHECK(fake_hal_present_count() > drawn);
    CHECK(!fake_hal_drew_coasting());
    fake_hal_queue_transition(KEY_VOLUME_DOWN, false, now_ms);
    step();
}

static void waking_draws_a_frame_before_the_backlight_comes_on(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    int presents = fake_hal_present_count();
    tap(KEY_POWER);
    CHECK(fake_hal_display_on());
    CHECK(fake_hal_presents_at_power_on() > presents);
}

static void the_clock_never_changes_with_the_screen_while_audio_is_up(void)
{
    start_app_with_library();
    play_first_album_track();
    step();
    CHECK_EQUAL(200, hal_system_clock_mhz());
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    CHECK_EQUAL(200, hal_system_clock_mhz());
    tap(KEY_POWER);
    CHECK_EQUAL(200, hal_system_clock_mhz());
}

static void an_idle_lit_screen_lowers_the_clock_after_audio_releases(void)
{
    start_app_with_library();
    Settings chosen = landscape_settings();
    chosen.screen_timeout = SCREEN_TIMEOUT_OPTION_COUNT - 1;
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&chosen, bytes);
    CHECK(hal_internal_file_write(SETTINGS_STORE_PATH, bytes, sizeof bytes));
    restart_app();
    play_first_album_track();
    CHECK_EQUAL(200, hal_system_clock_mhz());
    tap(KEY_PLAY);
    wait_ms(1000);
    wait_ms(PLAYER_PAUSE_RELEASE_MS);
    settle_motion();
    CHECK(fake_hal_display_on());
    CHECK_EQUAL(96, hal_system_clock_mhz());
}

static void leaving_or_darkening_bluetooth_allows_idle_power_off(void)
{
    for (int route = 0; route < 3; route++) {
        start_app_with_library();
        play_first_album_track();
        hold_back();
        open_setting(SETTINGS_GROUP_CONNECTIONS * SETTINGS_GROUP_ROWS + SETTINGS_BLUETOOTH_ITEM -
                     SETTINGS_CONNECTIONS_FIRST);
        CHECK(title_is("Bluetooth"));
        tap(KEY_PLAY);
        CHECK(fake_hal_bluetooth_powered());
        if (route == 0) {
            hold_back();
            CHECK(title_is("Home"));
        } else if (route == 1) {
            tap(KEY_MENU);
            CHECK(title_is("Now Playing"));
        } else {
            wait_ms(DEFAULT_TIMEOUT_MS);
            CHECK(!fake_hal_display_on());
        }
        wait_ms(BLUETOOTH_LINK_IDLE_OFF_MS);
        CHECK(!fake_hal_bluetooth_powered());
    }
}

static void enabled_bluetooth_stays_visible_after_the_module_dozes(void)
{
    start_app_with_library();
    fake_hal_set_battery((HalBattery){0});
    Settings settings = landscape_settings();
    settings.screen_timeout = SCREEN_TIMEOUT_OPTION_COUNT - 1;
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    CHECK(hal_internal_file_write(SETTINGS_STORE_PATH, bytes, sizeof bytes));
    bluetooth_store_save(&(BluetoothSaved){.enabled = true});
    restart_app();
    wait_ms(SPLASH_MS + SPLASH_FADE_MS);
    CHECK(fake_hal_bluetooth_powered());
    const Theme *theme = expected_theme();
    StatusBarState enabled = {.bluetooth = STATUS_BLUETOOTH_ON};
    Rect icon = status_bar_item_area(theme, &enabled, STATUS_BAR_BLUETOOTH);
    CHECK(area_has_color(icon, theme->colors.text_tertiary));
    wait_ms(BLUETOOTH_LINK_IDLE_OFF_MS);
    CHECK(!fake_hal_bluetooth_powered());
    CHECK(area_has_color(icon, theme->colors.text_tertiary));
}

static void the_quick_bluetooth_row_opens_bluetooth_screen(void)
{
    start_app_with_library();
    CHECK(!fake_hal_bluetooth_powered());
    play_first_album_track();
    tap(KEY_MENU);
    CHECK(title_is("Quick Settings"));
    move_down(1);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Bluetooth"));
    CHECK(!fake_hal_bluetooth_powered());
    CHECK_EQUAL(SCREEN_MODULE_SETTINGS, (int)fake_hal_loaded_module());
    tap(KEY_PLAY);
    CHECK(fake_hal_bluetooth_powered());
    BluetoothSaved saved;
    bluetooth_store_load(&saved);
    CHECK(saved.enabled);
    tap(KEY_BACK);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Quick Settings"));
}

static void with_the_screen_off_the_cpu_drops_to_the_crystal_once_audio_is_down(void)
{
    start_app_with_library();
    tap(KEY_POWER);
    CHECK_EQUAL(24, hal_system_clock_mhz());
    tap(KEY_POWER);
    CHECK_EQUAL(96, hal_system_clock_mhz());
    play_first_album_track();
    tap(KEY_POWER);
    CHECK_EQUAL(200, hal_system_clock_mhz());
    fake_hal_audio_set_idle(true);
    step();
    CHECK_EQUAL(24, hal_system_clock_mhz());
    hal_system_set_clock_mhz(200);
    fake_hal_audio_set_idle(false);
    step();
    CHECK_EQUAL(200, hal_system_clock_mhz());
}

static void screen_off_playback_uses_ten_millisecond_passes(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_POWER);
    wait_ms(1000);
    CHECK_EQUAL(10, app_pass_interval_ms());
}

static void screen_off_skips_status_clock_work_and_waking_refreshes_it(void)
{
    start_app();
    tap(KEY_POWER);
    wait_ms(1000);
    uint32_t reads = fake_hal_wall_reads();
    wait_ms(1000);
    CHECK_EQUAL(reads, fake_hal_wall_reads());
    tap(KEY_POWER);
    wait_ms(100);
    CHECK(fake_hal_wall_reads() > reads);
}

static void the_player_turns_itself_off_after_five_idle_minutes_on_battery(void)
{
    start_app_with_library();
    wait_ms(5 * 60000 - 1000);
    CHECK_EQUAL(0, fake_hal_power_off_count());
    wait_ms(1000);
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(1, fake_hal_power_off_count());
}

static void playing_or_usb_power_keeps_the_player_on(void)
{
    start_app_with_library();
    play_first_album_track();
    for (int minute = 0; minute < 12; minute++) {
        wait_ms(60000);
    }
    CHECK_EQUAL(0, fake_hal_power_off_count());
    tap(KEY_PLAY);
    fake_hal_set_battery(
        (HalBattery){.known = true, .percent = 80, .millivolts = 3900, .usb_power = true});
    for (int minute = 0; minute < 12; minute++) {
        wait_ms(60000);
    }
    CHECK_EQUAL(0, fake_hal_power_off_count());
}

static void the_screen_turns_off_after_the_timeout(void)
{
    start_app();
    step();
    CHECK(fake_hal_display_on());
    wait_ms(DEFAULT_TIMEOUT_MS);
    CHECK(!fake_hal_display_on());
    int presents = fake_hal_present_count();
    step();
    CHECK_EQUAL(presents, fake_hal_present_count());
}

static void after_a_timeout_volume_changes_without_waking(void)
{
    start_app_with_library();
    play_first_album_track();
    uint8_t volume = app_player_status().volume;
    wait_ms(DEFAULT_TIMEOUT_MS);
    CHECK(!fake_hal_display_on());
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume + 1, app_player_status().volume);
    CHECK(!fake_hal_display_on());
}

static void the_timeout_setting_is_used(void)
{
    start_app();
    open_setting(SETTINGS_TIMEOUT_INDEX);
    CHECK(title_is("Screen timeout"));
    move_up(2);
    tap(KEY_PLAY);
    wait_ms(SHORT_TIMEOUT_MS);
    CHECK(!fake_hal_display_on());
}

static void with_the_screen_off_media_keys_keep_working(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_BACK);
    CHECK(!title_is("Now Playing"));
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    uint8_t volume = app_player_status().volume;
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume + 1, app_player_status().volume);
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    chord_tap(KEY_VOLUME_UP);
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    const char *title = app_screen_title();
    tap(KEY_MENU);
    tap(KEY_BACK);
    CHECK(title_is(title));
    CHECK(!fake_hal_display_on());
    tap(KEY_POWER);
    CHECK(fake_hal_display_on());
}

static void headset(HalHeadsetCommand command)
{
    fake_hal_queue_headset_command(command);
    step();
}

static void headset_buttons_control_the_player_from_any_screen(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_BACK);
    const char *title = app_screen_title();
    uint8_t volume = app_player_status().volume;
    headset(HAL_HEADSET_VOLUME_UP);
    CHECK_EQUAL(volume + 1, app_player_status().volume);
    headset(HAL_HEADSET_VOLUME_DOWN);
    CHECK_EQUAL(volume, app_player_status().volume);
    headset(HAL_HEADSET_TOGGLE_PAUSE);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    headset(HAL_HEADSET_TOGGLE_PAUSE);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    headset(HAL_HEADSET_NEXT);
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    headset(HAL_HEADSET_PREVIOUS);
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    CHECK(title_is(title));
}

static void headset_buttons_work_without_waking_the_screen(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    headset(HAL_HEADSET_TOGGLE_PAUSE);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    CHECK(!fake_hal_display_on());
}

static void holding_power_after_one_tap_still_turns_the_player_off(void)
{
    start_app_with_factory_settings();
    play_first_album_track();
    hold_for(KEY_POWER, 80);
    hold_power();
    CHECK(!app_input_state.lock.locked);
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(1, fake_hal_power_off_count());
}

static void holding_power_saves_and_turns_the_player_off(void)
{
    start_app_with_factory_settings();
    play_first_album_track();
    int writes = fake_hal_write_count();
    hold_power();
    CHECK(fake_hal_write_count() > writes);
    CHECK_EQUAL(0, fake_hal_power_off_count());
    CHECK(fake_hal_display_on());
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(1, fake_hal_power_off_count());
    CHECK(!fake_hal_display_on());
    tap(KEY_PLAY);
    CHECK_EQUAL(1, fake_hal_power_off_count());
}

static void a_paused_volume_change_survives_power_off_and_cold_start(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_PLAY);
    for (int level = 0; level < SETTINGS_VOLUME_MAX; level++) {
        tap(KEY_VOLUME_DOWN);
    }
    app_stop();
    restart_app();
    tap(KEY_PLAY);
    for (int level = 0; level < 3; level++) {
        tap(KEY_VOLUME_UP);
    }
    CHECK_EQUAL(3, app_player_status().wired_volume);
    hold_power();
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(1, fake_hal_power_off_count());
    SettingsStore stored;
    settings_store_load(&stored);
    CHECK_EQUAL(3, stored.settings.volume);
    restart_app();
    CHECK_EQUAL(3, app_player_status().wired_volume);
    tap(KEY_PLAY);
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(4, app_player_status().wired_volume);
}

static void a_volume_change_survives_entry_to_and_return_from_usb_storage(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_PLAY);
    app_stop();
    uint8_t expected = (uint8_t)(app_player_status().wired_volume + 1);
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(expected, app_player_status().wired_volume);
    app_release_audio();
    SettingsStore saved;
    settings_store_load(&saved);
    CHECK_EQUAL(expected, saved.settings.volume);
    hal_audio_release();
    app_start_after_storage();
    CHECK_EQUAL(expected, app_player_status().wired_volume);
}

static void saved_volume_wins_over_an_older_cards_resume_volume(void)
{
    start_app_with_library();
    play_first_album_track();
    for (int level = 0; level < SETTINGS_VOLUME_MAX; level++) {
        tap(KEY_VOLUME_DOWN);
    }
    CHECK_EQUAL(0, app_player_status().wired_volume);
    tap(KEY_PLAY);
    uint16_t track = app_player_status().track;
    Settings chosen = landscape_settings();
    chosen.volume = 21;
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&chosen, bytes);
    CHECK(hal_internal_file_write(SETTINGS_STORE_PATH, bytes, sizeof bytes));
    restart_app();
    CHECK_EQUAL(track, app_player_status().track);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    CHECK_EQUAL(21, app_player_status().wired_volume);
    CHECK_EQUAL(21, fake_hal_audio_volume());
}

static void reloading_settings_keeps_the_paused_position_without_a_cold_rewind(void)
{
    static const uint32_t positions[] = {42000, 8000};
    for (size_t index = 0; index < sizeof positions / sizeof positions[0]; index++) {
        start_app_with_library();
        play_first_album_track();
        fake_hal_audio_set_position(positions[index]);
        tap(KEY_PLAY);
        app_reload(STR_SETTINGS_RESTORED);
        step();
        CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
        CHECK_EQUAL(positions[index], app_player_status().position_ms);
        headset(HAL_HEADSET_TOGGLE_PAUSE);
        CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
        CHECK_EQUAL(positions[index], fake_hal_audio_play_start());
    }
}

static void returning_from_storage_keeps_the_paused_position_without_a_cold_rewind(void)
{
    static const uint32_t positions[] = {42000, 8000};
    for (size_t index = 0; index < sizeof positions / sizeof positions[0]; index++) {
        start_app_with_library();
        play_first_album_track();
        fake_hal_audio_set_position(positions[index]);
        tap(KEY_PLAY);
        app_release_audio();
        hal_audio_release();
        app_start_after_storage();
        CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
        CHECK_EQUAL(positions[index], app_player_status().position_ms);
        headset(HAL_HEADSET_TOGGLE_PAUSE);
        CHECK_EQUAL(positions[index], fake_hal_audio_play_start());
    }
}

static void powering_on_still_applies_the_configured_cold_rewind(void)
{
    start_app_with_library();
    play_first_album_track();
    fake_hal_audio_set_position(42000);
    tap(KEY_PLAY);
    restart_app();
    CHECK_EQUAL(22000, app_player_status().position_ms);
    headset(HAL_HEADSET_TOGGLE_PAUSE);
    CHECK_EQUAL(22000, fake_hal_audio_play_start());
}

static void turning_off_while_playing_silences_the_music_before_cutting_power(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_power();
    CHECK_EQUAL(HAL_AUDIO_PLAYING, fake_hal_audio_state());
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(1, fake_hal_power_off_count());
    CHECK_EQUAL(HAL_AUDIO_PAUSED, fake_hal_audio_state_at_power_off());
}

static void turning_off_while_paused_releases_audio_before_the_goodbye_ends(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_PLAY);
    int releases = fake_hal_audio_release_count();
    hold_power();
    CHECK_EQUAL(releases + 1, fake_hal_audio_release_count());
    CHECK_EQUAL(0, fake_hal_power_off_count());
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(1, fake_hal_power_off_count());
    CHECK_EQUAL(releases + 1, fake_hal_audio_release_count());
}

static void the_sleep_timer_silences_the_music_before_cutting_power(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    open_setting(SETTINGS_SLEEP_INDEX);
    CHECK(title_is("Sleep timer"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK_EQUAL(HAL_AUDIO_PLAYING, fake_hal_audio_state());
    wait_ms(FIFTEEN_MINUTES_MS);
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(1, fake_hal_power_off_count());
    CHECK_EQUAL(HAL_AUDIO_PAUSED, fake_hal_audio_state_at_power_off());
}

static void sleep_fade_tracks_the_deadline_and_off_cancels_it(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    open_setting(SETTINGS_SLEEP_INDEX);
    move_down(1);
    tap(KEY_PLAY);
    wait_ms(FIFTEEN_MINUTES_MS - 30000);
    CHECK(fake_hal_audio_sleep_remaining() <= 30000);
    CHECK(fake_hal_audio_sleep_remaining() > 29000);
    CHECK_EQUAL(0, fake_hal_power_off_count());
    const DebugScriptRun *run = run_script("build any\nset Sleep timer=Off\n", 100);
    CHECK_EQUAL(DEBUG_LINE_OK, run->status[1]);
    CHECK_EQUAL(UINT32_MAX, fake_hal_audio_sleep_remaining());
    CHECK(fake_hal_audio_queued_path() != NULL);
}

static void end_of_track_sleep_does_not_start_the_queued_song(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    open_setting(SETTINGS_SLEEP_INDEX);
    move_down(7);
    tap(KEY_PLAY);
    CHECK(fake_hal_audio_queued_path() == NULL);
    fake_hal_audio_finish_track();
    step();
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(1, fake_hal_power_off_count());
}

static void end_of_track_sleep_chosen_while_idle_waits_for_a_track_to_end(void)
{
    start_app_with_library();
    open_setting(SETTINGS_SLEEP_INDEX);
    move_down(7);
    tap(KEY_PLAY);
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(0, fake_hal_power_off_count());
    hold_back();
    move_up(HOME_SETTINGS_INDEX);
    play_first_album_track();
    CHECK_EQUAL(HAL_AUDIO_PLAYING, fake_hal_audio_state());
    CHECK(fake_hal_audio_queued_path() == NULL);
    fake_hal_audio_finish_track();
    step();
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(1, fake_hal_power_off_count());
}

static void a_one_second_power_hold_only_turns_the_screen_off(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_for(KEY_POWER, 1000);
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(0, fake_hal_power_off_count());
    CHECK(!fake_hal_display_on());
}

static void a_slightly_long_press_wakes_the_screen_without_switching_off(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    hold_for(KEY_POWER, 1000);
    wait_ms(300);
    CHECK_EQUAL(0, fake_hal_power_off_count());
    CHECK(fake_hal_display_on());
}

static void a_volume_hold_keeps_changing_the_volume(void)
{
    start_app_with_library();
    play_first_album_track();
    use_default_volume_holds();
    uint8_t volume = fake_hal_audio_volume();
    tap(KEY_VOLUME_UP);
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume + 2, fake_hal_audio_volume());
    wait_ms(500);
    fake_hal_queue_transition(KEY_VOLUME_UP, true, now_ms);
    for (int count = 0; count < 16; count++) {
        wait_ms(50);
    }
    fake_hal_queue_transition(KEY_VOLUME_UP, false, now_ms);
    wait_ms(10);
    CHECK(fake_hal_audio_volume() > volume + 4);
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    uint8_t raised = fake_hal_audio_volume();
    wait_ms(500);
    press_key(KEY_VOLUME_UP);
    release_key(KEY_VOLUME_UP);
    press_key(KEY_VOLUME_UP);
    keep_holding(400);
    release_key(KEY_VOLUME_UP);
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    CHECK_EQUAL(raised, fake_hal_audio_volume());
    wait_ms(500);
    tap(KEY_VOLUME_UP);
    uint8_t after_tap = fake_hal_audio_volume();
    press_key(KEY_VOLUME_DOWN);
    keep_holding(800);
    release_key(KEY_VOLUME_DOWN);
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    CHECK(fake_hal_audio_volume() + 2 < after_tap);
}

static void a_volume_hold_skips_and_tap_hold_scrolls_with_the_screen_off(void)
{
    for (int from_home = 0; from_home < 2; from_home++) {
        start_app_with_library();
        play_first_album_track();
        use_default_volume_holds();
        if (from_home) {
            hold_back();
            CHECK(title_is("Home"));
        }
        tap(KEY_POWER);
        CHECK(!fake_hal_display_on());
        uint8_t volume = fake_hal_audio_volume();
        press_key(KEY_VOLUME_UP);
        keep_holding(1200);
        release_key(KEY_VOLUME_UP);
        CHECK(fake_hal_audio_volume() > volume + 3);
        CHECK(playing_path_is(HELLS_BELLS_PATH));
        CHECK(!fake_hal_display_on());
        uint8_t raised = fake_hal_audio_volume();
        wait_ms(500);
        press_key(KEY_VOLUME_DOWN);
        keep_holding(1200);
        release_key(KEY_VOLUME_DOWN);
        CHECK(fake_hal_audio_volume() + 3 < raised);
        CHECK(playing_path_is(HELLS_BELLS_PATH));
        CHECK(!fake_hal_display_on());
        uint8_t steady = fake_hal_audio_volume();
        wait_ms(500);
        press_key(KEY_VOLUME_UP);
        release_key(KEY_VOLUME_UP);
        press_key(KEY_VOLUME_UP);
        keep_holding(400);
        release_key(KEY_VOLUME_UP);
        CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
        CHECK_EQUAL(steady, fake_hal_audio_volume());
        CHECK(!fake_hal_display_on());
        wait_ms(500);
        press_key(KEY_VOLUME_DOWN);
        release_key(KEY_VOLUME_DOWN);
        press_key(KEY_VOLUME_DOWN);
        keep_holding(400);
        release_key(KEY_VOLUME_DOWN);
        CHECK(playing_path_is(HELLS_BELLS_PATH));
        CHECK_EQUAL(steady, fake_hal_audio_volume());
        CHECK(!fake_hal_display_on());
        wait_ms(500);
        int seeks = fake_hal_audio_seek_count();
        press_key(KEY_VOLUME_UP);
        release_key(KEY_VOLUME_UP);
        press_key(KEY_VOLUME_UP);
        keep_holding(1100);
        release_key(KEY_VOLUME_UP);
        CHECK(fake_hal_audio_seek_count() > seeks);
        CHECK(playing_path_is(HELLS_BELLS_PATH));
        CHECK_EQUAL(steady, fake_hal_audio_volume());
        CHECK(!fake_hal_display_on());
    }
}

static void volume_holds_keep_overrides_and_respect_shared_clock_controls(void)
{
    start_app_with_library();
    play_first_album_track();
    app_settings.settings.button_actions[PLAYBACK_VOLUME_UP_HOLD] = BUTTON_ACTION_NEXT;
    app_use_screen_key_behaviors();
    uint8_t volume = fake_hal_audio_volume();
    press_key(KEY_VOLUME_UP);
    keep_holding(1000);
    release_key(KEY_VOLUME_UP);
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    use_default_volume_holds();
    CHECK(
        app_apply_action(screen_action_push(&app_screens.modules.format.set_clock.screen), now_ms));
    app_screen_changed();
    CHECK(title_is("Date & time"));
    CHECK_EQUAL(0, app_input_state.keys.config.long_press_ms[KEY_VOLUME_UP]);
    uint8_t before_clock = fake_hal_audio_volume();
    press_key(KEY_VOLUME_UP);
    keep_holding(800);
    release_key(KEY_VOLUME_UP);
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    if (BOARD_INPUT_HAS_WHEEL) {
        CHECK(fake_hal_audio_volume() > before_clock + 2);
        uint8_t raised = fake_hal_audio_volume();
        wait_ms(500);
        press_key(KEY_VOLUME_DOWN);
        release_key(KEY_VOLUME_DOWN);
        press_key(KEY_VOLUME_DOWN);
        keep_holding(400);
        release_key(KEY_VOLUME_DOWN);
        CHECK(playing_path_is(HELLS_BELLS_PATH));
        CHECK_EQUAL(raised, fake_hal_audio_volume());
    } else {
        CHECK_EQUAL(before_clock, fake_hal_audio_volume());
    }
    CHECK(title_is("Date & time"));
}

static void keys_are_ignored_while_saying_goodbye(void)
{
    start_app_with_library();
    hold_power();
    const char *title = app_screen_title();
    tap(KEY_PLAY);
    CHECK(title_is(title));
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(1, fake_hal_power_off_count());
}

static void the_splash_ignores_keys_until_it_ends(void)
{
    start_app();
    app_show_splash();
    step();
    tap(KEY_PLAY);
    CHECK(title_is("Home"));
    wait_ms(WIRE_BOOT_OPEN_MS);
    tap(KEY_PLAY);
    CHECK(title_is("Music"));
}

static void a_key_press_dismisses_the_boot_splash_without_activating_home(void)
{
    start_app();
    app_show_splash();
    step();
    CHECK(app_fade_running());
    fake_hal_queue_transition(KEY_PLAY, true, now_ms);
    wait_ms(20);
    CHECK(!app_fade_running());
    CHECK(title_is("Home"));
    fake_hal_queue_transition(KEY_PLAY, false, now_ms);
    wait_ms(20);
    CHECK(title_is("Home"));
    tap(KEY_PLAY);
    CHECK(title_is("Music"));
}

static void releasing_a_held_key_does_not_dismiss_the_boot_splash(void)
{
    start_app();
    fake_hal_queue_transition(KEY_POWER, true, now_ms);
    wait_ms(20);
    app_show_splash();
    step();
    CHECK(app_fade_running());
    fake_hal_queue_transition(KEY_POWER, false, now_ms);
    wait_ms(20);
    CHECK(app_fade_running());
    CHECK(title_is("Home"));
}

static void holding_power_during_the_boot_splash_still_powers_off(void)
{
    start_app();
    app_show_splash();
    step();
    CHECK(app_fade_running());
    hold_power();
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(1, fake_hal_power_off_count());
}

static void the_start_animation_keeps_the_screen_clock(void)
{
    start_app();
    step();
    settle_motion();
    app_show_splash();
    for (int frame = 0; frame < WIRE_BOOT_OPEN_MS / FRAME_PACER_ACTIVE_MS; frame++) {
        wait_ms(FRAME_PACER_ACTIVE_MS);
        CHECK_EQUAL(96, hal_system_clock_mhz());
    }
}

static void start_with_the_animation_off(void)
{
    start_app();
    SettingsStore store;
    settings_store_load(&store);
    store.settings.startup_animation = false;
    CHECK(settings_store_save(&store));
    restart_app();
}

static void the_splash_draws_over_the_home_screen(void)
{
    start_with_the_animation_off();
    app_show_splash();
    wait_ms(SPLASH_FADE_MS);
    Rect content = theme_content_area(expected_theme());
    CHECK_EQUAL(expected_theme()->colors.background, fake_hal_pixel(content.x + 2, content.y + 4));
}

static bool wire_horizon_shown(void)
{
    const Theme *theme = expected_theme();
    Rect screen = {0, 0, theme->metrics.screen_width, theme->metrics.screen_height};
    SplashStack stack = board_splash_stack(theme, screen);
    int horizon = stack.label.y + stack.label.height + theme->metrics.padding;
    Color rule = color_between(theme->colors.backdrop_bottom, theme->colors.accent, 1, 2);
    return fake_hal_pixel(theme->metrics.screen_width / 2, horizon) == rule;
}

static void the_plain_splash_runs_its_own_length(void)
{
    wait_ms(SPLASH_MS / 2);
    CHECK(!wire_horizon_shown());
    tap(KEY_PLAY);
    CHECK(title_is("Home"));
    wait_ms(SPLASH_MS);
    tap(KEY_PLAY);
    CHECK(title_is("Music"));
}

static void the_start_flies_in_a_wireframe_and_hands_over_to_home_sooner(void)
{
    start_app();
    app_show_splash();
    wait_ms(WIRE_BOOT_OPEN_MS - 40);
    CHECK(wire_horizon_shown());
    wait_ms(40);
    tap(KEY_PLAY);
    CHECK(title_is("Music"));
}

static void a_start_after_a_notice_keeps_the_plain_splash(void)
{
    start_app();
    app_show_notice(FIRMWARE_SHORT_NAME, "Notice");
    app_show_splash();
    the_plain_splash_runs_its_own_length();
}

static void a_start_with_the_animation_off_keeps_the_plain_splash(void)
{
    start_with_the_animation_off();
    app_show_splash();
    the_plain_splash_runs_its_own_length();
}

static bool toast_is(const char *expected)
{
    return app_toast_text() != NULL && strcmp(expected, app_toast_text()) == 0;
}

static void a_refused_track_says_why_it_was_skipped(void)
{
    start_app_with_library();
    fake_hal_audio_set_refusal(
        (HalAudioRefusal){.problem = HAL_AUDIO_PROBLEM_RATE, .sample_rate = 192000});
    fake_hal_audio_refuse_plays(1);
    play_first_album_track();
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    CHECK(toast_is("192 kHz isn't supported"));
}

static uint32_t events_of(DebugEventKind kind, uint32_t since);

static void a_refused_track_is_logged_with_its_problem_and_track_and_kept_outside_the_ring(void)
{
    start_app_with_library();
    uint32_t before = debug_loop_log()->recorded;
    uint32_t kept = debug_loop_refusals()->count;
    fake_hal_audio_set_refusal((HalAudioRefusal){.problem = HAL_AUDIO_PROBLEM_UNREADABLE});
    fake_hal_audio_refuse_plays(1);
    play_first_album_track();
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    CHECK_EQUAL(1, events_of(DEBUG_EVENT_REFUSAL, before));
    uint32_t refused = app_player_status().track - 1;
    uint32_t value = HAL_AUDIO_PROBLEM_UNREADABLE | refused << 8;
    CHECK_EQUAL(kept + 1, debug_loop_refusals()->count);
    CHECK_EQUAL(value, debug_loop_refusals()->value);
    app_release_audio();
    hal_audio_release();
    app_start_after_storage();
    step();
    CHECK_EQUAL(1, events_of(DEBUG_EVENT_REFUSAL, before));
    CHECK_EQUAL(kept + 1, debug_loop_refusals()->count);
}

static void a_refused_track_after_a_storage_restart_still_says_why(void)
{
    start_app_with_library();
    fake_hal_audio_set_refusal(
        (HalAudioRefusal){.problem = HAL_AUDIO_PROBLEM_RATE, .sample_rate = 192000});
    fake_hal_audio_refuse_plays(1);
    play_first_album_track();
    CHECK(toast_is("192 kHz isn't supported"));
    wait_ms(TOAST_DURATION_MS + 100);
    app_release_audio();
    hal_audio_release();
    app_start_after_storage();
    step();
    fake_hal_audio_set_refusal((HalAudioRefusal){.problem = HAL_AUDIO_PROBLEM_UNREADABLE});
    fake_hal_audio_refuse_plays(1);
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    tap(KEY_PLAY);
    CHECK(toast_is("Couldn't read track"));
}

static void formatting_a_paused_card_clears_the_library_and_saved_playback_state(void)
{
    start_app_with_library();
    fake_hal_set_card(
        (HalCardInfo){.present = true, .sectors = 64u * 2 * 1024 * 1024, .generation = 1}, true);
    fake_hal_set_battery((HalBattery){.known = true, .percent = 80, .millivolts = 3900});
    static const uint8_t stale[16] = {1};
    fake_hal_add_file("/" FIRMWARE_DATA_DIRECTORY "/mixes.bin", stale, sizeof stale);
    play_first_album_track();
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    hold_back();
    move_down(HOME_SETTINGS_INDEX + (app_player_status().has_track ? 2 : 0));
    tap(KEY_PLAY);
    move_down(SETTINGS_LIBRARY_GROUP);
    tap(KEY_PLAY);
    move_up(1);
    tap(KEY_PLAY);
    CHECK(title_is("Format card"));
    tap(KEY_PLAY);
    tap(KEY_VOLUME_UP);
    tap(KEY_PLAY);
    CHECK_EQUAL(1, fake_hal_card_formats());
    CHECK(!app_player_status().has_track);
    CHECK_EQUAL(PLAYER_IDLE, app_player_status().state);
    CHECK(title_is("Home"));
    CHECK(toast_is("Card formatted"));
    app_start();
    CHECK(!app_player_status().has_track);
    uint32_t size = 0;
    CHECK(fake_hal_file_bytes("/" FIRMWARE_DATA_DIRECTORY "/session.bin", &size) == NULL);
    CHECK(fake_hal_file_bytes("/" FIRMWARE_DATA_DIRECTORY "/mixes.bin", &size) == NULL);
}

static void rescanning_without_a_card_says_so(void)
{
    start_app_with_library();
    open_setting(SETTINGS_RESCAN_INDEX);
    step();
    CHECK_EQUAL(0, fake_hal_scratch_borrow_count());
    CHECK(toast_is("No music found"));
}

static void a_rescan_of_an_empty_card_writes_an_empty_library(void)
{
    start_app_with_library();
    fake_hal_set_empty_card(true);
    app_request_rescan();
    CHECK_EQUAL(0, fake_hal_scratch_borrow_count());
    step();
    CHECK_EQUAL(1, fake_hal_scratch_borrow_count());
    CHECK_EQUAL(200, fake_hal_scratch_clock_mhz());
    CHECK_EQUAL(96, hal_system_clock_mhz());
    CHECK_EQUAL(0, fake_hal_scratch_outstanding());
    CHECK(fake_hal_library_writes() > 0);
    CHECK(toast_is("Library: 0 tracks"));
}

static void start_on_a_fresh_card(HalReserveResult result)
{
    fake_hal_reset();
    plain_center = false;
    fake_hal_set_empty_card(true);
    fake_hal_set_reserve_result(result);
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
    while (app_preparing()) {
        step();
    }
}

static void a_fresh_card_gets_the_player_files_and_a_first_scan(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    CHECK_EQUAL(4096, fake_hal_reserved_size("/" FIRMWARE_DATA_DIRECTORY "/settings.bin"));
    CHECK_EQUAL(4096, fake_hal_reserved_size("/" FIRMWARE_DATA_DIRECTORY "/session.bin"));
    CHECK_EQUAL(4096, fake_hal_reserved_size("/" FIRMWARE_DATA_DIRECTORY "/favorites.bin"));
    CHECK_EQUAL(4 * 1024 * 1024, fake_hal_reserved_size("/" FIRMWARE_DATA_DIRECTORY "/library.db"));
    uint32_t covers_size = fake_hal_reserved_size("/" FIRMWARE_DATA_DIRECTORY "/covers.bin");
    CHECK_EQUAL((BOARD_DISPLAY_HEIGHT == 240 ? 88 : 80) * 1024 * 1024, covers_size);
    CHECK((covers_size - COVERS_HEADER_SIZE) / (COVERS_ENTRY_SIZE + 4 + COVER_BUILD_RECORD_BYTES) >=
          750);
    CHECK_EQUAL(4096, fake_hal_reserved_size("/" FIRMWARE_DATA_DIRECTORY "/scan.bin"));
    CHECK_EQUAL(4096, fake_hal_reserved_size("/" FIRMWARE_DATA_DIRECTORY "/bluetooth.bin"));
    CHECK_EQUAL(4096, fake_hal_reserved_size("/" FIRMWARE_DATA_DIRECTORY "/favorite_added.bin"));
    step();
    CHECK_EQUAL(1, fake_hal_scratch_borrow_count());
    CHECK(toast_is("Library: 0 tracks"));
}

static void start_on_a_fresh_card_without_stepping(void)
{
    fake_hal_reset();
    plain_center = false;
    fake_hal_set_empty_card(true);
    fake_hal_set_reserve_result(HAL_RESERVE_CREATED);
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
}

static void starting_makes_no_files_before_the_first_step(void)
{
    start_on_a_fresh_card_without_stepping();
    CHECK_EQUAL(0, fake_hal_reserve_count());
    CHECK(app_preparing());
    CHECK(!fake_hal_display_on());
}

static void a_profile_file_made_while_preparing_storage_unblocks_profile_saves(void)
{
    start_app_with_library();
    app_stop();
    fake_hal_remove_internal_file(HEADPHONE_STORE_PATH);
    app_start();
    fake_hal_set_reserve_result(HAL_RESERVE_CREATED);
    CHECK(app_dac_settings().headphones_fixed);
    CHECK_EQUAL(0, hal_audio_headphones().ceiling);
    for (int steps = 0; steps < 16 && app_preparing(); steps++) {
        step();
    }
    CHECK(!app_preparing());
    uint32_t size = 0;
    CHECK(fake_hal_internal_file_bytes(HEADPHONE_STORE_PATH, &size) != NULL);
    CHECK(!app_dac_settings().headphones_fixed);
    CHECK_EQUAL(headphone_audio_defaults().ceiling, hal_audio_headphones().ceiling);
    SettingsStore saved;
    settings_store_load(&saved);
    CHECK(saved.settings.volume > 0);
    CHECK_EQUAL(saved.settings.volume, app_player_status().wired_volume);
    CHECK_EQUAL(saved.settings.volume, fake_hal_audio_volume());
}

static void each_big_file_is_made_in_its_own_step_after_the_screen_is_lit(void)
{
    start_on_a_fresh_card_without_stepping();
    app_draw_start();
    CHECK(fake_hal_display_on());
    CHECK_EQUAL(0, fake_hal_reserve_count());
    step();
    CHECK(fake_hal_display_on());
    CHECK(app_preparing());
    CHECK_EQUAL(1, fake_hal_reserve_count());
    step();
    CHECK_EQUAL(2, fake_hal_reserve_count());
    step();
    CHECK_EQUAL(card_files_count(), fake_hal_reserve_count());
    CHECK(app_preparing());
    step();
    CHECK_EQUAL(card_files_count() + 2, fake_hal_reserve_count());
    CHECK_EQUAL(HIDDEN_TRACKS_FILE_BYTES, fake_hal_reserved_size(HIDDEN_TRACKS_PATH));
    CHECK_EQUAL(1, fake_hal_scratch_borrow_count());
}

static void a_card_with_the_files_is_prepared_within_the_first_step(void)
{
    start_app();
    CHECK(app_preparing());
    step();
    CHECK(!app_preparing());
    CHECK(fake_hal_display_on());
}

static void a_card_that_has_the_files_is_not_rescanned(void)
{
    start_on_a_fresh_card(HAL_RESERVE_EXISTS);
    CHECK_EQUAL(card_files_count(), fake_hal_reserve_count());
    step();
    CHECK_EQUAL(0, fake_hal_scratch_borrow_count());
}

static void unchanged_music_is_not_rescanned_after_usb(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    CHECK_EQUAL(1, fake_hal_scratch_borrow_count());
    app_request_rescan_if_music_changed();
    step();
    CHECK_EQUAL(1, fake_hal_scratch_borrow_count());
}

static void a_new_firmware_refreshes_artwork_without_rescanning_tracks(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    wait_ms(3000);
    CHECK(fake_hal_covers_writes() > 0);
    fake_hal_set_version("newer");
    int walks_before = fake_hal_dir_open_count();
    int scans_before = fake_hal_scratch_borrow_count();
    int covers_before = fake_hal_covers_writes();
    restart_app();
    step();
    CHECK(fake_hal_dir_open_count() > walks_before);
    CHECK_EQUAL(scans_before, fake_hal_scratch_borrow_count());
    CHECK(!music_check_firmware_is_new());
    CHECK(music_check_covers_pending());
    static uint8_t stale[MISSING_FONTS_COUNT_BYTES] = {7};
    fake_hal_add_file(MISSING_FONTS_COUNT_PATH, stale, sizeof stale);
    int walks_checked = fake_hal_dir_open_count();
    restart_app();
    step();
    wait_ms(3000);
    CHECK(fake_hal_covers_writes() > covers_before);
    CHECK(!music_check_covers_pending());
    uint32_t count_size;
    const uint8_t *count = fake_hal_file_bytes(MISSING_FONTS_COUNT_PATH, &count_size);
    CHECK(count != NULL && count_size == sizeof stale && count[0] == 0);
    int walks_after = fake_hal_dir_open_count();
    CHECK_EQUAL(walks_checked, walks_after);
    restart_app();
    step();
    CHECK_EQUAL(walks_after, fake_hal_dir_open_count());
}

static void the_music_check_after_usb_says_so_before_walking_the_card(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    int presents = fake_hal_present_count();
    app_request_rescan_if_music_changed();
    step();
    CHECK(fake_hal_presents_at_last_dir_open() > presents);
}

static void a_new_firmware_rescans_music_that_changed(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    static const uint8_t BLANK[16] = {0};
    CHECK(hal_file_write_at("/" FIRMWARE_DATA_DIRECTORY "/scan.bin", 0, BLANK, sizeof BLANK));
    fake_hal_set_version("newer");
    restart_app();
    step();
    CHECK_EQUAL(2, fake_hal_scratch_borrow_count());
}

static uint16_t stored_library_version(void)
{
    HalFile file;
    uint8_t bytes[2] = {0, 0};
    CHECK(hal_file_open(&file, "/" FIRMWARE_DATA_DIRECTORY "/library.db"));
    CHECK(hal_file_read(file, 4, bytes, sizeof bytes));
    hal_file_close(&file);
    return (uint16_t)(bytes[0] | bytes[1] << 8);
}

static void a_new_firmware_rebuilds_a_version_one_library(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    static const uint8_t OLD_VERSION[2] = {1, 0};
    CHECK(hal_file_write_at("/" FIRMWARE_DATA_DIRECTORY "/library.db", 4, OLD_VERSION,
                            sizeof OLD_VERSION));
    fake_hal_set_version("newer");
    restart_app();
    step();
    CHECK_EQUAL(2, fake_hal_scratch_borrow_count());
    CHECK_EQUAL(2, stored_library_version());
}

static void write_library_header(uint32_t offset, const uint8_t *bytes, uint32_t size)
{
    CHECK(hal_file_write_at("/" FIRMWARE_DATA_DIRECTORY "/library.db", offset, bytes, size));
}

static void a_version_one_library_is_rebuilt_at_start_by_the_same_firmware(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    static const uint8_t OLD_VERSION[2] = {1, 0};
    write_library_header(4, OLD_VERSION, sizeof OLD_VERSION);
    restart_app();
    step();
    CHECK_EQUAL(2, fake_hal_scratch_borrow_count());
    CHECK_EQUAL(2, stored_library_version());
}

static void a_damaged_library_is_rebuilt_at_start_by_the_same_firmware(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    static const uint8_t DAMAGED[4] = {'X', 'X', 'X', 'X'};
    write_library_header(0, DAMAGED, sizeof DAMAGED);
    restart_app();
    step();
    CHECK_EQUAL(2, fake_hal_scratch_borrow_count());
    CHECK_EQUAL(2, stored_library_version());
}

static void a_rebuilt_library_that_still_cannot_be_read_is_not_rebuilt_again(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    static const uint8_t OLD_VERSION[2] = {1, 0};
    write_library_header(4, OLD_VERSION, sizeof OLD_VERSION);
    fake_hal_damage_file_writes("/" FIRMWARE_DATA_DIRECTORY "/library.db", 4, 9);
    restart_app();
    step();
    CHECK_EQUAL(2, fake_hal_scratch_borrow_count());
    CHECK_EQUAL(9, stored_library_version());
    int writes = fake_hal_library_writes();
    for (int count = 0; count < 6; count++) {
        step();
    }
    CHECK_EQUAL(writes, fake_hal_library_writes());
    CHECK_EQUAL(2, fake_hal_scratch_borrow_count());
}

static void a_refused_library_on_a_changed_card_is_rebuilt_after_an_earlier_rebuild(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    static const uint8_t OLD_VERSION[2] = {1, 0};
    write_library_header(4, OLD_VERSION, sizeof OLD_VERSION);
    app_start_after_storage();
    app_request_rescan_if_music_changed();
    while (app_preparing()) {
        step();
    }
    step();
    CHECK_EQUAL(2, fake_hal_scratch_borrow_count());
    CHECK_EQUAL(2, stored_library_version());
}

static void a_new_firmware_rebuilds_a_library_no_build_finished(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    static const uint8_t NO_MAGIC[4] = {0, 0, 0, 0};
    write_library_header(0, NO_MAGIC, sizeof NO_MAGIC);
    fake_hal_set_version("newer");
    restart_app();
    step();
    CHECK_EQUAL(2, fake_hal_scratch_borrow_count());
    CHECK_EQUAL(2, stored_library_version());
}

static void a_library_no_build_finished_waits_for_new_music(void)
{
    start_app();
    step();
    for (int count = 0; count < 6; count++) {
        step();
    }
    CHECK_EQUAL(0, fake_hal_scratch_borrow_count());
}

static void a_start_rebuild_that_fails_waits_for_the_next_start(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    static const uint8_t OLD_VERSION[2] = {1, 0};
    write_library_header(4, OLD_VERSION, sizeof OLD_VERSION);
    fake_hal_refuse_scratch(true);
    restart_app();
    step();
    CHECK_EQUAL(2, fake_hal_scratch_borrow_count());
    for (int count = 0; count < 6; count++) {
        step();
    }
    CHECK_EQUAL(2, fake_hal_scratch_borrow_count());
    fake_hal_refuse_scratch(false);
    restart_app();
    step();
    CHECK_EQUAL(3, fake_hal_scratch_borrow_count());
    CHECK_EQUAL(2, stored_library_version());
}

static void a_check_that_cannot_load_its_module_neither_rebuilds_nor_repeats(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    fake_hal_set_version("newer");
    fake_hal_break_module(SCREEN_MODULE_EQUALIZER, true);
    restart_app();
    step();
    CHECK_EQUAL(1, fake_hal_scratch_borrow_count());
    int writes = fake_hal_library_writes();
    for (int count = 0; count < 6; count++) {
        step();
    }
    CHECK_EQUAL(writes, fake_hal_library_writes());
    CHECK_EQUAL(1, fake_hal_scratch_borrow_count());
    fake_hal_break_module(SCREEN_MODULE_EQUALIZER, false);
}

static void a_different_stored_fingerprint_is_rescanned_after_usb(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    static const uint8_t BLANK[16] = {0};
    CHECK(hal_file_write_at("/" FIRMWARE_DATA_DIRECTORY "/scan.bin", 0, BLANK, sizeof BLANK));
    app_request_rescan_if_music_changed();
    step();
    CHECK_EQUAL(2, fake_hal_scratch_borrow_count());
}

static void manual_scans_defer_changed_music_until_requested(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    SettingsStore store;
    settings_store_load(&store);
    store.settings.manual_scan = true;
    CHECK(settings_store_save(&store));
    restart_app();
    step();
    int before = fake_hal_scratch_borrow_count();
    static const uint8_t BLANK[16] = {0};
    CHECK(hal_file_write_at("/" FIRMWARE_DATA_DIRECTORY "/scan.bin", 0, BLANK, sizeof BLANK));
    int opens = fake_hal_dir_open_count();
    app_request_rescan_if_music_changed();
    step();
    CHECK_EQUAL(opens, fake_hal_dir_open_count());
    CHECK_EQUAL(before, fake_hal_scratch_borrow_count());
    CHECK(toast_is("Auto rescan off. Rescan in Settings"));
    app_request_rescan();
    step();
    CHECK(fake_hal_dir_open_count() > opens);
    CHECK_EQUAL(before + 1, fake_hal_scratch_borrow_count());
}

static void a_card_that_cannot_be_walked_is_rescanned_after_usb(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    fake_hal_set_empty_card(false);
    app_request_rescan_if_music_changed();
    step();
    CHECK(toast_is("No music found"));
}

static void mark_scan_stopped(uint8_t attempts)
{
    const uint8_t bytes[8] = {'D', 'S', 'S', 'G', 1, attempts, 0, 0};
    CHECK(hal_file_write_at(MUSIC_CHECK_PATH, SCAN_GUARD_OFFSET, bytes, sizeof bytes));
}

static uint8_t saved_guard_byte(uint32_t index)
{
    HalFile file;
    uint8_t byte = 0xFF;
    CHECK(hal_file_open(&file, MUSIC_CHECK_PATH));
    CHECK(hal_file_read(file, SCAN_GUARD_OFFSET + index, &byte, 1));
    hal_file_close(&file);
    return byte;
}

static void wait_with_an_update(void)
{
    static const uint8_t IMAGE[16] = {1};
    CHECK(hal_internal_file_write("/" FIRMWARE_UPDATE_FILE, IMAGE, sizeof IMAGE));
}

static void a_scan_cut_short_runs_again_at_the_next_start(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    CHECK_EQUAL(0, saved_guard_byte(SCAN_GUARD_RUNNING_BYTE));
    mark_scan_stopped(1);
    restart_app();
    step();
    CHECK_EQUAL(2, fake_hal_scratch_borrow_count());
    CHECK_EQUAL(0, saved_guard_byte(SCAN_GUARD_RUNNING_BYTE));
    CHECK(toast_is("Library: 0 tracks"));
}

static void a_requested_rescan_of_unchanged_music_says_the_library_is_up_to_date(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    CHECK_EQUAL(1, fake_hal_scratch_borrow_count());
    app_request_rescan();
    step();
    CHECK_EQUAL(1, fake_hal_scratch_borrow_count());
    CHECK(toast_is("Library is up to date"));
}

static void the_rescan_row_rebuilds_even_when_the_music_is_unchanged(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    use_plain_buttons();
    restart_app();
    step();
    open_setting(SETTINGS_RESCAN_INDEX);
    step();
    CHECK_EQUAL(2, fake_hal_scratch_borrow_count());
    CHECK(toast_is("Library: 0 tracks"));
}

static void a_requested_rescan_after_a_cut_short_scan_rebuilds_the_library(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    mark_scan_stopped(2);
    app_request_rescan();
    step();
    CHECK_EQUAL(2, fake_hal_scratch_borrow_count());
    CHECK(toast_is("Library: 0 tracks"));
}

static bool scan_text_is_known(const char *text)
{
    static const char *const KNOWN[] = {
        "Changes found, scanning library...",
        "scanning library...",
        "Starting...",
        "Sorting... 0%",
        "Saving library... 0%",
        "Saving library... 99%",
        "Sorting... 99%",
    };
    for (size_t index = 0; index < sizeof KNOWN / sizeof KNOWN[0]; index++) {
        if (strcmp(text, KNOWN[index]) == 0) {
            return true;
        }
    }
    return false;
}

static void a_scan_notice_redraws_the_text_it_was_given(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    mark_scan_stopped(2);
    app_request_rescan();
    text_spy_reset();
    step();
    CHECK(text_shown("Sorting... 0%"));
    CHECK(text_shown("Saving library... 0%"));
    int scan_texts = 0;
    for (int index = 0; index < text_spy_count(); index++) {
        const char *shown = text_spy_entry(index)->shown;
        bool scan = strstr(shown, "...") != NULL || strstr(shown, "%") != NULL;
        if (scan) {
            CHECK(scan_text_is_known(shown));
            scan_texts++;
        }
    }
    CHECK(scan_texts >= 2);
}

static void a_requested_rescan_after_a_firmware_update_rebuilds_the_library(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    fake_hal_set_version("newer");
    app_request_rescan();
    step();
    CHECK_EQUAL(2, fake_hal_scratch_borrow_count());
}

static void background_covers_wait_while_music_plays_or_is_briefly_paused(void)
{
    start_app_with_library();
    const uint8_t pending[8] = {'D', 'S', 'S', 'G', 0, 1, 0, 1};
    CHECK(hal_file_write_at(MUSIC_CHECK_PATH, SCAN_GUARD_OFFSET, pending, sizeof pending));
    restart_app();
    step();
    play_first_album_track();
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    int covers = fake_hal_covers_writes();
    now_ms += 3000;
    step();
    CHECK_EQUAL(covers, fake_hal_covers_writes());
    CHECK_EQUAL(1, saved_guard_byte(SCAN_GUARD_COVERS_BYTE));
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    now_ms += 3000;
    step();
    CHECK_EQUAL(covers, fake_hal_covers_writes());
    now_ms += 60000;
    step();
    CHECK(fake_hal_covers_writes() > covers);
    CHECK_EQUAL(0, saved_guard_byte(SCAN_GUARD_COVERS_BYTE));
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
}

static void covers_left_pending_resume_after_a_restart(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    CHECK_EQUAL(SCAN_GUARD_COVERS_PENDING | SCAN_GUARD_REFRESH_FONTS,
                saved_guard_byte(SCAN_GUARD_COVERS_BYTE));
    restart_app();
    step();
    int covers = fake_hal_covers_writes();
    now_ms += 3000;
    step();
    CHECK(fake_hal_covers_writes() > covers);
    CHECK_EQUAL(0, saved_guard_byte(SCAN_GUARD_COVERS_BYTE));
}

static void after_three_scans_cut_short_the_next_start_scans_without_covers(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    int covers = fake_hal_covers_writes();
    mark_scan_stopped(SCAN_GUARD_RETRIES);
    restart_app();
    step();
    CHECK_EQUAL(2, fake_hal_scratch_borrow_count());
    CHECK(toast_is("Library: 0 tracks"));
    now_ms += 3000;
    step();
    CHECK_EQUAL(covers, fake_hal_covers_writes());
}

static void a_start_after_the_coverless_scan_was_cut_short_scans_nothing(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    mark_scan_stopped(SCAN_GUARD_RETRIES + 1);
    fake_hal_set_version("newer");
    int walks = fake_hal_dir_open_count();
    restart_app();
    step();
    CHECK_EQUAL(1, fake_hal_scratch_borrow_count());
    CHECK_EQUAL(walks, fake_hal_dir_open_count());
}

static void a_requested_rescan_after_scans_were_given_up_reads_covers(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    mark_scan_stopped(SCAN_GUARD_RETRIES + 1);
    restart_app();
    step();
    int covers = fake_hal_covers_writes();
    app_request_rescan();
    step();
    CHECK_EQUAL(2, fake_hal_scratch_borrow_count());
    CHECK(toast_is("Library: 0 tracks"));
    now_ms += 3000;
    step();
    CHECK(fake_hal_covers_writes() > covers);
}

static void changed_music_after_scans_were_given_up_is_scanned_with_covers(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    static const uint8_t BLANK[16] = {0};
    CHECK(hal_file_write_at(MUSIC_CHECK_PATH, 0, BLANK, sizeof BLANK));
    mark_scan_stopped(SCAN_GUARD_RETRIES + 1);
    restart_app();
    step();
    app_request_rescan_if_music_changed();
    step();
    CHECK_EQUAL(2, fake_hal_scratch_borrow_count());
    CHECK(toast_is("Library: 0 tracks"));
}

static void a_waiting_update_comes_before_the_first_scan(void)
{
    fake_hal_reset();
    fake_hal_set_empty_card(true);
    wait_with_an_update();
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
    while (app_preparing()) {
        step();
    }
    step();
    CHECK_EQUAL(0, fake_hal_scratch_borrow_count());
}

static void a_waiting_update_comes_before_a_scan_cut_short(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    mark_scan_stopped(1);
    fake_hal_set_version("newer");
    wait_with_an_update();
    restart_app();
    step();
    CHECK_EQUAL(1, fake_hal_scratch_borrow_count());
}

static void a_full_card_says_it_is_full(void)
{
    start_on_a_fresh_card(HAL_RESERVE_NO_SPACE);
    step();
    CHECK_EQUAL(0, fake_hal_scratch_borrow_count());
    CHECK(toast_is("Storage is full"));
}

static void a_rescan_after_an_installed_update_asks_for_a_restart(void)
{
    start_app_with_library();
    play_first_album_track();
    fake_hal_set_empty_card(true);
    fake_hal_set_restart_pending(true);
    app_request_rescan();
    step();
    CHECK_EQUAL(0, fake_hal_scratch_borrow_count());
    CHECK_EQUAL(0, fake_hal_library_writes());
    CHECK(toast_is("Restart to finish the update"));
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    CHECK_EQUAL(HAL_AUDIO_STOPPED, hal_audio_status().state);
}

static void the_music_check_after_an_installed_update_skips_the_walk(void)
{
    start_app_with_library();
    fake_hal_set_empty_card(true);
    fake_hal_set_restart_pending(true);
    int before = fake_hal_dir_open_count();
    app_request_rescan_if_music_changed();
    step();
    CHECK_EQUAL(before, fake_hal_dir_open_count());
    CHECK(toast_is("Restart to finish the update"));
}

static void a_rescan_without_scratch_memory_says_so(void)
{
    start_app_with_library();
    fake_hal_set_empty_card(true);
    fake_hal_refuse_scratch(true);
    app_request_rescan();
    step();
    fake_hal_refuse_scratch(false);
    CHECK(toast_is("No memory for the scan"));
}

static void a_failed_rescan_keeps_the_playback_position(void)
{
    start_app_with_library();
    play_first_album_track();
    uint32_t position = PLAYING_POSITION_MS / 2;
    fake_hal_audio_set_position(position);
    step();
    fake_hal_set_empty_card(true);
    fake_hal_refuse_scratch(true);
    app_request_rescan();
    step();
    CHECK(toast_is("No memory for the scan"));
    step();
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    CHECK_EQUAL(position, app_player_status().position_ms);
    app_start_after_storage();
    CHECK_EQUAL(position, app_player_status().position_ms);
}

static void a_successful_rescan_keeps_an_unloaded_players_seek(void)
{
    start_app_with_library();
    play_first_album_track();
    fake_hal_audio_set_position(10000);
    tap(KEY_PLAY);
    wait_ms(PLAYER_PAUSE_RELEASE_MS);
    CHECK_EQUAL(HAL_AUDIO_STOPPED, hal_audio_status().state);
    CHECK(app_player_status().position_ms > 0);
    headset(HAL_HEADSET_PREVIOUS);
    CHECK_EQUAL(0, app_player_status().position_ms);
    fake_hal_set_empty_card(true);
    fake_hal_preserve_library_on_rescan();
    app_request_rescan();
    step();
    CHECK_EQUAL(1, fake_hal_rescan_loads());
    CHECK(app_player_status().has_track);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    CHECK_EQUAL(0, app_player_status().position_ms);
}

static bool rescan_message_is(ScanResult result, const char *expected)
{
    char text[48];
    RescanOutcome outcome = {.result = result};
    return strcmp(expected, library_rescan_format(&outcome, false, text, sizeof text)) == 0;
}

static void each_way_a_scan_runs_out_has_its_own_message(void)
{
    CHECK(rescan_message_is(SCAN_OUT_OF_MEMORY, "Library too big for memory"));
    CHECK(rescan_message_is(SCAN_TOO_MANY, "Too many tracks"));
}

static void a_rescan_borrows_the_idle_audio_buffer_for_its_listing(void)
{
    start_app_with_library();
    fake_hal_set_empty_card(true);
    app_request_rescan();
    step();
    CHECK_EQUAL(1, fake_hal_listing_borrow_count());
}

static void a_rescan_rebuilds_the_covers_file_once_the_player_is_idle(void)
{
    start_app_with_library();
    fake_hal_set_empty_card(true);
    app_request_rescan();
    step();
    CHECK_EQUAL(0, fake_hal_covers_writes());
    CHECK(toast_is("Library: 0 tracks"));
    now_ms += 3000;
    step();
    CHECK(fake_hal_covers_writes() > 0);
}

static void settings_build_covers_runs_on_demand_and_reports_ready(void)
{
    start_app_with_library();
    int before = fake_hal_covers_writes();
    open_setting(SETTINGS_BUILD_COVERS_INDEX);
    step();
    CHECK(fake_hal_covers_writes() > before);
    CHECK(app_toast_text() != NULL);
    CHECK(app_toast_text() != NULL && strncmp(app_toast_text(), "Covers ready:", 13) == 0);
}

static void background_covers_run_on_dark_charge_screen_and_in_standby_on_usb_power(void)
{
    start_app_with_library();
    const uint8_t pending[8] = {'D', 'S', 'S', 'G', 0, 1, 0, 1};
    CHECK(hal_file_write_at(MUSIC_CHECK_PATH, SCAN_GUARD_OFFSET, pending, sizeof pending));
    Settings chosen = landscape_settings();
    chosen.standby_enabled = true;
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&chosen, bytes);
    CHECK(hal_internal_file_write(SETTINGS_STORE_PATH, bytes, sizeof bytes));
    restart_app();
    step();
    tap(KEY_POWER);
    CHECK(app_standby()->active);
    int covers = fake_hal_covers_writes();
    wait_ms(4000);
    CHECK_EQUAL(covers, fake_hal_covers_writes());
    CHECK_EQUAL(1, saved_guard_byte(SCAN_GUARD_COVERS_BYTE));
    fake_hal_set_battery(
        (HalBattery){.known = true, .percent = 64, .millivolts = 3900, .usb_power = true});
    wait_ms(FRAME_PACER_REST_MS);
    fake_hal_set_cable(false);
    wait_ms(FRAME_PACER_REST_MS);
    CHECK_EQUAL(covers, fake_hal_covers_writes());
    CHECK_EQUAL(1, saved_guard_byte(SCAN_GUARD_COVERS_BYTE));
    fake_hal_set_cable(true);
    wait_ms(FRAME_PACER_REST_MS);
    CHECK(fake_hal_covers_writes() > covers);
    CHECK_EQUAL(0, saved_guard_byte(SCAN_GUARD_COVERS_BYTE));
    fake_hal_set_battery((HalBattery){.known = true, .percent = 64, .millivolts = 3900});

    CHECK(hal_file_write_at(MUSIC_CHECK_PATH, SCAN_GUARD_OFFSET, pending, sizeof pending));
    fake_hal_set_cable(true);
    fake_hal_set_battery((HalBattery){
        .known = true, .percent = 64, .millivolts = 3900, .usb_power = true, .charging = true});
    restart_app();
    step();
    hold_power();
    wait_ms(GOODBYE_MS);
    CHECK(app_charging());
    int charge_covers = fake_hal_covers_writes();
    fake_hal_set_cable(false);
    wait_ms(CHARGE_LIT_MS);
    CHECK(!fake_hal_display_on());
    CHECK_EQUAL(charge_covers, fake_hal_covers_writes());
    CHECK_EQUAL(1, saved_guard_byte(SCAN_GUARD_COVERS_BYTE));
    fake_hal_set_cable(true);
    wait_ms(FRAME_PACER_REST_MS);
    CHECK(fake_hal_covers_writes() > charge_covers);
    CHECK_EQUAL(0, saved_guard_byte(SCAN_GUARD_COVERS_BYTE));
}

static void a_rescan_keeps_the_stall_watch_fed(void)
{
    start_app_with_library();
    fake_hal_set_empty_card(true);
    app_request_rescan();
    int before = fake_hal_keep_alive_count();
    step();
    CHECK(fake_hal_keep_alive_count() > before);
}

static void the_sleep_timer_turns_the_player_off(void)
{
    start_app_with_library();
    fake_hal_set_battery(
        (HalBattery){.known = true, .percent = 80, .millivolts = 3900, .usb_power = true});
    open_setting(SETTINGS_SLEEP_INDEX);
    CHECK(title_is("Sleep timer"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK(app_toast_text() != NULL);
    wait_ms(FIFTEEN_MINUTES_MS - 1000);
    CHECK(!app_charging());
    wait_ms(1000);
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(0, fake_hal_power_off_count());
    CHECK(app_charging());
}

static const HalBattery ON_USB = {
    .known = true, .percent = 64, .millivolts = 3900, .usb_power = true, .charging = true};

static void switching_off_on_usb_power_ends_the_sleep_timer(void)
{
    start_app_with_library();
    fake_hal_set_battery(ON_USB);
    open_setting(SETTINGS_SLEEP_INDEX);
    move_down(1);
    tap(KEY_PLAY);
    hold_power();
    wait_ms(GOODBYE_MS);
    CHECK(app_charging());
    wait_ms(2 * FIFTEEN_MINUTES_MS);
    hold_power();
    wait_ms(SPLASH_MS);
    wait_ms(GOODBYE_MS);
    CHECK(!app_charging());
}

static uint32_t saved_shutdown_generation(uint32_t position_ms)
{
    static FixtureLibrary fixture;
    Library *library = fixture_library_open(&fixture);
    PlayerStorage storage;
    SessionState session;
    player_storage_init(&storage);
    uint32_t count = library_count(library, LIBRARY_TRACKS);
    CHECK_EQUAL(STORE_READY,
                player_storage_load(&storage, library_fingerprint(library), count, &session));
    CHECK_EQUAL(position_ms, session.resume.position_ms);
    return storage.journal.generation;
}

static void charging_saves_the_final_position_once_after_the_farewell(void)
{
    for (int retry = 0; retry < 2; retry++) {
        start_app_with_library();
        play_first_album_track();
        fake_hal_set_battery(ON_USB);
        uint32_t before = saved_shutdown_generation(0);
        fake_hal_audio_set_position(PLAYING_POSITION_MS);
        fake_hal_fail_file_writes(retry ? PLAYER_SESSION_PATH : NULL);
        hold_power();
        fake_hal_fail_file_writes(NULL);
        uint32_t farewell = saved_shutdown_generation(retry ? 0 : PLAYING_POSITION_MS);
        CHECK_EQUAL(before + (retry ? 0 : 1), farewell);
        fake_hal_audio_set_position(PLAYING_POSITION_MS + 250);
        wait_ms(GOODBYE_MS);
        CHECK_EQUAL(farewell + 1, saved_shutdown_generation(PLAYING_POSITION_MS + 250));
    }
}

static void switching_off_on_usb_power_shows_the_charge_screen(void)
{
    start_app_with_library();
    play_first_album_track();
    fake_hal_audio_set_position(PLAYING_POSITION_MS);
    int releases = fake_hal_audio_release_count();
    fake_hal_set_battery(ON_USB);
    hold_power();
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(0, fake_hal_power_off_count());
    CHECK(app_charging());
    CHECK(fake_hal_display_on());
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    CHECK_EQUAL(PLAYING_POSITION_MS, app_player_status().position_ms);
    CHECK_EQUAL(releases + 1, fake_hal_audio_release_count());
    wait_ms(CHARGE_LIT_MS);
    CHECK(!fake_hal_display_on());
    CHECK_EQUAL(24, hal_system_clock_mhz());
}

static void hold_loader_keys(Key first, Key second)
{
    if (first == KEY_POWER) {
        fake_hal_queue_transition(first, true, now_ms);
        keep_holding(300);
    }
    fake_hal_set_loader_keys(true);
    if (first != KEY_POWER) {
        fake_hal_queue_transition(first, true, now_ms);
    }
    fake_hal_queue_transition(second, true, now_ms);
    keep_holding(3000);
    fake_hal_set_loader_keys(false);
    fake_hal_queue_transition(KEY_VOLUME_UP, false, now_ms);
    fake_hal_queue_transition(KEY_POWER, false, now_ms);
    keep_holding(100);
}

static void power_and_volume_up_held_for_the_loader_neither_switch_off_nor_skip(void)
{
    const Key orders[][2] = {{KEY_VOLUME_UP, KEY_POWER}, {KEY_POWER, KEY_VOLUME_UP}};
    for (int order = 0; order < 2; order++) {
        start_app_with_library();
        play_first_album_track();
        fake_hal_set_battery(ON_USB);
        uint16_t track = app_player_status().track;
        uint8_t volume = fake_hal_audio_volume();
        hold_loader_keys(orders[order][0], orders[order][1]);
        wait_ms(GOODBYE_MS);
        CHECK(!app_charging());
        CHECK_EQUAL(0, fake_hal_power_off_count());
        CHECK_EQUAL(track, app_player_status().track);
        CHECK_EQUAL(volume, fake_hal_audio_volume());
        CHECK(fake_hal_display_on());
        hold_power();
        wait_ms(GOODBYE_MS);
        CHECK(app_charging());
    }
}

static void brush_volume_up_while_power_is_held(void)
{
    fake_hal_queue_transition(KEY_POWER, true, now_ms);
    keep_holding(300);
    fake_hal_set_loader_keys(true);
    fake_hal_queue_transition(KEY_VOLUME_UP, true, now_ms);
    keep_holding(100);
    fake_hal_set_loader_keys(false);
    fake_hal_queue_transition(KEY_VOLUME_UP, false, now_ms);
    keep_holding(100);
}

static void a_brushed_volume_up_leaves_a_held_power_switching_off(void)
{
    start_app_with_library();
    play_first_album_track();
    fake_hal_set_battery(ON_USB);
    uint16_t track = app_player_status().track;
    brush_volume_up_while_power_is_held();
    keep_holding(2100);
    fake_hal_queue_transition(KEY_POWER, false, now_ms);
    wait_ms(GOODBYE_MS);
    CHECK(app_charging());
    CHECK_EQUAL(track, app_player_status().track);
}

static void a_brushed_volume_up_leaves_a_held_power_waking_the_charge_screen(void)
{
    start_app_with_library();
    fake_hal_set_battery(ON_USB);
    hold_power();
    wait_ms(GOODBYE_MS);
    CHECK(app_charging());
    brush_volume_up_while_power_is_held();
    keep_holding(2100);
    fake_hal_queue_transition(KEY_POWER, false, now_ms);
    wait_ms(100);
    CHECK(!app_charging());
}

static void rolling_from_the_lock_chord_to_the_loader_keys_does_not_lock(void)
{
    start_app_with_library();
    play_first_album_track();
    fake_hal_set_battery(ON_USB);
    fake_hal_queue_transition(KEY_PLAY, true, now_ms);
    fake_hal_queue_transition(KEY_POWER, true, now_ms);
    keep_holding(300);
    fake_hal_set_loader_keys(true);
    fake_hal_queue_transition(KEY_PLAY, false, now_ms);
    fake_hal_queue_transition(KEY_VOLUME_UP, true, now_ms);
    keep_holding(1500);
    fake_hal_set_loader_keys(false);
    fake_hal_queue_transition(KEY_VOLUME_UP, false, now_ms);
    fake_hal_queue_transition(KEY_POWER, false, now_ms);
    keep_holding(100);
    CHECK(app_toast_text() == NULL || strcmp(app_toast_text(), "Buttons locked") != 0);
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
}

static void a_volume_up_held_before_power_stops_when_the_loader_keys_start(void)
{
    start_app_with_library();
    play_first_album_track();
    fake_hal_set_battery(ON_USB);
    fake_hal_queue_transition(KEY_VOLUME_UP, true, now_ms);
    keep_holding(50);
    uint8_t volume = fake_hal_audio_volume();
    fake_hal_set_loader_keys(true);
    fake_hal_queue_transition(KEY_POWER, true, now_ms);
    keep_holding(3000);
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    CHECK(!app_charging());
    fake_hal_set_loader_keys(false);
    fake_hal_queue_transition(KEY_VOLUME_UP, false, now_ms);
    fake_hal_queue_transition(KEY_POWER, false, now_ms);
    keep_holding(100);
    CHECK_EQUAL(volume, fake_hal_audio_volume());
}

static void the_charge_screen_goes_dark_and_a_key_lights_it(void)
{
    start_app_with_library();
    fake_hal_set_battery(ON_USB);
    hold_power();
    wait_ms(GOODBYE_MS);
    wait_ms(5000);
    CHECK(!fake_hal_display_on());
    tap(KEY_PLAY);
    CHECK(fake_hal_display_on());
    CHECK(app_charging());
}

static void charging_motion_waits_for_its_next_frame_and_stops_in_the_dark(void)
{
    start_app_with_library();
    fake_hal_set_battery(ON_USB);
    hold_power();
    wait_ms(GOODBYE_MS);
    wait_ms(1);
    int first = fake_hal_present_count();
    wait_ms(CHARGE_SCREEN_FRAME_MS - 1);
    CHECK_EQUAL(first, fake_hal_present_count());
    wait_ms(1);
    CHECK(fake_hal_present_count() > first);
    wait_ms(5000);
    CHECK(!fake_hal_display_on());
    int dark = fake_hal_present_count();
    wait_ms(1000);
    CHECK_EQUAL(dark, fake_hal_present_count());
    tap(KEY_PLAY);
    CHECK(fake_hal_display_on());
    CHECK(fake_hal_present_count() > dark);
}

static void charging_keeps_its_renderer_loaded_until_the_player_wakes(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_COVER_FLOW);
    fake_hal_set_battery(ON_USB);
    hold_power();
    wait_ms(GOODBYE_MS);
    wait_ms(1);
    int loads = fake_hal_module_loads();
    wait_ms(20);
    CHECK_EQUAL(loads, fake_hal_module_loads());
    wait_ms(CHARGE_SCREEN_FRAME_MS);
    CHECK_EQUAL(loads, fake_hal_module_loads());
    hold_power();
    CHECK(!app_charging());
    CHECK(title_is("Cover Flow"));
}

static void a_charged_battery_does_not_keep_redrawing_an_unchanged_screen(void)
{
    start_app_with_library();
    HalBattery battery = ON_USB;
    battery.charging = false;
    battery.percent = 100;
    fake_hal_set_battery(battery);
    hold_power();
    wait_ms(GOODBYE_MS);
    wait_ms(1);
    int first = fake_hal_present_count();
    wait_ms(1000);
    CHECK_EQUAL(first, fake_hal_present_count());
}

static void menu_on_the_charge_screen_opens_usb_mode_and_charge_only_returns_to_charging(void)
{
    start_app_with_library();
    fake_hal_set_battery(ON_USB);
    hold_power();
    wait_ms(GOODBYE_MS);
    tap(KEY_MENU);
    CHECK(!app_charging());
    CHECK(title_is("USB mode"));
    CHECK(fake_hal_display_on());
    CHECK_EQUAL(0, fake_hal_power_off_count());
    tap(KEY_PLAY);
    CHECK(!title_is("USB mode"));
    CHECK(app_charging());
    CHECK(fake_hal_display_on());
    CHECK_EQUAL(1, fake_hal_usb_mode_requests());
    CHECK_EQUAL(HAL_USB_MODE_PLAYER, fake_hal_requested_usb_mode());
}

static void start_charging_on_usb(void)
{
    start_app_with_library();
    fake_hal_set_battery(ON_USB);
    hold_power();
    wait_ms(GOODBYE_MS);
    wait_ms(CHARGE_LIT_MS);
    CHECK(app_charging());
    CHECK(!fake_hal_display_on());
}

static void pulling_the_cable_closes_the_prompt_and_applies_no_mode(void)
{
    start_app_with_library();
    play_first_album_track();
    const char *before = app_screen_title();
    app_ask_usb_mode();
    step();
    CHECK(title_is("Computer found"));
    wait_ms(500);
    fake_hal_set_cable(false);
    wait_ms(500);
    CHECK(title_is(before));
    CHECK_EQUAL(0, fake_hal_usb_mode_requests());
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK(!app_charging());
}

static void pulling_the_cable_closes_the_counting_prompt_on_the_charge_screen(void)
{
    start_charging_on_usb();
    app_ask_usb_mode();
    step();
    CHECK(title_is("Computer found"));
    fake_hal_set_cable(false);
    wait_ms(500);
    CHECK(!title_is("Computer found"));
    CHECK_EQUAL(0, fake_hal_usb_mode_requests());
}

static void a_host_found_while_playing_asks_and_playback_goes_on(void)
{
    start_app_with_library();
    play_first_album_track();
    app_ask_usb_mode();
    step();
    CHECK(title_is("Computer found"));
    CHECK(fake_hal_display_on());
    CHECK_EQUAL(0, fake_hal_usb_mode_requests());
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
}

static void a_quiet_prompt_lapses_to_charge_only_and_playback_goes_on(void)
{
    start_app_with_library();
    play_first_album_track();
    const char *before = app_screen_title();
    app_ask_usb_mode();
    wait_ms(USB_PROMPT_MS - 1000);
    CHECK(title_is("Computer found"));
    wait_ms(1000);
    CHECK(title_is(before));
    CHECK_EQUAL(0, fake_hal_usb_mode_requests());
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK(!app_charging());
}

static void one_press_in_the_prompt_connects_to_the_computer(void)
{
    start_app_with_library();
    app_ask_usb_mode();
    step();
    tap(KEY_PLAY);
    CHECK(!title_is("Computer found"));
    CHECK_EQUAL(1, fake_hal_usb_mode_requests());
    CHECK_EQUAL(HAL_USB_MODE_STORAGE, fake_hal_requested_usb_mode());
}

static void the_prompt_gives_way_to_charge_only_when_the_screen_goes_dark(void)
{
    start_app_with_library();
    SettingsStore store;
    settings_store_load(&store);
    store.settings.screen_timeout = 0;
    CHECK(settings_store_save(&store));
    restart_app();
    wait_ms(SPLASH_MS);
    app_ask_usb_mode();
    step();
    CHECK(title_is("Computer found"));
    wait_ms(SHORT_TIMEOUT_MS);
    wait_ms(10);
    CHECK(!fake_hal_display_on());
    CHECK(!title_is("Computer found"));
    CHECK_EQUAL(0, fake_hal_usb_mode_requests());
}

static void a_host_found_on_the_charge_screen_wakes_it_to_the_prompt(void)
{
    start_charging_on_usb();
    app_ask_usb_mode();
    step();
    CHECK(!app_charging());
    CHECK(fake_hal_display_on());
    CHECK(title_is("Computer found"));
    CHECK_EQUAL(0, fake_hal_power_off_count());
}

static void a_lapsed_prompt_on_the_charge_screen_goes_back_to_dark_charging(void)
{
    start_charging_on_usb();
    app_ask_usb_mode();
    step();
    wait_ms(USB_PROMPT_MS);
    CHECK(app_charging());
    CHECK(!fake_hal_display_on());
    CHECK_EQUAL(0, fake_hal_usb_mode_requests());
    CHECK_EQUAL(0, fake_hal_power_off_count());
}

static void back_on_the_charge_screen_prompt_goes_back_to_charging(void)
{
    start_charging_on_usb();
    app_ask_usb_mode();
    step();
    tap(KEY_BACK);
    CHECK(app_charging());
    CHECK_EQUAL(1, fake_hal_usb_mode_requests());
    CHECK_EQUAL(HAL_USB_MODE_PLAYER, fake_hal_requested_usb_mode());
}

static void connecting_from_the_charge_screen_prompt_keeps_charging(void)
{
    start_charging_on_usb();
    app_ask_usb_mode();
    step();
    tap(KEY_PLAY);
    CHECK(app_charging());
    CHECK_EQUAL(HAL_USB_MODE_STORAGE, fake_hal_requested_usb_mode());
}

static void a_host_found_with_usb_mode_open_turns_it_into_the_prompt(void)
{
    start_app_with_library();
    app_open_usb_modes();
    step();
    wait_ms(USB_PROMPT_MS);
    int depth = app_screen_depth();
    app_ask_usb_mode();
    step();
    CHECK(title_is("Computer found"));
    CHECK_EQUAL(depth, app_screen_depth());
    wait_ms(USB_PROMPT_MS - 1000);
    CHECK(title_is("Computer found"));
    wait_ms(1000);
    CHECK(!title_is("Computer found"));
}

static void the_plug_in_answer_is_chosen_in_settings_applied_and_saved(void)
{
    start_app_with_library();
    CHECK_EQUAL(HAL_USB_ANSWER_ASK, fake_hal_usb_answer());
    open_setting(SETTINGS_USB_ANSWER_INDEX);
    CHECK(title_is("When plugged in"));
    move_down(2);
    tap(KEY_PLAY);
    CHECK_EQUAL(HAL_USB_ANSWER_CHARGE, fake_hal_usb_answer());
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(USB_CONNECT_CHARGE, settings.usb_connect);
    restart_app();
    CHECK_EQUAL(HAL_USB_ANSWER_CHARGE, fake_hal_usb_answer());
}

static void the_power_on_choice_preserves_its_neighbouring_bits_and_survives_restart(void)
{
    start_app_with_library();
    SettingsStore store;
    settings_store_load(&store);
    store.settings.power_on_flags = 0xA3;
    store.settings.status_items = 0xA3;
    store.settings.speech_boost = true;
    CHECK(settings_store_save(&store));
    restart_app();
    open_setting(SETTINGS_POWER_ON_INDEX);
    CHECK(title_is("Power & battery"));
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(0x10, settings.power_on_flags);
    CHECK_EQUAL(0x23, settings.status_items);
    CHECK(settings.speech_boost);
    restart_app();
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(0x10, settings.power_on_flags);
    open_setting(SETTINGS_POWER_ON_INDEX);
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(0, settings.power_on_flags);
    CHECK_EQUAL(0x23, settings.status_items);
    CHECK(settings.speech_boost);
}

static void the_home_menu_opens_the_same_three_mode_selector(void)
{
    start_app_with_library();
    move_down(3);
    tap(KEY_PLAY);
    CHECK(title_is("USB mode"));
    move_down(2);
    tap(KEY_PLAY);
    CHECK_EQUAL(HAL_USB_MODE_DAC, fake_hal_usb_mode());
    CHECK_EQUAL(1, fake_hal_usb_mode_requests());
    CHECK_EQUAL(HAL_USB_MODE_DAC, fake_hal_requested_usb_mode());
}

static void storage_selection_and_return_keep_the_playback_session(void)
{
    start_app_with_library();
    play_first_album_track();
    fake_hal_audio_set_position(PLAYING_POSITION_MS);
    PlayerStatus before = app_player_status();
    app_open_usb_modes();
    CHECK(title_is("USB mode"));
    tap(KEY_PLAY);
    CHECK_EQUAL(HAL_USB_MODE_STORAGE, fake_hal_requested_usb_mode());
    app_release_audio();
    PlayerStatus after = app_player_status();
    CHECK_EQUAL(before.track, after.track);
    CHECK_EQUAL(before.position_ms, after.position_ms);
    CHECK_EQUAL(PLAYER_PAUSED, after.state);
    app_open_usb_modes();
    int depth = app_screen_depth();
    app_open_usb_modes();
    CHECK_EQUAL(depth, app_screen_depth());
    move_down(1);
    tap(KEY_PLAY);
    CHECK_EQUAL(HAL_USB_MODE_PLAYER, fake_hal_requested_usb_mode());
    hal_audio_release();
    app_start_after_storage();
    CHECK_EQUAL(before.track, app_player_status().track);
    CHECK_EQUAL(before.position_ms, app_player_status().position_ms);
    headset(HAL_HEADSET_TOGGLE_PAUSE);
    CHECK_EQUAL(before.position_ms, fake_hal_audio_play_start());
}

static void holding_power_on_the_charge_screen_turns_the_player_on(void)
{
    start_app_with_library();
    fake_hal_set_battery(ON_USB);
    hold_power();
    wait_ms(GOODBYE_MS);
    hold_power();
    CHECK(!app_charging());
    CHECK(fake_hal_display_on());
    CHECK_EQUAL(0, fake_hal_power_off_count());
}

static void pressing_power_leaves_charge_mode_only_when_selected(void)
{
    for (int press = 0; press < 2; press++) {
        start_app_with_library();
        SettingsStore store;
        settings_store_load(&store);
        uint8_t bytes[SETTINGS_FILE_SIZE];
        settings_encode(&store.settings, bytes);
        bytes[38 + 13] = (uint8_t)(press ? 0x10 : 0);
        hash_store(bytes + 54, hash_update(HASH_START, bytes, 54));
        CHECK(hal_internal_file_write(SETTINGS_STORE_PATH, bytes, sizeof bytes));
        fake_hal_set_battery(ON_USB);
        fake_hal_set_usb_start(true);
        app_start();
        CHECK(app_charging());
        step();
        step();
        tap(KEY_POWER);
        CHECK_EQUAL(!press, app_charging());
        CHECK_EQUAL(0, fake_hal_power_off_count());
    }
}

static void unplugging_on_the_charge_screen_turns_the_player_off(void)
{
    start_app_with_library();
    fake_hal_set_battery(ON_USB);
    hold_power();
    wait_ms(GOODBYE_MS);
    fake_hal_set_battery((HalBattery){.known = true, .percent = 64, .millivolts = 3900});
    wait_ms(500);
    CHECK_EQUAL(1, fake_hal_power_off_count());
}

static void a_cable_start_opens_the_charge_screen(void)
{
    fake_hal_reset();
    fake_hal_set_battery(ON_USB);
    fake_hal_set_usb_start(true);
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
    CHECK(app_charging());
    wait_ms(100);
    CHECK(fake_hal_display_on());
    CHECK(!fake_hal_bluetooth_powered());
}

static void a_scan_after_a_cable_start_keeps_the_player_charging(void)
{
    start_app_with_library();
    fake_hal_set_battery(ON_USB);
    fake_hal_set_usb_start(true);
    app_start();
    CHECK(app_charging());
    fake_hal_set_empty_card(true);
    app_request_rescan();
    step();
    CHECK(fake_hal_library_writes() > 0);
    CHECK(app_charging());
    hold_power();
    wait_ms(GOODBYE_MS);
    CHECK(!app_charging());
    fake_hal_set_empty_card(false);
}

static void an_empty_battery_saves_and_turns_the_player_off(void)
{
    start_app_with_factory_settings();
    play_first_album_track();
    int writes = fake_hal_write_count();
    fake_hal_set_battery((HalBattery){.known = true, .percent = 0, .millivolts = 3400});
    wait_ms(300);
    wait_ms(1900);
    CHECK_EQUAL(0, fake_hal_power_off_count());
    wait_ms(300);
    CHECK(fake_hal_write_count() > writes);
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(1, fake_hal_power_off_count());
    CHECK(fake_hal_power_off_empty());
}

static void a_long_power_press_folds_the_wireframe_in_half_a_second(void)
{
    start_app_with_library();
    hold_power();
    CHECK_EQUAL(0, fake_hal_power_off_count());
    wait_ms(WIRE_BOOT_CLOSE_MS);
    CHECK_EQUAL(1, fake_hal_power_off_count());
    CHECK(!fake_hal_power_off_empty());
}

static void a_slow_save_does_not_skip_the_goodbye(void)
{
    start_app_with_factory_settings();
    tap(KEY_VOLUME_UP);
    fake_hal_slow_writes(WIRE_BOOT_CLOSE_MS);
    fake_hal_queue_transition(KEY_POWER, true, now_ms);
    uint32_t held_ms = 0;
    while (hal_clock_milliseconds() - now_ms < WIRE_BOOT_CLOSE_MS && held_ms < 4000) {
        held_ms += 10;
        wait_ms(10);
    }
    CHECK(held_ms < 4000);
    now_ms = hal_clock_milliseconds();
    step();
    CHECK_EQUAL(0, fake_hal_power_off_count());
    wait_ms(WIRE_BOOT_CLOSE_MS);
    CHECK_EQUAL(1, fake_hal_power_off_count());
}

static void a_power_press_in_settings_keeps_the_plain_goodbye(void)
{
    start_app_with_library();
    move_down(HOME_SETTINGS_INDEX);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Settings"));
    hold_power();
    wait_ms(WIRE_BOOT_CLOSE_MS + 50);
    CHECK_EQUAL(0, fake_hal_power_off_count());
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(1, fake_hal_power_off_count());
}

static void an_empty_battery_keeps_the_plain_goodbye(void)
{
    start_app_with_library();
    play_first_album_track();
    fake_hal_set_battery((HalBattery){.known = true, .percent = 0, .millivolts = 3400});
    wait_ms(300);
    wait_ms(1900);
    wait_ms(300);
    wait_ms(WIRE_BOOT_CLOSE_MS + 50);
    CHECK_EQUAL(0, fake_hal_power_off_count());
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(1, fake_hal_power_off_count());
}

static void leaving_the_charge_screen_keeps_the_plain_splash(void)
{
    start_app_with_library();
    fake_hal_set_battery(ON_USB);
    hold_power();
    wait_ms(GOODBYE_MS);
    CHECK(app_charging());
    hold_power();
    CHECK(!app_charging());
    the_plain_splash_runs_its_own_length();
}

static void an_empty_battery_on_usb_power_keeps_playing(void)
{
    start_app_with_library();
    play_first_album_track();
    fake_hal_set_battery(
        (HalBattery){.known = true, .percent = 0, .millivolts = 3400, .usb_power = true});
    wait_ms(5000);
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(0, fake_hal_power_off_count());
}

static void open_albums_and_hold_the_first(void)
{
    open_music_entry(MUSIC_ALBUMS);
    hold(KEY_PLAY);
    CHECK(title_is("Back In Black"));
    move_down(1);
    tap(KEY_PLAY);
}

static void open_first_album(void)
{
    open_music_entry(MUSIC_ALBUMS);
    tap(KEY_PLAY);
}

static void holding_play_on_a_song_offers_up_next(void)
{
    start_app_with_library();
    open_first_album();
    hold(KEY_PLAY);
    CHECK(title_is("Hells Bells"));
    tap(KEY_BACK);
    CHECK(title_is("Back In Black"));
}

static void play_next_from_a_list_queues_the_song(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_BACK);
    move_down(1);
    hold(KEY_PLAY);
    tap(KEY_PLAY);
    CHECK(toast_is("Playing next"));
    CHECK(title_is("Back In Black"));
    CHECK(playing_path_is(HELLS_BELLS_PATH));
}

static void add_to_up_next_from_a_list_queues_the_song(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_BACK);
    move_down(1);
    hold(KEY_PLAY);
    move_down(1);
    tap(KEY_PLAY);
    CHECK(toast_is("Added to Up Next"));
    CHECK(title_is("Back In Black"));
}

static void add_to_favorite_playlist_writes_a_playlist_file(void)
{
    start_app_with_library();
    fake_hal_set_reserve_result(HAL_RESERVE_CREATED);
    play_first_album_track();
    tap(KEY_BACK);
    move_down(1);
    hold(KEY_PLAY);
    move_down(2);
    tap(KEY_PLAY);
    CHECK(toast_is("Added to favorites"));
    CHECK(title_is("Back In Black"));
    uint32_t size = 0;
    const char *text = (const char *)fake_hal_file_bytes("/Favorite Tracks.m3u", &size);
    CHECK(text != NULL);
    static const char EXPECTED[] = "#EXTM3U\nAC DC/Back In Black/1-02 - Shoot to Thrill.flac\n";
    CHECK(strncmp(text, EXPECTED, sizeof EXPECTED - 1) == 0);
    CHECK(text[sizeof EXPECTED - 1] == ' ');
    hold(KEY_PLAY);
    move_down(2);
    tap(KEY_PLAY);
    CHECK(toast_is("Already in favorites"));
}

static void now_playing_hold_play_adds_the_current_track_to_favorites(void)
{
    start_app_with_library();
    fake_hal_set_reserve_result(HAL_RESERVE_CREATED);
    play_first_album_track();
    int plays = fake_hal_audio_play_count();
    int depth = app_screen_depth();
    hold(KEY_PLAY);
    CHECK(title_is("Hells Bells"));
    move_down(2 + SONG_ACTION_WHEEL_ROWS);
    tap(KEY_PLAY);
    CHECK(toast_is("Added to favorites"));
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(depth, app_screen_depth());
    CHECK_EQUAL(plays, fake_hal_audio_play_count());
    uint32_t size = 0;
    const char *text = (const char *)fake_hal_file_bytes("/Favorite Tracks.m3u", &size);
    static const char expected[] = "#EXTM3U\nAC DC/Back In Black/1-01 - Hells Bells.flac\n";
    CHECK(text != NULL && size >= sizeof expected - 1);
    CHECK(strncmp(text, expected, sizeof expected - 1) == 0);
    hold(KEY_PLAY);
    move_down(2 + SONG_ACTION_WHEEL_ROWS);
    tap(KEY_PLAY);
    CHECK(toast_is("Removed from favorites"));
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(depth, app_screen_depth());
    CHECK_EQUAL(plays, fake_hal_audio_play_count());
    hold(KEY_PLAY);
    move_down(2 + SONG_ACTION_WHEEL_ROWS);
    tap(KEY_PLAY);
    CHECK(toast_is("Added to favorites"));
}

static void open_favorite_tracks(void)
{
    tap(KEY_BACK);
    tap(KEY_BACK);
    CHECK(title_is("Music"));
    move_music(MUSIC_ALBUMS, MUSIC_PLAYLISTS);
    tap(KEY_PLAY);
    CHECK(title_is("Playlists"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK(!title_is("Playlists"));
    CHECK(!title_is("Road Trip"));
}

static void a_favorite_shows_in_playlists_without_a_rescan(void)
{
    start_app_with_library();
    fake_hal_set_reserve_result(HAL_RESERVE_CREATED);
    play_first_album_track();
    tap(KEY_BACK);
    move_down(1);
    hold(KEY_PLAY);
    move_down(2);
    tap(KEY_PLAY);
    CHECK(toast_is("Added to favorites"));
    open_favorite_tracks();
    CHECK(title_is("Favorite Tracks"));
    tap(KEY_PLAY);
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    restart_app();
    settle();
    hold_back();
    wait_ms(SLIDE_DURATION_MS);
    move_down(1);
    open_music_entry(MUSIC_PLAYLISTS);
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Favorite Tracks"));
}

static void removing_a_favorite_playing_from_its_playlist_keeps_the_song_playing(void)
{
    start_app_with_library();
    fake_hal_set_reserve_result(HAL_RESERVE_CREATED);
    play_first_album_track();
    tap(KEY_BACK);
    move_down(1);
    hold(KEY_PLAY);
    move_down(2);
    tap(KEY_PLAY);
    open_favorite_tracks();
    tap(KEY_PLAY);
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    int plays = fake_hal_audio_play_count();
    hold(KEY_PLAY);
    move_down(2 + SONG_ACTION_WHEEL_ROWS);
    tap(KEY_PLAY);
    CHECK(toast_is("Removed from favorites"));
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    CHECK_EQUAL(plays, fake_hal_audio_play_count());
}

static void open_two_favorite_tracks(void)
{
    start_app_with_library();
    fake_hal_set_reserve_result(HAL_RESERVE_CREATED);
    open_music_entry(MUSIC_ALBUMS);
    tap(KEY_PLAY);
    for (int index = 0; index < 2; index++) {
        move_down(index);
        hold(KEY_PLAY);
        move_down(2);
        tap(KEY_PLAY);
        CHECK(toast_is("Added to favorites"));
    }
    open_favorite_tracks();
}

static void removing_a_song_from_favorite_tracks_refreshes_the_list_without_starting_playback(void)
{
    open_two_favorite_tracks();
    int plays = fake_hal_audio_play_count();
    hold(KEY_PLAY);
    CHECK(title_is("Hells Bells"));
    move_down(2);
    tap(KEY_PLAY);
    CHECK(toast_is("Removed from favorites"));
    CHECK(title_is("Favorite Tracks"));
    CHECK_EQUAL(plays, fake_hal_audio_play_count());
    CHECK_EQUAL(0, plays);
    hold(KEY_PLAY);
    CHECK(title_is("Shoot to Thrill"));
    tap(KEY_BACK);
    tap(KEY_PLAY);
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
}

static void removing_the_next_favorite_does_not_interrupt_the_playing_song(void)
{
    open_two_favorite_tracks();
    tap(KEY_PLAY);
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    CHECK(fake_hal_audio_queued_path() != NULL);
    int plays = fake_hal_audio_play_count();
    tap(KEY_BACK);
    move_down(1);
    hold(KEY_PLAY);
    CHECK(title_is("Shoot to Thrill"));
    move_down(2);
    tap(KEY_PLAY);
    CHECK(toast_is("Removed from favorites"));
    CHECK(title_is("Favorite Tracks"));
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    CHECK_EQUAL(plays, fake_hal_audio_play_count());
    CHECK(fake_hal_audio_queued_path() == NULL ||
          strcmp(fake_hal_audio_queued_path(), SHOOT_TO_THRILL_PATH) != 0);
    hold(KEY_PLAY);
    CHECK(title_is("Hells Bells"));
}

static void a_failed_removal_reports_the_save_error_and_keeps_the_favorite(void)
{
    open_two_favorite_tracks();
    hold(KEY_PLAY);
    move_down(2);
    fake_hal_evict_module();
    fake_hal_break_module(SCREEN_MODULE_VIEWS, true);
    tap(KEY_PLAY);
    fake_hal_break_module(SCREEN_MODULE_VIEWS, false);
    CHECK(toast_is("Couldn't save favorites"));
    hold(KEY_PLAY);
    CHECK(title_is("Hells Bells"));
    move_down(2);
    tap(KEY_PLAY);
    CHECK(toast_is("Removed from favorites"));
}

static void add_to_favorite_playlist_says_it_failed_when_its_module_cannot_load(void)
{
    start_app_with_library();
    fake_hal_set_reserve_result(HAL_RESERVE_CREATED);
    play_first_album_track();
    tap(KEY_BACK);
    move_down(1);
    hold(KEY_PLAY);
    move_down(2);
    fake_hal_evict_module();
    fake_hal_break_module(SCREEN_MODULE_VIEWS, true);
    tap(KEY_PLAY);
    fake_hal_break_module(SCREEN_MODULE_VIEWS, false);
    CHECK(toast_is("Couldn't add to favorites"));
    uint32_t size = 0;
    CHECK(fake_hal_file_bytes("/Favorite Tracks.m3u", &size) == NULL);
}

static void now_playing_does_not_offer_to_remove_imported_favorites(void)
{
    start_app_with_cue_library();
    static const char imported[] =
        "#EXTM3U\n" PLAYLIST_START_DIRECTIVE "1000\nCue Artist/Cue Album/Cue Album.flac\n";
    fake_hal_add_file("/Favorite Tracks.m3u", (const uint8_t *)imported, sizeof imported - 1);
    open_music_entry(MUSIC_ALBUMS);
    move_down(1);
    tap(KEY_PLAY);
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    hold(KEY_PLAY);
    move_down(2 + SONG_ACTION_WHEEL_ROWS);
    int depth = app_screen_depth();
    tap(KEY_PLAY);
    CHECK_EQUAL(depth, app_screen_depth());
    uint32_t size = 0;
    const uint8_t *bytes = fake_hal_file_bytes("/Favorite Tracks.m3u", &size);
    CHECK_EQUAL(sizeof imported - 1, size);
    CHECK(bytes != NULL && memcmp(bytes, imported, size) == 0);
}

static void add_to_favorite_playlist_keeps_the_cue_part_apart(void)
{
    start_app_with_cue_library();
    fake_hal_set_reserve_result(HAL_RESERVE_CREATED);
    open_music_entry(MUSIC_ALBUMS);
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Cue Album"));
    move_down(1);
    hold(KEY_PLAY);
    move_down(2);
    tap(KEY_PLAY);
    CHECK(toast_is("Added to favorites"));
    move_down(1);
    hold(KEY_PLAY);
    move_down(2);
    tap(KEY_PLAY);
    CHECK(toast_is("Added to favorites"));
    move_up(1);
    hold(KEY_PLAY);
    move_down(2);
    tap(KEY_PLAY);
    CHECK(toast_is("Already in favorites"));
    uint32_t size = 0;
    const char *text = (const char *)fake_hal_file_bytes("/Favorite Tracks.m3u", &size);
    CHECK(text != NULL);
    static const char EXPECTED[] =
        "#EXTM3U\n" PLAYLIST_START_DIRECTIVE "1000\n"
        "Cue Artist/Cue Album/Cue Album.flac\n" PLAYLIST_START_DIRECTIVE "2493\n"
        "Cue Artist/Cue Album/Cue Album.flac\n";
    CHECK(strncmp(text, EXPECTED, sizeof EXPECTED - 1) == 0);
    CHECK(text[sizeof EXPECTED - 1] == ' ');
}

static void play_next_with_nothing_playing_starts_the_song(void)
{
    start_app_with_library();
    open_first_album();
    hold(KEY_PLAY);
    tap(KEY_PLAY);
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    CHECK(toast_is("Playing"));
}

static void menu_on_now_playing_opens_quick_settings(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_MENU);
    CHECK(title_is("Quick Settings"));
    tap(KEY_MENU);
    CHECK(title_is("Now Playing"));
    tap(KEY_MENU);
    tap(KEY_BACK);
    CHECK(title_is("Now Playing"));
}

typedef struct StyleSwitches {
    NowPlayingStyle shown;
    bool on_style_row;
    int closes;
    int plays;
    int releases;
    PlayerState state;
    uint16_t track;
} StyleSwitches;

static StyleSwitches style_switches_begin(void)
{
    PlayerStatus status = app_player_status();
    return (StyleSwitches){.shown = NOW_PLAYING_COVER,
                           .plays = fake_hal_audio_play_count(),
                           .releases = fake_hal_audio_release_count(),
                           .state = status.state,
                           .track = status.track};
}

static ScreenModule module_of_style(NowPlayingStyle style)
{
    if (style == NOW_PLAYING_CASSETTE) {
        return SCREEN_MODULE_TAPE;
    }
    return settings_now_playing_uses_stage(style) ? SCREEN_MODULE_STAGE : SCREEN_MODULE_PLAYING;
}

static void check_now_playing_shows(const StyleSwitches *switches)
{
    NowPlayingStyle style = switches->shown;
    Settings settings;
    CHECK(title_is("Now Playing"));
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(style, settings_now_playing_style(&settings));
    CHECK_EQUAL(module_of_style(style), (int)fake_hal_loaded_module());
    CHECK(!text_shown("C60"));
    CHECK_EQUAL(style == NOW_PLAYING_VU, text_shown("R"));
    if (BOARD_OPEN_REEL && style == NOW_PLAYING_EDGE_TO_EDGE &&
        !orientation_is_portrait(settings.orientation)) {
        CHECK(text_shown("Hells"));
        CHECK(text_shown("Bells"));
    } else {
        CHECK(text_shown("Hells Bells"));
    }
    PlayerStatus status = app_player_status();
    CHECK_EQUAL(switches->state, status.state);
    CHECK_EQUAL(switches->track, status.track);
    CHECK_EQUAL(switches->plays, fake_hal_audio_play_count());
    CHECK(BOARD_INPUT_HAS_WHEEL || switches->releases == fake_hal_audio_release_count());
}

static int style_menu_index(NowPlayingStyle style)
{
    static const int ROWS[NOW_PLAYING_STYLE_COUNT] = {0, 2, 3, 4, 1, 5, 6};
    return ROWS[style];
}

static void switch_style_in_quick_settings(StyleSwitches *switches, NowPlayingStyle style)
{
    tap(KEY_MENU);
    CHECK(title_is("Quick Settings"));
    CHECK_EQUAL(SCREEN_MODULE_EQUALIZER, (int)fake_hal_loaded_module());
    int loads = fake_hal_module_loads();
    if (!switches->on_style_row) {
        move_up(1);
        switches->on_style_row = true;
    }
    tap(KEY_PLAY);
    CHECK(title_is("Player style"));
    move_down(
        (style_menu_index(style) - style_menu_index(switches->shown) + NOW_PLAYING_STYLE_COUNT) %
        NOW_PLAYING_STYLE_COUNT);
    tap(KEY_PLAY);
    switches->shown = style;
    wait_ms(100);
    CHECK(title_is("Quick Settings"));
    CHECK_EQUAL(SCREEN_MODULE_EQUALIZER, (int)fake_hal_loaded_module());
    CHECK_EQUAL(loads, fake_hal_module_loads());
    tap(KEY_PLAY);
    move_down(1);
    tap(KEY_BACK);
    CHECK(title_is("Quick Settings"));
    CHECK_EQUAL(loads, fake_hal_module_loads());
    text_spy_reset();
    tap(switches->closes++ % 2 == 0 ? KEY_BACK : KEY_MENU);
    CHECK_EQUAL(loads + 1, fake_hal_module_loads());
    wait_ms(300);
    check_now_playing_shows(switches);
}

static void switch_style_pairs(int first, int last)
{
    StyleSwitches switches = style_switches_begin();
    for (int from = first; from < last; from++) {
        for (int to = 0; to < NOW_PLAYING_STYLE_COUNT; to++) {
            if (from == to) {
                continue;
            }
            if (switches.shown != (NowPlayingStyle)from) {
                switch_style_in_quick_settings(&switches, (NowPlayingStyle)from);
            }
            switch_style_in_quick_settings(&switches, (NowPlayingStyle)to);
        }
    }
}

static void quick_settings_switches_every_now_playing_style_pair_while_playing(void)
{
    start_app_with_library();
    play_first_album_track();
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    switch_style_pairs(0, NOW_PLAYING_STYLE_COUNT);
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
}

static void switch_style_pairs_while_paused(int first, int last)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    switch_style_pairs(first, last);
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
}

static void quick_settings_switches_every_now_playing_style_pair_while_paused(void)
{
    for (int first = 0; first < NOW_PLAYING_STYLE_COUNT; first += 2) {
        int last = first + 2 < NOW_PLAYING_STYLE_COUNT ? first + 2 : NOW_PLAYING_STYLE_COUNT;
        switch_style_pairs_while_paused(first, last);
    }
}

static void a_style_chosen_in_quick_settings_is_kept_across_a_restart(void)
{
    start_app_with_library();
    play_first_album_track();
    StyleSwitches switches = style_switches_begin();
    switch_style_in_quick_settings(&switches, NOW_PLAYING_SPECTRUM);
    restart_app();
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(NOW_PLAYING_SPECTRUM, settings_now_playing_style(&settings));
    CHECK_EQUAL(SCREEN_MODULE_STAGE, (int)fake_hal_loaded_module());
}

static void a_meter_style_without_an_intact_stage_draws_cover_after_quick_settings(void)
{
    start_app_with_library();
    play_first_album_track();
    fake_hal_break_module(SCREEN_MODULE_STAGE, true);
    fake_hal_break_module(SCREEN_MODULE_TAPE, true);
    StyleSwitches switches = style_switches_begin();
    for (int style = NOW_PLAYING_VU; style <= NOW_PLAYING_SPECTRUM; style++) {
        tap(KEY_MENU);
        if (!switches.on_style_row) {
            move_up(1);
            switches.on_style_row = true;
        }
        tap(KEY_PLAY);
        move_down((style - (int)switches.shown + 4) % 4);
        tap(KEY_PLAY);
        switches.shown = (NowPlayingStyle)style;
        text_spy_reset();
        tap(KEY_BACK);
        wait_ms(300);
        CHECK(title_is("Now Playing"));
        CHECK_EQUAL(SCREEN_MODULE_PLAYING, (int)fake_hal_loaded_module());
        CHECK(!text_shown("PEAK"));
        CHECK(!text_shown("C60"));
        CHECK(text_shown("Hells Bells"));
        CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
        CHECK_EQUAL(switches.plays, fake_hal_audio_play_count());
    }
    CHECK_EQUAL(1, fake_hal_module_refusals());
}

static void leaving_the_style_list_by_menu_or_hold_back_changes_nothing(void)
{
    start_app_with_library();
    play_first_album_track();
    int depth = app_screen_depth();
    tap(KEY_MENU);
    move_up(1);
    tap(KEY_PLAY);
    CHECK(title_is("Player style"));
    move_down(2);
    tap(KEY_MENU);
    wait_ms(300);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(depth, app_screen_depth());
    CHECK_EQUAL(SCREEN_MODULE_PLAYING, (int)fake_hal_loaded_module());
    Settings settings;
    CHECK(!saved_settings(&settings) || settings_now_playing_style(&settings) == NOW_PLAYING_COVER);
    tap(KEY_MENU);
    tap(KEY_PLAY);
    CHECK(title_is("Player style"));
    move_down(2);
    hold_back();
    CHECK_EQUAL(1, app_screen_depth());
    CHECK(!saved_settings(&settings) || settings_now_playing_style(&settings) == NOW_PLAYING_COVER);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
}

static void choosing_a_song_in_up_next_plays_it(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_MENU);
    tap(KEY_PLAY);
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
}

static void holding_play_on_a_folder_plays_everything_under_it_in_order(void)
{
    start_app_with_cue_library();
    open_music_entry(MUSIC_FOLDERS);
    hold(KEY_PLAY);
    CHECK(!title_is("Now Playing"));
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(0, fake_hal_audio_play_start());
    CHECK_EQUAL(1000, fake_hal_audio_play_end());
    CHECK_EQUAL(1000, fake_hal_audio_queued_start());
    chord_tap(KEY_VOLUME_UP);
    chord_tap(KEY_VOLUME_UP);
    CHECK_EQUAL(2493, fake_hal_audio_play_start());
    chord_tap(KEY_VOLUME_UP);
    CHECK(strcmp(CUE_AUDIO_PATH, fake_hal_audio_playing_path()) != 0);
}

static void shuffled_folder_play_starts_from_a_random_song(void)
{
    start_app_with_cue_library();
    fake_hal_set_microseconds_per_read(997);
    open_setting(SETTINGS_SHUFFLE_INDEX);
    move_down(1);
    tap(KEY_PLAY);
    tap(KEY_BACK);
    tap(KEY_BACK);
    wait_ms(SLIDE_DURATION_MS);
    move_up(HOME_SETTINGS_INDEX);
    open_music_entry(MUSIC_FOLDERS);
    bool moved = false;
    for (uint32_t attempt = 0; attempt < 6 && !moved; attempt++) {
        wait_ms(7 + attempt);
        hold(KEY_PLAY);
        tap(KEY_PLAY);
        CHECK(title_is("Now Playing"));
        moved = fake_hal_audio_play_start() != 0 ||
                strcmp(CUE_AUDIO_PATH, fake_hal_audio_playing_path()) != 0;
        tap(KEY_BACK);
    }
    CHECK(moved);
}

static void the_home_now_playing_row_keeps_up_next_reachable(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    tap(KEY_PLAY);
    tap(KEY_MENU);
    CHECK(title_is("Quick Settings"));
    tap(KEY_PLAY);
    CHECK(title_is("Up Next"));
}

static void open_up_next_from_now_playing(void)
{
    tap(KEY_MENU);
    CHECK(title_is("Quick Settings"));
    tap(KEY_PLAY);
    CHECK(title_is("Up Next"));
}

static void a_lone_track_in_up_next_returns_to_music_to_add_tracks(void)
{
    start_app_with_library();
    play_first_album_track();
    CHECK(title_is("Now Playing"));
    open_up_next_from_now_playing();
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    open_up_next_from_now_playing();
    text_spy_reset();
    wait_ms(SLIDE_DURATION_MS);
    step();
    CHECK(text_shown("Add tracks from Music"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Music"));
    CHECK_EQUAL(2, app_screen_depth());
    tap(KEY_PLAY);
    CHECK(title_is("Albums"));
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    tap(KEY_BACK);
    CHECK(!title_is("Now Playing"));
    tap(KEY_BACK);
    tap(KEY_BACK);
    tap(KEY_BACK);
    CHECK(title_is("Home"));
}

static void holding_play_on_a_folder_without_songs_shows_a_toast(void)
{
    static FixtureLibrary emptied;
    static const uint32_t FOLDERS_ENTRY = 8 + 5 * 12;
    static const uint32_t BJORK_HOMOGENIC = 7;
    fixture_library_open(&emptied);
    uint32_t folders = emptied.bytes[FOLDERS_ENTRY] | (uint32_t)emptied.bytes[FOLDERS_ENTRY + 1]
                                                          << 8;
    emptied.bytes[folders + BJORK_HOMOGENIC * 16 + 12] = 0;
    start_app_with_database(emptied.bytes, emptied.size);
    open_music_entry(MUSIC_FOLDERS);
    move_down(2);
    hold(KEY_PLAY);
    CHECK(!title_is("Folders"));
    tap(KEY_PLAY);
    CHECK(title_is("Folders"));
    CHECK(toast_is("No songs here"));
}

static void holding_play_on_a_song_in_folders_still_opens_play_next(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_FOLDERS);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    hold(KEY_PLAY);
    tap(KEY_PLAY);
    CHECK(toast_is("Playing"));
}

static void an_album_action_creates_a_playlist_across_module_changes(void)
{
    start_app_with_library();
    fake_hal_set_reserve_result(HAL_RESERVE_CREATED);
    open_music_entry(MUSIC_ALBUMS);
    hold(KEY_PLAY);
    CHECK(title_is("Back In Black"));
    tap(KEY_VOLUME_DOWN);
    tap(KEY_PLAY);
    CHECK(title_is("My Mixes"));
    tap(KEY_PLAY);
    CHECK(title_is("Mix name"));
    hold(KEY_PLAY);
    wait_ms(300);
    CHECK(title_is("My Mixes"));
    tap(KEY_PLAY);
    CHECK(title_is("Mix 1"));
    move_down(1);
    tap(KEY_PLAY);
    wait_ms(300);
    CHECK(title_is("Mix 1"));
    move_down(2);
    tap(KEY_PLAY);
    move_down(2);
    tap(KEY_PLAY);
    tap(KEY_BACK);
    CHECK(title_is("Mix 1"));
    move_down(1);
    tap(KEY_PLAY);
    tap(KEY_BACK);
    CHECK(title_is("My Mixes"));
}

static void holding_play_on_an_album_adds_it_to_favorites(void)
{
    start_app_with_library();
    open_albums_and_hold_the_first();
    CHECK(title_is("Albums"));
    CHECK(toast_is("Added to favorites"));
    tap(KEY_BACK);
    move_music(MUSIC_ALBUMS, MUSIC_FAVORITES);
    tap(KEY_PLAY);
    CHECK(title_is("Favorites"));
    tap(KEY_PLAY);
    CHECK(title_is("Back In Black"));
}

static void holding_play_in_favorites_removes_the_album(void)
{
    start_app_with_library();
    open_albums_and_hold_the_first();
    tap(KEY_BACK);
    move_music(MUSIC_ALBUMS, MUSIC_FAVORITES);
    tap(KEY_PLAY);
    hold(KEY_PLAY);
    CHECK(title_is("Back In Black"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK(toast_is("Removed from favorites"));
    tap(KEY_PLAY);
    CHECK(title_is("Favorites"));
}

static void favorites_survive_a_restart(void)
{
    start_app_with_library();
    open_albums_and_hold_the_first();
    restart_app();
    open_music_entry(MUSIC_FAVORITES);
    tap(KEY_PLAY);
    CHECK(title_is("Back In Black"));
}

static void a_toast_disappears_after_a_while(void)
{
    start_app_with_library();
    open_albums_and_hold_the_first();
    wait_ms(TOAST_DURATION_MS);
    CHECK(app_toast_text() == NULL);
}

static void playlists_open_from_the_music_menu(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_PLAYLISTS);
    CHECK(title_is("Playlists"));
    tap(KEY_PLAY);
    CHECK(title_is("Road Trip"));
    tap(KEY_PLAY);
    CHECK(playing_path_is(SHOOTS_PATH));
}

static void start_with(StartScreen start)
{
    start_app_with_library();
    open_setting(SETTINGS_START_INDEX);
    CHECK(title_is("Start screen"));
    move_down((int)start);
    tap(KEY_PLAY);
    restart_app();
}

static void the_start_screen_setting_opens_albums(void)
{
    start_with(START_ALBUMS);
    CHECK(title_is("Albums"));
    tap(KEY_BACK);
    CHECK(title_is("Music"));
    tap(KEY_BACK);
    CHECK(title_is("Home"));
}

static void the_now_playing_start_screen_requires_a_loaded_track(void)
{
    start_with(START_NOW_PLAYING);
    CHECK(!app_player_status().has_track);
    CHECK(title_is("Home"));
    CHECK_EQUAL(1, app_screen_depth());

    play_first_album_track();
    tap(KEY_PLAY);
    app_stop();
    restart_app();
    CHECK(app_player_status().has_track);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(2, app_screen_depth());
    tap(KEY_BACK);
    CHECK(title_is("Home"));
}

#if !BOARD_INPUT_HAS_WHEEL
static void hold_back_can_return_to_the_selected_start_screen(void)
{
    start_app_with_library();
    open_setting(SETTINGS_START_INDEX);
    CHECK(title_is("Start screen"));
    move_down(START_COVER_FLOW);
    tap(KEY_PLAY);
    restart_app();
    CHECK(title_is("Cover Flow"));
    hold_back();
    CHECK(title_is("Home"));
    open_setting(SETTINGS_HOLD_BACK_INDEX);
    CHECK(title_is("Hold Back"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Buttons"));
    hold_back();
    CHECK(title_is("Cover Flow"));
    tap(KEY_BACK);
    CHECK(title_is("Music"));
    restart_app();
    CHECK(title_is("Cover Flow"));
    tap(KEY_BACK);
    CHECK(title_is("Music"));
    hold_back();
    CHECK(title_is("Cover Flow"));
}
#endif

static void the_screen_transition_choice_saves_off(void)
{
    start_app_with_library();
    open_setting(SETTINGS_SCREEN_TRANSITION_INDEX);
    CHECK(title_is("Screen transition"));
    move_down(SCREEN_TRANSITION_OFF);
    tap(KEY_PLAY);
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(SCREEN_TRANSITION_OFF, settings.screen_transition);
}

static void toggling_everscroll_saves_and_updates_marquee_mode(void)
{
    start_app_with_library();
    CHECK(!app_theme()->marquee.once);
    Settings settings;
    open_setting(SETTINGS_EVERSCROLL_INDEX);
    CHECK(title_is("Display & text"));
    CHECK(saved_settings(&settings));
    CHECK(!settings.everscroll);
    CHECK(app_theme()->marquee.once);

    restart_app();
    CHECK(saved_settings(&settings));
    CHECK(!settings.everscroll);
    CHECK(app_theme()->marquee.once);

    open_setting(SETTINGS_EVERSCROLL_INDEX);
    CHECK(saved_settings(&settings));
    CHECK(settings.everscroll);
    CHECK(!app_theme()->marquee.once);
}

static void toggling_button_hints_saves_and_hides_hints_after_restart(void)
{
    start_app_with_library();
    CHECK(!app_theme()->hide_hints);
    Settings settings;
    open_setting(SETTINGS_BUTTON_HINTS_INDEX);
    CHECK(title_is("Buttons"));
    CHECK(saved_settings(&settings));
    CHECK(!settings.button_hints);
    CHECK(app_theme()->hide_hints);

    restart_app();
    CHECK(saved_settings(&settings));
    CHECK(!settings.button_hints);
    CHECK(app_theme()->hide_hints);

    open_setting(SETTINGS_BUTTON_HINTS_INDEX);
    CHECK(saved_settings(&settings));
    CHECK(settings.button_hints);
    CHECK(!app_theme()->hide_hints);
}

static void settle(void)
{
    for (int count = 0; count < SETTLE_STEPS; count++) {
        wait_ms(16);
    }
}

static bool header_title_matches_the_notice_theme(void)
{
    static Color expected[HAL_DISPLAY_WIDTH * 32];
    Theme theme;
    default_theme_notice(&theme);
    int height = theme.metrics.header_height;
    Canvas canvas = canvas_make(expected, (Rect){0, 0, HAL_DISPLAY_WIDTH, height});
    theme.colors = expected_theme()->colors;
    theme.horizon = expected_theme()->horizon;
    theme.header_rule = expected_theme()->header_rule;
    Rect room = app_header_title_area();
    theme.header_room = (HeaderRoom){(int16_t)room.x, (int16_t)(room.x + room.width), 0};
    header_draw(&canvas, &theme, app_screen_title());
    int inset = theme.metrics.header_inset;
    int end = BOARD_INPUT_HAS_WHEEL ? room.x + text_width(theme.fonts.header, app_screen_title())
                                    : HAL_DISPLAY_WIDTH - inset;
    for (int y = 0; y < height; y++) {
        for (int x = inset; x < end; x++) {
            if (fake_hal_pixel(x, y) != canvas_pixel_at(&canvas, x, y)) {
                return false;
            }
        }
    }
    return true;
}

static void after_an_installed_update_screens_use_the_resident_font(void)
{
    start_app_with_library();
    tap(KEY_PLAY);
    settle();
    Theme notice;
    default_theme_notice(&notice);
    CHECK_EQUAL(BOARD_THEME.fonts.header == notice.fonts.header,
                header_title_matches_the_notice_theme());
    fake_hal_set_restart_pending(true);
    app_start();
    tap(KEY_PLAY);
    settle();
    CHECK(header_title_matches_the_notice_theme());
}

static void cover_flow_opens_from_the_music_menu(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_COVER_FLOW);
    CHECK(title_is("Cover Flow"));
    tap(KEY_BACK);
    CHECK(title_is("Music"));
}

static void cover_flow_needs_a_library(void)
{
    start_app();
    open_music_entry(MUSIC_COVER_FLOW);
    CHECK(title_is("No library"));
}

static void cover_flow_runs_by_album_artist_and_opens_the_centre_album(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_COVER_FLOW);
    tap(KEY_PLAY);
    CHECK(title_is("High Voltage"));
    tap(KEY_BACK);
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Back In Black"));
}

static uint16_t cover_flow_probe(void)
{
    const CoverHeroLayout *hero = &BOARD_COVER_LAYOUT.cover_hero[COVER_HERO_BESIDE];
    return fake_hal_pixel(hero->middle, hero->still);
}

static void cover_flow_shows_the_centre_cover(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_COVER_FLOW);
    settle();
    CHECK_EQUAL(BLUE_COVER, cover_flow_probe());
    move_down(1);
    settle();
    CHECK_EQUAL(RED_COVER, cover_flow_probe());
}

static void cover_flow_colors_itself_and_leaves_the_playing_colors_alone(void)
{
    start_sleeve_playback();
    Color playing = content_probe();
    hold_back();
    wait_ms(SLIDE_DURATION_MS);
    move_down(1);
    tap(KEY_PLAY);
    move_music(MUSIC_ALBUMS, MUSIC_COVER_FLOW);
    tap(KEY_PLAY);
    settle();
    CHECK(title_is("Cover Flow"));
    CHECK_EQUAL(RED_COVER, cover_flow_probe());
    CHECK_EQUAL(playing, fake_hal_pixel(HAL_DISPLAY_WIDTH - 1, HAL_DISPLAY_HEIGHT - 1));
    move_up(1);
    settle();
    CHECK_EQUAL(BLUE_COVER, cover_flow_probe());
    Color room = fake_hal_pixel(HAL_DISPLAY_WIDTH - 1, HAL_DISPLAY_HEIGHT - 1);
    CHECK((room & 31) > (room >> 11));
    CHECK_EQUAL(room, header_probe());
    CHECK_EQUAL(sleeve_background(), app_theme()->colors.background);
    hold_back();
    wait_ms(SLIDE_DURATION_MS + 10);
    CHECK(title_is("Home"));
    CHECK_EQUAL(playing, home_card_probe());
    CHECK_EQUAL(sleeve_background(), header_probe());
    move_up(1);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS + 10);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(playing, content_probe());
    CHECK_EQUAL(playing, header_probe());
}

static void cover_flow_starts_at_the_playing_album(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    move_down(1);
    tap(KEY_PLAY);
    move_music(MUSIC_ALBUMS, MUSIC_COVER_FLOW);
    tap(KEY_PLAY);
    CHECK(title_is("Cover Flow"));
    tap(KEY_PLAY);
    CHECK(title_is("Back In Black"));
}

static void cover_flow_starts_with_a_random_album(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_COVER_FLOW);
    move_up(1);
    settle();
    CHECK(title_is("Cover Flow"));
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    PlayerStatus status = app_player_status();
    CHECK_EQUAL(PLAYER_PLAYING, status.state);
    CHECK_EQUAL(1, status.place.number);
}

static void holding_play_in_cover_flow_toggles_a_favorite(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_COVER_FLOW);
    hold(KEY_PLAY);
    CHECK(!title_is("Cover Flow"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK(toast_is("Added to favorites"));
    CHECK(title_is("Cover Flow"));
}

static void holding_play_on_browse_and_cover_flow_opens_safe_context_menus(void)
{
    DiscoveryScreen *discovery = &app_screens.modules.library.discovery;

    start_app_with_library();
    open_music_entry(MUSIC_ALBUMS);
    hold(KEY_PLAY);
    CHECK(title_is("Back In Black"));
    CHECK_EQUAL(4, discovery->model.count(discovery));
    CHECK(strcmp(discovery->model.label(discovery, 3), "Add to playlist") == 0);
    tap(KEY_BACK);
    CHECK(title_is("Albums"));
    CHECK(!app_player_status().has_track);
    CHECK(!favorites_store_contains_album(&app_favorites, 0));
    hold(KEY_PLAY);
    move_down(2);
    tap(KEY_PLAY);
    CHECK(title_is("View options"));
    tap(KEY_BACK);
    CHECK(title_is("Albums"));
    hold(KEY_PLAY);
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    tap(KEY_BACK);
    CHECK(title_is("Albums"));

    start_app_with_library();
    open_music_entry(MUSIC_COVER_FLOW);
    hold(KEY_PLAY);
    CHECK(!title_is("Cover Flow"));
    CHECK_EQUAL(3, discovery->model.count(discovery));
    CHECK(strcmp(discovery->model.label(discovery, 2), "Add to playlist") == 0);
    tap(KEY_BACK);
    CHECK(title_is("Cover Flow"));
    CHECK(!app_player_status().has_track);
    CHECK_EQUAL(0, app_favorites.favorites.count);
    hold(KEY_PLAY);
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    tap(KEY_BACK);
    CHECK(title_is("Cover Flow"));
    move_up(1);
    settle();
    hold(KEY_PLAY);
    CHECK(title_is("Cover Flow"));

    start_app_with_library();
    open_music_entry(MUSIC_FOLDERS);
    hold(KEY_PLAY);
    CHECK_EQUAL(3, discovery->model.count(discovery));
    CHECK(strcmp(discovery->model.label(discovery, 2), "Add to playlist") == 0);
    tap(KEY_BACK);
    CHECK(title_is("Folders"));
    CHECK(!app_player_status().has_track);
    hold(KEY_PLAY);
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("View options"));
    tap(KEY_BACK);
    CHECK(title_is("Folders"));

    start_app_with_library();
    open_music_entry(MUSIC_GENRES);
    hold(KEY_PLAY);
    CHECK_EQUAL(2, discovery->model.count(discovery));
    tap(KEY_BACK);
    CHECK(title_is("Genres"));
    CHECK(!app_player_status().has_track);
    hold(KEY_PLAY);
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("View options"));
    tap(KEY_BACK);
    CHECK(title_is("Genres"));

    start_app_with_library();
    open_music_entry(MUSIC_PLAYLISTS);
    hold(KEY_PLAY);
    CHECK(title_is("Road Trip"));
    CHECK_EQUAL(1, discovery->model.count(discovery));
    tap(KEY_BACK);
    CHECK(title_is("Playlists"));
    CHECK(!app_player_status().has_track);
    hold(KEY_PLAY);
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    CHECK(playing_path_is(SHOOTS_PATH));
    tap(KEY_BACK);
    CHECK(title_is("Playlists"));

    start_app_with_library();
    open_music_entry(MUSIC_ARTISTS);
    hold(KEY_PLAY);
    CHECK_EQUAL(4, discovery->model.count(discovery));
    CHECK(strcmp(discovery->model.label(discovery, 3), "Add to playlist") == 0);
    move_down(2);
    tap(KEY_PLAY);
    CHECK(title_is("View options"));
    tap(KEY_BACK);
    CHECK(title_is("Artists"));
    move_down(BJORK_POSITION);
    tap(KEY_PLAY);
    CHECK(title_is("Björk"));
    hold(KEY_PLAY);
    CHECK_EQUAL(3, discovery->model.count(discovery));
    CHECK(strcmp(discovery->model.label(discovery, 2), "Add to playlist") == 0);
    tap(KEY_BACK);
    CHECK(title_is("Björk"));
    CHECK(!app_player_status().has_track);
}

static void the_header_battery_turns_green_on_usb_power(void)
{
    start_app_with_library();
    fake_hal_set_battery(
        (HalBattery){.known = true, .percent = HALF_BATTERY, .charging = true, .usb_power = true});
    step();
    const Theme *theme = expected_theme();
    CHECK(area_has_color(status_bar_battery_body(theme),
                         color_between(theme->colors.success, theme->colors.header_text, 1, 3)));
}

static void the_header_shows_the_play_state_and_battery(void)
{
    start_app_with_library();
    fake_hal_set_battery((HalBattery){.known = true, .percent = HALF_BATTERY, .charging = false});
    Color icon = expected_theme()->colors.header_text;
    step();
    CHECK((app_status_items() & STATUS_BAR_PLAYBACK) == 0);
    CHECK(area_has_color(status_bar_battery_area(expected_theme()), icon));
    play_first_album_track();
    tap(KEY_BACK);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(area_has_color(app_status_item_area(STATUS_BAR_PLAYBACK), icon));
}

static void now_playing_leaves_the_play_state_to_its_time_row(void)
{
    start_app_with_library();
    fake_hal_set_battery((HalBattery){.known = true, .percent = HALF_BATTERY, .charging = false});
    Color icon = expected_theme()->colors.header_text;
    play_first_album_track();
    CHECK(title_is("Now Playing"));
    CHECK((app_status_items() & STATUS_BAR_PLAYBACK) == 0);
    CHECK((app_status_items() & STATUS_BAR_LOGO) != 0);
    hold_back();
    CHECK(title_is("Home"));
    CHECK(area_has_color(app_status_item_area(STATUS_BAR_PLAYBACK), icon));
    fake_hal_break_module(SCREEN_MODULE_PLAYING, true);
    fake_hal_evict_module();
    tap(KEY_MENU);
    wait_ms(500);
    CHECK(title_is("Now Playing"));
    CHECK(text_shown("Playing"));
    CHECK((app_status_items() & STATUS_BAR_PLAYBACK) == 0);
    fake_hal_break_module(SCREEN_MODULE_PLAYING, false);
}

static void portrait_now_playing_keeps_no_play_icon_from_the_list_it_slid_over(void)
{
    start_app_with_library();
    choose_orientation(ORIENTATION_PORTRAIT);
    hold_back();
    tap(KEY_VOLUME_DOWN);
    tap(KEY_PLAY);
    portrait_down(music_row(MUSIC_ALBUMS));
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    step();
    CHECK(title_is("Now Playing"));
    const Theme *theme = expected_theme();
    Color icon = theme->colors.header_text;
    CHECK((app_status_items() & STATUS_BAR_PLAYBACK) == 0);
    tap(KEY_PLAY);
    wait_ms(500);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    CHECK((app_status_items() & STATUS_BAR_PLAYBACK) == 0);
    tap(KEY_PLAY);
    wait_ms(500);
    CHECK((app_status_items() & STATUS_BAR_PLAYBACK) == 0);
    hold_back();
    wait_ms(SLIDE_DURATION_MS);
    step();
    CHECK(title_is("Home"));
    Rect play = app_status_item_area(STATUS_BAR_PLAYBACK);
    CHECK(play.y + play.height <= theme->metrics.header_height);
    CHECK(area_has_color(play, icon));
}

static Color header_rule_of(const Theme *theme)
{
    return theme->header_rule ? theme->colors.accent : theme->colors.divider;
}

static void every_portrait_screen_has_one_header_line_led_by_the_logo(void)
{
    start_app_with_library();
    choose_orientation(ORIENTATION_PORTRAIT);
    hold_back();
    wait_ms(SLIDE_DURATION_MS);
    step();
    CHECK(title_is("Home"));
    const Theme *theme = expected_theme();
    Rect logo = app_status_item_area(STATUS_BAR_LOGO);
    Color ink = theme->colors.header_text;
    int middle = theme->metrics.screen_width / 2;
    CHECK_EQUAL(theme->metrics.padding, logo.x);
    CHECK(logo.y + logo.height <= theme->metrics.header_height);
    CHECK(area_has_color(logo, ink));
    CHECK_EQUAL(header_rule_of(theme), fake_hal_pixel(middle, theme->metrics.header_height - 1));
    for (int step_index = 0; step_index < 2; step_index++) {
        tap(step_index == 0 ? KEY_PLAY : KEY_BACK);
        wait_ms(SLIDE_DURATION_MS);
        step();
        CHECK_EQUAL(logo.x, app_status_item_area(STATUS_BAR_LOGO).x);
        CHECK(area_has_color(logo, ink));
        CHECK_EQUAL(header_rule_of(theme),
                    fake_hal_pixel(middle, theme->metrics.header_height - 1));
    }
}

static void shuffle_shows_in_the_top_bar_as_songs_or_albums(void)
{
    start_app_with_library();
    step();
    Color icon = expected_theme()->colors.header_text;
    CHECK((app_status_items() & STATUS_BAR_SHUFFLE) == 0);
    open_setting(SETTINGS_SHUFFLE_INDEX);
    move_down(SHUFFLE_SONGS);
    tap(KEY_PLAY);
    Rect songs = app_status_item_area(STATUS_BAR_SHUFFLE);
    CHECK(area_has_color(songs, icon));
    int size = expected_theme()->metrics.status_icon_size;
    Rect disc_edge = {songs.x + size - 1, songs.y + size / 2, 1, 1};
    CHECK(!area_has_color(disc_edge, icon));
    tap(KEY_PLAY);
    move_down(1);
    tap(KEY_PLAY);
    CHECK(area_has_color(disc_edge, icon));
}

static void stopping_the_app_saves_the_session(void)
{
    start_app_with_factory_settings();
    play_first_album_track();
    int writes = fake_hal_write_count();
    app_stop();
    Settings settings;
    CHECK_EQUAL(writes + 1, fake_hal_write_count());
    uint32_t size;
    CHECK(fake_hal_file_bytes(SETTINGS_BUTTONS_PATH, &size) == NULL);
    CHECK(saved_settings(&settings));
}

static void each_step_records_its_duration(void)
{
    start_app();
    fake_hal_set_microseconds_per_read(4000);
    uint32_t before_us = fake_hal_microseconds();
    step();
    uint32_t first_read_us = before_us + 4000;
    CHECK_EQUAL(fake_hal_microseconds() - first_read_us, frame_stats_latest_us(app_frame_stats()));
    CHECK(frame_stats_latest_us(app_frame_stats()) > 0);
}

static void a_notice_is_drawn_at_once_over_the_current_screen(void)
{
    start_app();
    step();
    int presents = fake_hal_present_count();
    long pixels = fake_hal_pixels_written();
    app_show_notice("USB", "Connected to a computer");
    CHECK_EQUAL(presents + 1, fake_hal_present_count());
    CHECK(fake_hal_pixels_written() > pixels);
    CHECK(title_is("Home"));
}

static void a_notice_turns_the_display_on(void)
{
    start_app();
    wait_ms(DEFAULT_TIMEOUT_MS);
    CHECK(!fake_hal_display_on());
    app_show_notice("USB", "Connected to a computer");
    CHECK(fake_hal_display_on());
}

static void animating_a_working_notice_updates_its_figure_and_clears_when_ended(void)
{
    start_app();
    step();
    wire_motion_run(&app_notice.motion, &app_notice.notice, WIRE_SHAPE_ICOSAHEDRON, now_ms);
    wire_motion_progress(&app_notice.motion, 0, 100);
    app_show_notice(i18n_text(STR_UPDATE_INSTALLING), "0%");
    CHECK(wire_motion_shown(&app_notice.motion, &app_notice.notice));
    CHECK(!rect_is_empty(app_notice.motion.area));
    CHECK(rect_is_empty(app_render_state.frame_diff.masked));
    int presents = fake_hal_present_count();
    now_ms += WIRE_MOTION_DELAY_MS + WIRE_MOTION_FRAME_MS;
    fake_hal_set_milliseconds(now_ms);
    wire_motion_progress(&app_notice.motion, 50, 100);
    app_animate_notice();
    CHECK_EQUAL(presents + 1, fake_hal_present_count());
    CHECK(rect_is_empty(app_render_state.frame_diff.masked));
    wire_motion_progress(&app_notice.motion, 100, 100);
    app_show_notice(i18n_text(STR_UPDATE_INSTALLED), i18n_text(STR_UPDATE_UNPLUG));
    CHECK_EQUAL(100, app_notice.motion.percent);
    wire_motion_end(&app_notice.motion, &app_notice.notice);
    int before_clear = fake_hal_present_count();
    app_show_notice(i18n_text(STR_UPDATE_FAILED), i18n_text(STR_UPDATE_FAILED_HINT));
    CHECK_EQUAL(before_clear + 1, fake_hal_present_count());
    CHECK(!wire_motion_shown(&app_notice.motion, &app_notice.notice));
}

static void waking_keeps_the_screen_on_for_a_full_timeout(void)
{
    start_app();
    step();
    now_ms += DEFAULT_TIMEOUT_MS * 4;
    fake_hal_set_milliseconds(now_ms);
    app_wake();
    wait_ms(DEFAULT_TIMEOUT_MS - 1000);
    CHECK(fake_hal_display_on());
    wait_ms(1000);
    CHECK(!fake_hal_display_on());
}

static void diagnostics_shows_the_firmware_version_from_the_hal(void)
{
    start_app();
    fake_hal_set_version("1e8bebb");
    const char *value = app_diagnostics_value(DIAGNOSTICS_FIRMWARE_INDEX);
    CHECK(value != NULL);
    CHECK(strcmp("1e8bebb", value) == 0);
}

static void diagnostics_names_the_player_this_build_is_for(void)
{
    start_app();
    const char *value = app_diagnostics_value(DIAGNOSTICS_PLAYER_INDEX);
    CHECK(value != NULL);
    CHECK(strcmp(FIRMWARE_PLAYER_NAME, value) == 0);
}

static uint16_t cover_probe(void)
{
    Rect art = now_playing_frame(expected_theme(), false).art;
    return fake_hal_pixel(art.x + art.width / 2, art.y + art.height * 2 / 3);
}

static void a_new_player_opens_its_own_now_playing_style(void)
{
    start_app_with_factory_settings();
    SettingsStore store;
    settings_store_load(&store);
    CHECK_EQUAL(BOARD_OPEN_REEL ? NOW_PLAYING_EDGE_TO_EDGE : NOW_PLAYING_CASSETTE,
                settings_now_playing_style(&store.settings));
    tap(KEY_PLAY);
    CHECK_EQUAL(BOARD_OPEN_REEL ? SCREEN_MODULE_PLAYING : SCREEN_MODULE_TAPE,
                (int)fake_hal_loaded_module());
}

static void play_all_songs_and_go_home(void)
{
    open_music_entry(MUSIC_ALL_SONGS);
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    wait_ms(SLIDE_DURATION_MS);
    hold_back();
    wait_ms(SLIDE_DURATION_MS + 10);
    CHECK(title_is("Home"));
    move_down(HOME_NOW_PLAYING_INDEX);
}

static void walk_from_home_to_now_playing_and_back(void)
{
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS + 10);
    CHECK(title_is("Now Playing"));
    chord_tap(KEY_VOLUME_UP);
    wait_ms(200);
    hold_back();
    for (int pass = 0; pass < 40; pass++) {
        wait_ms(10);
    }
    CHECK(title_is("Home"));
}

static uint16_t home_panel_probe(void)
{
    return BOARD_OPEN_REEL ? fake_hal_pixel(HAL_DISPLAY_WIDTH - 2, HAL_DISPLAY_HEIGHT / 4)
                           : home_card_probe();
}

static bool the_home_cover_follows_the_song(void)
{
    uint16_t before = home_panel_probe();
    for (int walk = 0; walk < 12 && home_panel_probe() == before; walk++) {
        walk_from_home_to_now_playing_and_back();
    }
    return home_panel_probe() != before;
}

static void a_new_player_shares_one_module_load_between_home_and_now_playing(void)
{
    start_app_with_factory_settings();
    wait_ms(SPLASH_MS);
    step();
    CHECK_EQUAL(1, fake_hal_module_loads());
    play_all_songs_and_go_home();
    CHECK(the_home_cover_follows_the_song());
    CHECK_EQUAL(1, fake_hal_module_loads());
    CHECK_EQUAL(BOARD_OPEN_REEL ? SCREEN_MODULE_PLAYING : SCREEN_MODULE_TAPE,
                (int)fake_hal_loaded_module());
}

static void home_keeps_its_cover_when_the_tape_module_is_damaged(void)
{
    start_app_with_factory_settings();
    fake_hal_evict_module();
    fake_hal_break_module(SCREEN_MODULE_TAPE, true);
    wait_ms(SPLASH_MS);
    play_all_songs_and_go_home();
    CHECK_EQUAL(SCREEN_MODULE_PLAYING, (int)fake_hal_loaded_module());
    CHECK(the_home_cover_follows_the_song());
    CHECK_EQUAL(SCREEN_MODULE_PLAYING, (int)fake_hal_loaded_module());
}

static void now_playing_shows_the_album_cover(void)
{
    start_app_with_library();
    play_first_album_track();
    wait_ms(SLIDE_DURATION_MS);
    step();
    CHECK_EQUAL(0xF800, cover_probe());
}

static void now_playing_without_a_cover_shows_fallback_art(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_ALBUMS);
    move_down(1);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    step();
    CHECK(title_is("Now Playing"));
    CHECK(cover_probe() != expected_theme()->colors.background);
}

static void an_unchanged_frame_sends_no_pixels(void)
{
    start_app();
    step();
    long pixels = fake_hal_pixels_written();
    step();
    CHECK_EQUAL(pixels, fake_hal_pixels_written());
}

static void moving_the_selection_sends_only_part_of_the_screen(void)
{
    start_app();
    step();
    long pixels = fake_hal_pixels_written();
    tap(KEY_VOLUME_UP);
    long sent = fake_hal_pixels_written() - pixels;
    CHECK(sent > 0);
    CHECK(sent < FULL_FRAME_PIXELS / 2);
}

static void restarting_the_app_sends_a_whole_frame_again(void)
{
    start_app();
    step();
    restart_app();
    long pixels = fake_hal_pixels_written();
    step();
    CHECK_EQUAL(pixels + FULL_FRAME_PIXELS, fake_hal_pixels_written());
}

static void play_on_the_playing_track_opens_now_playing_without_restarting(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_BACK);
    CHECK(!title_is("Now Playing"));
    int plays = fake_hal_audio_play_count();
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(plays, fake_hal_audio_play_count());
}

static void play_on_another_track_starts_it(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_BACK);
    move_down(1);
    int plays = fake_hal_audio_play_count();
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(plays + 1, fake_hal_audio_play_count());
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
}

static void idling_in_the_menus_stays_put_while_playing(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_BACK);
    for (uint32_t waited = 0; waited < IDLE_MS; waited += 1000) {
        wait_ms(1000);
    }
    CHECK(fake_hal_display_on());
    CHECK(!title_is("Now Playing"));
}

static void waking_the_screen_shows_now_playing_while_playing(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_BACK);
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    tap(KEY_POWER);
    CHECK(fake_hal_display_on());
    CHECK(title_is("Now Playing"));
}

static void waking_while_paused_keeps_the_screen(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_PLAY);
    tap(KEY_BACK);
    tap(KEY_POWER);
    tap(KEY_POWER);
    CHECK(!title_is("Now Playing"));
}

static void open_diagnostics_row(int index)
{
    move_down(HOME_SETTINGS_INDEX + (app_player_status().has_track ? 2 : 0));
    tap(KEY_PLAY);
    move_down(SETTINGS_ABOUT_INDEX);
    settle_motion();
    tap(KEY_PLAY);
    move_down(index);
}

static void the_key_test_takes_every_ladder_key_until_power_leaves(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    wait_ms(SLIDE_DURATION_MS);
    open_diagnostics_row(DIAGNOSTICS_KEYS_INDEX);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Keys"));
    uint8_t volume = fake_hal_audio_volume();
    uint16_t track = app_player_status().track;
    static const Key LADDER[] = {KEY_VOLUME_UP, KEY_VOLUME_DOWN, KEY_PLAY, KEY_MENU, KEY_BACK};
    for (size_t index = 0; index < sizeof LADDER / sizeof LADDER[0]; index++) {
        tap(LADDER[index]);
        hold(LADDER[index]);
        CHECK(title_is("Keys"));
    }
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    CHECK_EQUAL(track, app_player_status().track);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    tap(KEY_POWER);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(fake_hal_display_on());
    CHECK(title_is("About"));
}

static bool nothing_drawn_cut_off(void)
{
    for (int index = 0; index < text_spy_count(); index++) {
        const TextSpyEntry *entry = text_spy_entry(index);
        if (strcmp(entry->shown, entry->rest) != 0) {
            fprintf(stderr, "cut off: \"%s\" of \"%s\"\n", entry->shown, entry->rest);
            return false;
        }
    }
    return true;
}

static void every_about_row_is_drawn_whole_in_portrait_at_large_text(void)
{
    start_app_with_library();
    fake_hal_set_combined(true);
    choose_text_size(TEXT_SIZE_LARGE);
    restart_app();
    wait_ms(1000);
    fake_hal_set_combined(true);
    choose_orientation(ORIENTATION_PORTRAIT);
    tap(KEY_BACK);
    portrait_down(SETTINGS_ABOUT_INDEX - SETTINGS_ORIENTATION_INDEX / SETTINGS_GROUP_ROWS);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("About"));
    bool saw_music = false;
    for (int row = 0; row < DIAGNOSTICS_ITEM_COUNT; row++) {
        text_spy_reset();
        settle();
        CHECK(nothing_drawn_cut_off());
        saw_music |= text_shown("Card + internal");
        portrait_down(1);
    }
    CHECK(saw_music);
    CHECK(text_shown("Keys"));
}

static void all_about_rows_stay_on_screen_in_small_portrait_at_the_last_row(void)
{
    start_app_with_library();
    choose_text_size(TEXT_SIZE_SMALL);
    restart_app();
    wait_ms(1000);
    choose_orientation(ORIENTATION_PORTRAIT);
    tap(KEY_BACK);
    portrait_down(SETTINGS_ABOUT_INDEX - SETTINGS_ORIENTATION_INDEX / SETTINGS_GROUP_ROWS);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("About"));
    portrait_down(DIAGNOSTICS_ITEM_COUNT - 1);
    text_spy_reset();
    settle();
    CHECK(text_shown(BOARD_COMPACT_DISPLAY ? "Stall test" : "Frame time"));
    CHECK(text_shown("Keys"));
}

static void in_portrait_the_key_test_names_the_physical_key(void)
{
    start_app_with_library();
    choose_orientation(ORIENTATION_PORTRAIT);
    tap(KEY_BACK);
    portrait_down(SETTINGS_ABOUT_INDEX - SETTINGS_ORIENTATION_INDEX / SETTINGS_GROUP_ROWS);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    portrait_down(DIAGNOSTICS_KEYS_INDEX);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Keys"));
    tap(KEY_VOLUME_UP);
    text_spy_reset();
    settle();
    CHECK(text_shown("Vol+ tap"));
}

static void the_stall_question_always_opens_on_cancel(void)
{
    start_app();
    open_diagnostics_row(DIAGNOSTICS_STALL_TEST_INDEX);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    move_down(1);
    tap(KEY_BACK);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("About"));
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    tap(KEY_PLAY);
    CHECK_EQUAL(0, fake_hal_stall_test_count());
}

static void power_leaves_the_key_test_even_with_power_taps_ignored(void)
{
    start_app();
    open_diagnostics_row(DIAGNOSTICS_POWER_TAPS_INDEX);
    tap(KEY_PLAY);
    move_down(DIAGNOSTICS_KEYS_INDEX - DIAGNOSTICS_POWER_TAPS_INDEX);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Keys"));
    tap(KEY_POWER);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("About"));
    CHECK(fake_hal_display_on());
}

static void testing_keys_keeps_the_screen_on(void)
{
    start_app();
    open_diagnostics_row(DIAGNOSTICS_KEYS_INDEX);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    for (int count = 0; count < 8; count++) {
        wait_ms(DEFAULT_TIMEOUT_MS / 4);
        tap(KEY_MENU);
    }
    CHECK(fake_hal_display_on());
    CHECK(title_is("Keys"));
}

static void the_cpu_clock_cycles_through_24_96_and_200_mhz(void)
{
    start_app();
    open_diagnostics_row(DIAGNOSTICS_CPU_CLOCK_INDEX);
    CHECK_EQUAL(96, hal_system_clock_mhz());
    tap(KEY_PLAY);
    CHECK_EQUAL(200, hal_system_clock_mhz());
    tap(KEY_PLAY);
    CHECK_EQUAL(24, hal_system_clock_mhz());
    tap(KEY_PLAY);
    CHECK_EQUAL(96, hal_system_clock_mhz());
}

static void the_stall_test_asks_before_it_freezes_the_main_loop(void)
{
    start_app();
    open_diagnostics_row(DIAGNOSTICS_STALL_TEST_INDEX);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Freeze the player?"));
    CHECK_EQUAL(0, fake_hal_stall_test_count());
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    CHECK_EQUAL(0, fake_hal_stall_test_count());
    CHECK(title_is("About"));
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    move_down(1);
    tap(KEY_PLAY);
    CHECK_EQUAL(1, fake_hal_stall_test_count());
}

static void stray_presses_in_about_do_not_freeze_the_player(void)
{
    start_app();
    open_diagnostics_row(DIAGNOSTICS_STALL_TEST_INDEX);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    CHECK_EQUAL(0, fake_hal_stall_test_count());
}

static void the_watchdog_test_row_stops_everything_on_purpose(void)
{
    start_app();
    open_diagnostics_row(DIAGNOSTICS_WATCHDOG_TEST_INDEX);
    CHECK_EQUAL(0, fake_hal_watchdog_test_count());
    tap(KEY_PLAY);
    CHECK_EQUAL(1, fake_hal_watchdog_test_count());
}

static void ignored_power_taps_leave_the_screen_on_but_a_hold_still_switches_off(void)
{
    start_app();
    open_diagnostics_row(DIAGNOSTICS_POWER_TAPS_INDEX);
    tap(KEY_PLAY);
    tap(KEY_POWER);
    CHECK(fake_hal_display_on());
    hold_power();
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(1, fake_hal_power_off_count());
}

static void a_clock_that_does_not_lock_stays_where_it_was(void)
{
    start_app();
    fake_hal_refuse_clock_switch();
    open_diagnostics_row(DIAGNOSTICS_CPU_CLOCK_INDEX);
    tap(KEY_PLAY);
    CHECK_EQUAL(96, hal_system_clock_mhz());
    CHECK(title_is("About"));
}

static void the_profiler_row_switches_sampling_and_restarts_a_full_profile(void)
{
    start_app();
    open_diagnostics_row(DIAGNOSTICS_PROFILER_INDEX);
    CHECK(strcmp("Off", app_diagnostics_value(DIAGNOSTICS_PROFILER_INDEX)) == 0);
    tap(KEY_PLAY);
    CHECK_EQUAL(HAL_PROFILE_ON, hal_system_profile_state());
    CHECK(strcmp("On", app_diagnostics_value(DIAGNOSTICS_PROFILER_INDEX)) == 0);
    tap(KEY_PLAY);
    CHECK_EQUAL(HAL_PROFILE_OFF, hal_system_profile_state());
    fake_hal_fill_profile();
    CHECK(strcmp("Full", app_diagnostics_value(DIAGNOSTICS_PROFILER_INDEX)) == 0);
    tap(KEY_PLAY);
    CHECK_EQUAL(1, fake_hal_profile_reset_count());
    CHECK_EQUAL(HAL_PROFILE_ON, hal_system_profile_state());
}

static void about_wraps_from_keys_to_frame_time_without_experiment_rows(void)
{
    start_app();
    open_diagnostics_row(DIAGNOSTICS_PROFILER_INDEX + 1);
    CHECK(strcmp("1023", app_diagnostics_value(DIAGNOSTICS_PROFILER_INDEX + 1)) == 0);
    CHECK(!overlay_visible());
    tap(KEY_VOLUME_UP);
    tap(KEY_PLAY);
    CHECK(overlay_visible());
    CHECK(strcmp("On", app_diagnostics_value(DIAGNOSTICS_FRAME_TIME_INDEX)) == 0);
}

static void the_usb_sense_mode_is_normal_after_every_start(void)
{
    start_app();
    CHECK(!hal_system_usb_sense().kept_on);
}

static uint32_t events_of(DebugEventKind kind, uint32_t since)
{
    const DebugLog *log = debug_loop_log();
    uint32_t found = 0;
    for (uint32_t index = 0; index < debug_log_count(log); index++) {
        const DebugEvent *event = debug_log_at(log, index);
        bool fresh = debug_log_dropped(log) + index >= since;
        found += fresh && event->kind == kind ? 1 : 0;
    }
    return found;
}

static const DebugEvent *last_event(void)
{
    const DebugLog *log = debug_loop_log();
    return debug_log_at(log, debug_log_count(log) - 1);
}

static void a_key_gesture_is_logged_with_its_key_and_time(void)
{
    start_app();
    uint32_t before = debug_loop_log()->recorded;
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(1, events_of(DEBUG_EVENT_KEY, before));
    CHECK_EQUAL(DEBUG_EVENT_KEY, last_event()->kind);
    CHECK_EQUAL(KEY_VOLUME_UP | KEY_GESTURE_PRESS << 8 | 1023u << 16, last_event()->value);
    CHECK_EQUAL(now_ms, last_event()->time_ms);
}

static void ladder_readings_are_logged_only_while_the_key_test_is_open(void)
{
    start_app_with_library();
    uint32_t before = debug_loop_log()->recorded;
    tap(KEY_BACK);
    tap(KEY_BACK);
    CHECK_EQUAL(0, events_of(DEBUG_EVENT_LADDER, before));
    CHECK_EQUAL(2, events_of(DEBUG_EVENT_KEY, before));
    open_diagnostics_row(DIAGNOSTICS_KEYS_INDEX);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Keys"));
    before = debug_loop_log()->recorded;
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(2, events_of(DEBUG_EVENT_LADDER, before));
    CHECK_EQUAL(1, events_of(DEBUG_EVENT_KEY, before));
}

static void key_repeats_are_left_out_of_the_log(void)
{
    start_app();
    uint32_t before = debug_loop_log()->recorded;
    fake_hal_queue_transition(KEY_VOLUME_UP, true, now_ms);
    for (int count = 0; count < 20; count++) {
        wait_ms(100);
    }
    fake_hal_queue_transition(KEY_VOLUME_UP, false, now_ms);
    wait_ms(10);
    CHECK_EQUAL(1, events_of(DEBUG_EVENT_KEY, before));
}

static void a_screen_change_is_logged_with_its_depth_and_title(void)
{
    start_app();
    CHECK_EQUAL(DEBUG_EVENT_SCREEN, last_event()->kind);
    CHECK_EQUAL(1, last_event()->value);
    tap(KEY_PLAY);
    CHECK_EQUAL(DEBUG_EVENT_SCREEN, last_event()->kind);
    CHECK_EQUAL(2, last_event()->value);
    CHECK_EQUAL(0, memcmp(last_event()->text, "Music\0", 7));
    tap(KEY_BACK);
    CHECK_EQUAL(1, last_event()->value);
    CHECK_EQUAL(0, memcmp(last_event()->text, "Home\0", 5));
}

static void starting_and_pausing_a_track_is_logged_with_its_number(void)
{
    start_app_with_library();
    uint32_t before = debug_loop_log()->recorded;
    play_first_album_track();
    CHECK_EQUAL(1, events_of(DEBUG_EVENT_PLAYER, before));
    uint32_t track = app_player_status().track;
    tap(KEY_PLAY);
    CHECK_EQUAL(2, events_of(DEBUG_EVENT_PLAYER, before));
    CHECK_EQUAL(DEBUG_EVENT_PLAYER, last_event()->kind);
    CHECK_EQUAL(PLAYER_PAUSED | track << 8, last_event()->value);
}

static void new_underruns_are_logged_once_with_their_count(void)
{
    start_app();
    uint32_t before = debug_loop_log()->recorded;
    fake_hal_set_audio_stats((HalAudioStats){.underruns = 2, .output_underruns = 1});
    wait_ms(DEBUG_FOLLOW_MS);
    wait_ms(DEBUG_FOLLOW_MS);
    CHECK_EQUAL(1, events_of(DEBUG_EVENT_UNDERRUN, before));
    CHECK_EQUAL(1, events_of(DEBUG_EVENT_OUTPUT_UNDERRUN, before));
    fake_hal_set_audio_stats((HalAudioStats){.underruns = 3, .output_underruns = 1});
    wait_ms(DEBUG_FOLLOW_MS);
    CHECK_EQUAL(2, events_of(DEBUG_EVENT_UNDERRUN, before));
    CHECK_EQUAL(3, last_event()->value);
}

static void the_frame_figures_follow_the_frame_time_overlay(void)
{
    start_app();
    fake_hal_set_microseconds_per_read(100);
    for (int count = 0; count < 5; count++) {
        fake_hal_queue_transition(KEY_VOLUME_UP, count % 2 == 0, now_ms);
        wait_ms(FRAME_PACER_IDLE_MS);
    }
    DebugFrames frames = app_debug_frames();
    CHECK_EQUAL(app_frame_stats()->recorded, frames.count);
    CHECK(frames.count >= 5);
    CHECK_EQUAL(frame_stats_average_us(app_frame_stats()), frames.total_us);
    CHECK_EQUAL(frame_stats_worst_us(app_frame_stats()), frames.worst_us);
    CHECK(frames.total_us >= frames.update_us + frames.draw_us + frames.send_us);
    CHECK(frames.draw_us > 0);
}

static void load_script(const char *text)
{
    DebugScriptRun *run = debug_runner_script();
    DebugScriptHost host = {hal_system_version(), hal_system_restart_pending()};
    size_t length = strlen(text);
    memcpy(run->text, text, length < DEBUG_SCRIPT_BYTES ? length : DEBUG_SCRIPT_BYTES);
    debug_script_load(run, (uint32_t)length, host);
    debug_runner_begin();
}

static void run_script_for(uint32_t duration_ms)
{
    for (uint32_t elapsed = 0; elapsed < duration_ms; elapsed += SCRIPT_STEP_MS) {
        wait_ms(SCRIPT_STEP_MS);
    }
}

static const DebugScriptRun *run_script(const char *text, uint32_t duration_ms)
{
    load_script(text);
    run_script_for(duration_ms);
    return debug_runner_script();
}

static void run_first_song_script(const char *rest)
{
    char script[256];
    int used = snprintf(script, sizeof script, "build any\nplay");
    int rows = music_row(MUSIC_ALBUMS);
    for (int row = 0; row < rows; row++) {
        used += snprintf(script + used, sizeof script - (size_t)used, ",down");
    }
    snprintf(script + used, sizeof script - (size_t)used, ",play,play,play\n%s", rest);
    load_script(script);
    run_script_for((uint32_t)(rows + 4) * SCRIPT_KEY_MS);
}

static void a_long_power_press_saves_a_report_before_the_power_goes(void)
{
    start_app();
    hold_power();
    CHECK_EQUAL(0, fake_hal_saved_report_count());
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(1, fake_hal_power_off_count());
    CHECK_EQUAL(1, fake_hal_saved_report_count());
    CHECK_EQUAL(DEBUG_REPORT_SHUTDOWN, fake_hal_saved_report(0));
}

static void switching_off_on_usb_power_saves_a_report_on_the_way_into_charge_mode(void)
{
    start_app();
    fake_hal_set_battery(ON_USB);
    wait_ms(300);
    hold_power();
    wait_ms(GOODBYE_MS);
    CHECK(app_charging());
    CHECK_EQUAL(0, fake_hal_power_off_count());
    CHECK_EQUAL(1, fake_hal_saved_report_count());
    CHECK_EQUAL(DEBUG_REPORT_SHUTDOWN, fake_hal_saved_report(0));
}

static void a_cable_start_into_charge_mode_saves_no_report(void)
{
    fake_hal_reset();
    fake_hal_set_battery(ON_USB);
    fake_hal_set_usb_start(true);
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
    wait_ms(100);
    CHECK(app_charging());
    CHECK_EQUAL(0, fake_hal_saved_report_count());
}

static void unplugging_in_charge_mode_saves_a_report_before_the_power_goes(void)
{
    start_app();
    fake_hal_set_battery(ON_USB);
    wait_ms(300);
    hold_power();
    wait_ms(GOODBYE_MS);
    fake_hal_set_battery((HalBattery){.known = true, .percent = 64, .millivolts = 3900});
    wait_ms(500);
    CHECK_EQUAL(1, fake_hal_power_off_count());
    CHECK_EQUAL(2, fake_hal_saved_report_count());
    CHECK_EQUAL(DEBUG_REPORT_UNPLUGGED, fake_hal_saved_report(1));
}

static void an_empty_battery_saves_a_report_named_for_it(void)
{
    start_app();
    fake_hal_set_battery((HalBattery){.known = true, .percent = 0, .millivolts = 3400});
    for (int count = 0; count < 12; count++) {
        wait_ms(250);
    }
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(1, fake_hal_power_off_count());
    CHECK_EQUAL(DEBUG_REPORT_LOW_BATTERY, fake_hal_saved_report(0));
}

static void unplugging_from_charge_mode_after_low_battery_is_not_an_empty_power_off(void)
{
    start_app();
    fake_hal_set_battery((HalBattery){.known = true, .percent = 0, .millivolts = 3400});
    for (int count = 0; count < 12; count++) {
        wait_ms(250);
    }
    fake_hal_set_battery(ON_USB);
    wait_ms(GOODBYE_MS);
    CHECK(app_charging());
    CHECK_EQUAL(0, fake_hal_power_off_count());
    fake_hal_set_battery((HalBattery){.known = true, .percent = 50, .millivolts = 3850});
    wait_ms(500);
    CHECK_EQUAL(1, fake_hal_power_off_count());
    CHECK(!fake_hal_power_off_empty());
}

static void returning_from_an_overlay_restores_settings_live_preview(void)
{
    start_app_with_library();
    uint8_t saved = landscape_settings().brightness;
    open_setting(SETTINGS_BRIGHTNESS_INDEX);
    move_down(2);
    CHECK_EQUAL(saved + 2, fake_hal_display_brightness());
    app_ask_usb_mode();
    step();
    CHECK(title_is("Computer found"));
    CHECK_EQUAL(saved, fake_hal_display_brightness());
    tap(KEY_BACK);
    CHECK(title_is("Brightness"));
    CHECK_EQUAL(saved, fake_hal_display_brightness());
    move_down(1);
    CHECK_EQUAL(saved + 1, fake_hal_display_brightness());
    tap(KEY_BACK);
    CHECK_EQUAL(saved, fake_hal_display_brightness());
}

static void returning_from_an_overlay_restores_quick_settings_and_equalizer_previews(void)
{
    start_app_with_library();
    play_first_album_track();
    uint8_t saved = landscape_settings().brightness;
    tap(KEY_MENU);
    CHECK(title_is("Quick Settings"));
    move_down(5);
    tap(KEY_PLAY);
    CHECK(title_is("Brightness"));
    move_down(2);
    CHECK_EQUAL(saved + 2, fake_hal_display_brightness());
    app_ask_usb_mode();
    step();
    CHECK(title_is("Computer found"));
    CHECK_EQUAL(saved, fake_hal_display_brightness());
    tap(KEY_BACK);
    CHECK(title_is("Brightness"));
    CHECK_EQUAL(saved, fake_hal_display_brightness());
    move_down(1);
    CHECK_EQUAL(saved + 1, fake_hal_display_brightness());
    tap(KEY_BACK);
    CHECK_EQUAL(saved, fake_hal_display_brightness());
    CHECK(title_is("Quick Settings"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Equalizer"));
    move_down(1);
    CHECK(fake_hal_audio_equalizer().band_count > 0);
    app_ask_usb_mode();
    step();
    CHECK(title_is("Computer found"));
    CHECK_EQUAL(0, fake_hal_audio_equalizer().band_count);
    tap(KEY_BACK);
    CHECK(title_is("Equalizer"));
    move_down(1);
    CHECK(fake_hal_audio_equalizer().band_count > 0);
    tap(KEY_BACK);
    CHECK_EQUAL(0, fake_hal_audio_equalizer().band_count);

    hold_back();
    open_setting(SETTINGS_EQUALIZER_INDEX);
    CHECK(title_is("Equalizer"));
    move_down(1);
    CHECK(fake_hal_audio_equalizer().band_count > 0);
    app_ask_usb_mode();
    step();
    CHECK(title_is("Computer found"));
    CHECK_EQUAL(0, fake_hal_audio_equalizer().band_count);
    tap(KEY_BACK);
    CHECK(title_is("Equalizer"));
    move_down(1);
    CHECK(fake_hal_audio_equalizer().band_count > 0);
}

static void auto_off_names_its_report(void)
{
    start_app();
    wait_ms(6 * 60 * 1000);
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(1, fake_hal_power_off_count());
    CHECK_EQUAL(DEBUG_REPORT_AUTO_OFF, fake_hal_saved_report(0));
}

static void the_sleep_timer_names_its_report(void)
{
    start_app();
    open_setting(SETTINGS_SLEEP_INDEX);
    move_down(1);
    tap(KEY_PLAY);
    fake_hal_set_battery(ON_USB);
    wait_ms(FIFTEEN_MINUTES_MS);
    wait_ms(GOODBYE_MS);
    CHECK(fake_hal_saved_report_count() >= 1);
    CHECK_EQUAL(DEBUG_REPORT_SLEEP_TIMER, fake_hal_saved_report(0));
}

static void a_script_opens_cover_flow_logging_its_covers_and_starts_a_rescan(void)
{
    start_app_with_library();
    uint32_t before = debug_loop_log()->recorded;
    run_script("build any\nopen coverflow\nwait 100\n", 100 + 8 * SCRIPT_STEP_MS);
    CHECK(title_is("Cover Flow"));
    CHECK(events_of(DEBUG_EVENT_COVER, before) > 0);
    before = debug_loop_log()->recorded;
    fake_hal_set_empty_card(true);
    run_script("build any\nrescan full\n", 8 * SCRIPT_STEP_MS);
    CHECK(events_of(DEBUG_EVENT_SCAN, before) >= 2);
    CHECK(fake_hal_scratch_borrow_count() >= 1);
}

static void a_script_presses_keys_as_the_buttons_would(void)
{
    start_app();
    const DebugScriptRun *run = run_script("build any\nplay\n", 2 * SCRIPT_KEY_MS);
    CHECK(title_is("Music"));
    CHECK_EQUAL(DEBUG_LINE_OK, run->status[0]);
    CHECK_EQUAL(DEBUG_LINE_OK, run->status[1]);
    CHECK_EQUAL(DEBUG_SCRIPT_FINISHED, run->state);
}

static void a_script_moves_through_a_menu_without_changing_the_volume(void)
{
    start_app();
    int volume = fake_hal_audio_volume();
    run_script("build any\ndown,up,play\n", 4 * SCRIPT_KEY_MS);
    CHECK(title_is("Music"));
    run_script("build any\nback\ndown,play\n", 5 * SCRIPT_KEY_MS);
    CHECK(!title_is("Music"));
    CHECK(!title_is("Home"));
    CHECK_EQUAL(volume, fake_hal_audio_volume());
}

static void a_key_list_runs_in_order_with_long_presses(void)
{
    start_app();
    run_script("build any\nplay,play\nback:long\n", 4 * SCRIPT_KEY_MS + KEY_SCRIPT_LONG_MS);
    CHECK(title_is("Home"));
    CHECK_EQUAL(1, app_screen_depth());
}

static void a_script_plays_a_track(void)
{
    start_app_with_library();
    run_first_song_script("");
    CHECK(title_is("Now Playing"));
    CHECK(playing_path_is(HELLS_BELLS_PATH));
}

static void a_script_without_a_build_line_is_refused_and_still_reconnects(void)
{
    start_app();
    const DebugScriptRun *run = run_script("play\n", SCRIPT_KEY_MS);
    CHECK_EQUAL(DEBUG_SCRIPT_REFUSED_NO_BUILD, run->state);
    CHECK(title_is("Home"));
    CHECK_EQUAL(0, fake_hal_usb_reconnect_count());
    run_script_for(DEBUG_SCRIPT_END_MS);
    CHECK_EQUAL(1, fake_hal_usb_reconnect_count());
    CHECK_EQUAL(DEBUG_LINE_NOT_RUN, run->status[0]);
}

static void a_script_whose_code_cannot_load_is_aborted_and_still_reconnects(void)
{
    start_app();
    fake_hal_break_module(EXTENSION_MODULE_NUMBER, true);
    const DebugScriptRun *run = run_script("build any\nplay\n", SCRIPT_KEY_MS);
    CHECK_EQUAL(DEBUG_SCRIPT_ABORTED, run->state);
    CHECK(title_is("Home"));
    CHECK_EQUAL(DEBUG_LINE_NOT_RUN, run->status[1]);
    CHECK_EQUAL(0, fake_hal_usb_reconnect_count());
    run_script_for(DEBUG_SCRIPT_END_MS);
    CHECK_EQUAL(1, fake_hal_usb_reconnect_count());
    fake_hal_break_module(EXTENSION_MODULE_NUMBER, false);
}

static void a_script_for_another_build_is_refused(void)
{
    start_app();
    fake_hal_set_version("1.0.0-abc1234");
    CHECK_EQUAL(DEBUG_SCRIPT_REFUSED_BUILD,
                run_script("build 7777777\nplay\n", SCRIPT_KEY_MS)->state);
    CHECK(title_is("Home"));
    CHECK_EQUAL(DEBUG_SCRIPT_REFUSED_BUILD,
                run_script("build 1.0.0\nplay\n", SCRIPT_KEY_MS)->state);
    fake_hal_set_version("1.0.0");
    CHECK_EQUAL(DEBUG_SCRIPT_REFUSED_BUILD, run_script("build abc1234\n", SCRIPT_KEY_MS)->state);
}

static void a_script_for_this_build_runs(void)
{
    start_app();
    fake_hal_set_version("1.0.0-abc1234");
    const DebugScriptRun *run = run_script("# first\n\nbuild abc1234\nplay\n", 2 * SCRIPT_KEY_MS);
    CHECK_EQUAL(DEBUG_SCRIPT_FINISHED, run->state);
    CHECK(title_is("Music"));
}

static void a_script_waits_while_an_update_awaits_its_restart(void)
{
    start_app();
    fake_hal_set_restart_pending(true);
    CHECK_EQUAL(DEBUG_SCRIPT_REFUSED_RESTART_PENDING,
                run_script("build any\nplay\n", SCRIPT_KEY_MS)->state);
    fake_hal_set_restart_pending(false);
}

static void a_script_past_the_size_or_line_limit_is_refused(void)
{
    static char text[DEBUG_SCRIPT_BYTES + 64];
    start_app();
    strcpy(text, "build any\n");
    for (int line = 0; line < DEBUG_SCRIPT_LINES; line++) {
        strcat(text, "#\n");
    }
    CHECK_EQUAL(DEBUG_SCRIPT_REFUSED_TOO_LONG, run_script(text, SCRIPT_STEP_MS)->state);
    memset(text, '#', sizeof text - 1);
    memcpy(text, "build any\n", 10);
    text[sizeof text - 1] = '\0';
    CHECK_EQUAL(DEBUG_SCRIPT_REFUSED_TOO_LONG, run_script(text, SCRIPT_STEP_MS)->state);
}

static void an_unknown_line_is_reported_and_the_script_goes_on(void)
{
    start_app();
    const DebugScriptRun *run =
        run_script("build any\nerase 0x03004000 1\nwait soon\nplay\n", 3 * SCRIPT_KEY_MS);
    CHECK_EQUAL(DEBUG_LINE_UNKNOWN, run->status[1]);
    CHECK_EQUAL(DEBUG_LINE_BAD_ARGUMENT, run->status[2]);
    CHECK_EQUAL(DEBUG_LINE_OK, run->status[3]);
    CHECK(title_is("Music"));
}

static void wait_holds_the_script_for_its_time(void)
{
    start_app();
    load_script("build any\nwait 500\nplay\n");
    run_script_for(400);
    CHECK(title_is("Home"));
    run_script_for(100 + SCRIPT_KEY_MS);
    CHECK(title_is("Music"));
}

static void measure_resets_the_counters_and_records_the_window(void)
{
    start_app();
    fake_hal_set_microseconds_per_read(50);
    fake_hal_set_audio_stats((HalAudioStats){.underruns = 4, .blocks = 900});
    load_script("build any\nmeasure 400\n");
    run_script_for(4 * SCRIPT_STEP_MS);
    CHECK_EQUAL(1, fake_hal_audio_stats_reset_count());
    fake_hal_set_audio_stats((HalAudioStats){.buffered_ms = 150,
                                             .underruns = 6,
                                             .output_underruns = 1,
                                             .blocks = 10,
                                             .decode_max_us = 900,
                                             .decode_total_us = 5000,
                                             .read_max_us = 300,
                                             .read_total_us = 2000,
                                             .busy_us = 40000,
                                             .elapsed_us = 400000});
    run_script_for(420);
    const DebugScriptRun *run = debug_runner_script();
    const DebugMeasure *measure = &run->measures[0];
    CHECK_EQUAL(1, run->measure_count);
    CHECK_EQUAL(DEBUG_LINE_OK, run->status[1]);
    CHECK_EQUAL(2, measure->line);
    CHECK_EQUAL(400, measure->duration_ms);
    CHECK(measure->frames >= 3);
    CHECK(measure->frame_us >= measure->update_us + measure->draw_us + measure->send_us);
    CHECK(measure->frame_worst_us * measure->frames >= measure->frame_us);
    CHECK_EQUAL(1, measure->audio_running);
    CHECK_EQUAL(150, measure->buffered_ms);
    CHECK_EQUAL(2, measure->underruns);
    CHECK_EQUAL(1, measure->output_underruns);
    CHECK_EQUAL(10, measure->blocks);
    CHECK_EQUAL(5000, measure->handoff_us);
    CHECK_EQUAL(900, measure->handoff_max_us);
    CHECK_EQUAL(40000, measure->audio_busy_us);
    CHECK(measure->clock_us > 0);
}

static void measure_records_the_core_1_cycles_of_its_window(void)
{
    start_app();
    fake_hal_set_core1_load(4000000000u, 3900000000u);
    load_script("build any\nmeasure 400\n");
    run_script_for(4 * SCRIPT_STEP_MS);
    fake_hal_set_core1_load(40000000u, 15000000u);
    run_script_for(420);
    const DebugMeasure *measure = &debug_runner_script()->measures[0];
    CHECK_EQUAL(40000000u - 4000000000u, measure->core1_cycles);
    CHECK_EQUAL(15000000u - 3900000000u, measure->core1_idle_cycles);
}

static void a_fifth_measure_is_reported_as_failed(void)
{
    start_app();
    const DebugScriptRun *run =
        run_script("build any\nmeasure 8\nmeasure 8\nmeasure 8\nmeasure 8\nmeasure 8\n", 200);
    CHECK_EQUAL(DEBUG_SCRIPT_MEASURES, run->measure_count);
    CHECK_EQUAL(DEBUG_LINE_OK, run->status[4]);
    CHECK_EQUAL(DEBUG_LINE_FAILED, run->status[5]);
}

static void profile_commands_switch_and_clear_the_profiler(void)
{
    start_app();
    load_script("build any\nprofile on\nwait 100\nprofile reset\nprofile off\n");
    run_script_for(60);
    CHECK_EQUAL(HAL_PROFILE_ON, hal_system_profile_state());
    int resets = fake_hal_profile_reset_count();
    run_script_for(120);
    CHECK_EQUAL(resets + 1, fake_hal_profile_reset_count());
    CHECK_EQUAL(HAL_PROFILE_OFF, hal_system_profile_state());
}

static void usb_sense_commands_switch_the_experiment_without_hands(void)
{
    start_app();
    load_script("build any\nusb_sense kept_on\nwait 100\nusb_sense normal\n");
    run_script_for(60);
    CHECK(hal_system_usb_sense().kept_on);
    run_script_for(120);
    CHECK(!hal_system_usb_sense().kept_on);
    CHECK_EQUAL(DEBUG_LINE_OK, debug_runner_script()->status[3]);
}

static void peek_poke_and_gpio_lines_ask_the_board_and_keep_what_it_answers(void)
{
    start_app();
    fake_hal_set_probe_answer((HalProbe){true, HAL_PROBE_CABLE, 0x00000002, 0x00000003});
    const DebugScriptRun *run = run_script(
        "build any\npeek 0x500100E8\npoke 0x500100B4 0x000E0002\ngpio 0.14 function 1\n", 200);
    CHECK_EQUAL(3, fake_hal_probe_count());
    FakeProbeCall peek = fake_hal_probe_call(0);
    FakeProbeCall poke = fake_hal_probe_call(1);
    FakeProbeCall pin = fake_hal_probe_call(2);
    CHECK_EQUAL(HAL_PROBE_PEEK, peek.kind);
    CHECK_EQUAL(0x500100E8u, peek.first);
    CHECK_EQUAL(HAL_PROBE_POKE, poke.kind);
    CHECK_EQUAL(0x500100B4u, poke.first);
    CHECK_EQUAL(0x000E0002u, poke.second);
    CHECK_EQUAL(HAL_PROBE_PIN, pin.kind);
    CHECK_EQUAL(14u, pin.first);
    CHECK_EQUAL(DEBUG_PIN_FUNCTION | 1u << DEBUG_PIN_FUNCTION_SHIFT, pin.second);
    CHECK_EQUAL(3, run->probe_count);
    CHECK_EQUAL(3, run->probes[1].line);
    CHECK_EQUAL(HAL_PROBE_CABLE, run->probes[1].levels);
    CHECK_EQUAL(0x00000002u, run->probes[1].before);
    CHECK_EQUAL(0x00000003u, run->probes[1].after);
    CHECK(run->probes[2].time_ms >= run->probes[0].time_ms);
    CHECK_EQUAL(DEBUG_LINE_OK, run->status[1]);
    CHECK_EQUAL(DEBUG_LINE_OK, run->status[3]);
}

static void watch_and_frame_rate_lines_ask_the_board_with_both_words(void)
{
    start_app();
    fake_hal_set_probe_answer((HalProbe){true, 0, 0x00000200, 120});
    const DebugScriptRun *run =
        run_script("build any\nwatch 0x40160050 0xFFFFFFFF\nframe_rate 0xD0 0x10\n", 200);
    CHECK_EQUAL(2, fake_hal_probe_count());
    FakeProbeCall watch = fake_hal_probe_call(0);
    FakeProbeCall rate = fake_hal_probe_call(1);
    CHECK_EQUAL(HAL_PROBE_WATCH, watch.kind);
    CHECK_EQUAL(0x40160050u, watch.first);
    CHECK_EQUAL(0xFFFFFFFFu, watch.second);
    CHECK_EQUAL(HAL_PROBE_PANEL, rate.kind);
    CHECK_EQUAL(0x2B1u, rate.first);
    CHECK_EQUAL(0x10D0u, rate.second);
    CHECK_EQUAL(2, run->probe_count);
    CHECK_EQUAL(0x00000200u, run->probes[0].before);
    CHECK_EQUAL(120u, run->probes[0].after);
    CHECK_EQUAL(DEBUG_LINE_OK, run->status[2]);
}

static void dac_lines_ask_the_board_for_one_register_of_both_chips(void)
{
    start_app();
    fake_hal_set_probe_answer((HalProbe){true, 0, 0x31, 0x31});
    const DebugScriptRun *run = run_script("build any\ndac 0x080000\n", 200);
    CHECK_EQUAL(1, fake_hal_probe_count());
    FakeProbeCall dac = fake_hal_probe_call(0);
    CHECK_EQUAL(HAL_PROBE_DAC, dac.kind);
    CHECK_EQUAL(0x080000u, dac.first);
    CHECK_EQUAL(1, run->probe_count);
    CHECK_EQUAL(0x31u, run->probes[0].before);
    CHECK_EQUAL(0x31u, run->probes[0].after);
    CHECK_EQUAL(DEBUG_LINE_OK, run->status[1]);
}

static void rtc_read_lines_keep_the_registers_and_a_bus_error_fails_the_line(void)
{
    start_app();
    fake_hal_set_rtc_answer((HalRtcRead){HAL_RTC_OK, {0x00, 0x00, 0x05, 0x00, 0x12, 0x03}});
    const DebugScriptRun *run = run_script("build any\nrtc read\nwait 20\n", 200);
    CHECK_EQUAL(1, fake_hal_rtc_read_count());
    CHECK_EQUAL(1, run->rtc_count);
    CHECK_EQUAL(2, run->rtc[0].line);
    CHECK_EQUAL(HAL_RTC_OK, run->rtc[0].status);
    CHECK_EQUAL(0x12, run->rtc[0].registers[4]);
    CHECK_EQUAL(DEBUG_LINE_OK, run->status[1]);
    fake_hal_set_rtc_answer((HalRtcRead){.status = HAL_RTC_TIMEOUT});
    run = run_script("build any\nrtc read\nrtc read\nrtc read\nrtc read\nrtc read\n", 200);
    CHECK_EQUAL(4, run->rtc_count);
    CHECK_EQUAL(HAL_RTC_TIMEOUT, run->rtc[3].status);
    CHECK_EQUAL(DEBUG_LINE_FAILED, run->status[1]);
    CHECK_EQUAL(DEBUG_LINE_FAILED, run->status[5]);
}

static void rtc_set_writes_the_synced_time_and_refuses_without_one(void)
{
    start_app();
    fake_hal_set_rtc_answer((HalRtcRead){.status = HAL_RTC_OK});
    const DebugScriptRun *run = run_script("build any\nrtc set\nwait 20\n", 200);
    CHECK_EQUAL(HAL_RTC_NO_TIME, run->rtc[0].status);
    CHECK_EQUAL(DEBUG_RTC_SET, run->rtc[0].action);
    CHECK_EQUAL(0, fake_hal_rtc_read_count());
    CHECK_EQUAL(DEBUG_LINE_FAILED, run->status[1]);
    fake_hal_set_wall(1794390060u, 60);
    run = run_script("build any\nrtc set\nwait 20\n", 200);
    CHECK_EQUAL(HAL_RTC_OK, run->rtc[0].status);
    CHECK(fake_hal_rtc_written() - 1794390060u <= 1);
    CHECK_EQUAL(fake_hal_rtc_written(), run->rtc[0].written_s);
    CHECK_EQUAL(DEBUG_LINE_OK, run->status[1]);
    fake_hal_set_wall(0, 0);
}

static void a_probe_the_board_refuses_is_reported_and_leaves_no_record(void)
{
    start_app();
    fake_hal_set_probe_answer((HalProbe){.allowed = false});
    const DebugScriptRun *run = run_script("build any\npoke 0x60080000 1\nwait 20\n", 200);
    CHECK_EQUAL(1, fake_hal_probe_count());
    CHECK_EQUAL(0, run->probe_count);
    CHECK_EQUAL(DEBUG_LINE_REFUSED, run->status[1]);
    CHECK_EQUAL(DEBUG_LINE_OK, run->status[2]);
    CHECK_EQUAL(DEBUG_SCRIPT_FINISHED, run->state);
}

static void a_script_keeps_sixteen_probes_and_does_not_make_a_seventeenth(void)
{
    static char text[DEBUG_SCRIPT_BYTES];
    start_app();
    fake_hal_set_probe_answer((HalProbe){.allowed = true});
    strcpy(text, "build any\n");
    for (int index = 0; index < DEBUG_SCRIPT_PROBES + 1; index++) {
        strcat(text, "gpio 2.3 read\n");
    }
    const DebugScriptRun *run = run_script(text, 600);
    CHECK_EQUAL(DEBUG_SCRIPT_PROBES, fake_hal_probe_count());
    CHECK_EQUAL(DEBUG_SCRIPT_PROBES, run->probe_count);
    CHECK_EQUAL(DEBUG_LINE_OK, run->status[DEBUG_SCRIPT_PROBES]);
    CHECK_EQUAL(DEBUG_LINE_FAILED, run->status[DEBUG_SCRIPT_PROBES + 1]);
}

static void run_script_minutes(uint32_t minutes)
{
    for (uint32_t elapsed = 0; elapsed < minutes * 60000; elapsed += 500) {
        wait_ms(500);
    }
}

static void supply_off_holds_the_usb_supply_off_until_supply_on(void)
{
    start_app();
    load_script("build any\nsupply off\nwait 200\nsupply on\nwait 200\n");
    run_script_for(100);
    CHECK(fake_hal_supply_held_off());
    run_script_for(250);
    CHECK(!fake_hal_supply_held_off());
    CHECK_EQUAL(DEBUG_LINE_OK, debug_runner_script()->status[1]);
    CHECK_EQUAL(DEBUG_LINE_OK, debug_runner_script()->status[3]);
}

static void the_supply_comes_back_when_a_script_ends_without_saying_so(void)
{
    start_app();
    const DebugScriptRun *run = run_script("build any\nsupply off\nwait 100\n", 60);
    CHECK(fake_hal_supply_held_off());
    run_script_for(200);
    CHECK_EQUAL(DEBUG_SCRIPT_FINISHED, run->state);
    CHECK(!fake_hal_supply_held_off());
}

static void the_supply_comes_back_when_a_script_is_aborted_or_times_out(void)
{
    start_app();
    load_script("build any\nsupply off\nwait 60000\n");
    run_script_for(100);
    debug_runner_abort();
    CHECK(!fake_hal_supply_held_off());
    load_script("build any\nsupply off\nwait 60000\nwait 60000\nwait 60000\nwait 60000\n"
                "wait 60000\nwait 60000\n");
    run_script_for(100);
    CHECK(fake_hal_supply_held_off());
    run_script_minutes(6);
    CHECK_EQUAL(DEBUG_SCRIPT_TIMED_OUT, debug_runner_script()->state);
    CHECK(!fake_hal_supply_held_off());
}

static void the_supply_comes_back_and_the_script_stops_when_the_player_shuts_down(void)
{
    start_app();
    load_script("build any\nsupply off\nsoak 30\n");
    run_script_for(100);
    CHECK(fake_hal_supply_held_off());
    hold_power();
    CHECK(!fake_hal_supply_held_off());
    CHECK_EQUAL(DEBUG_SCRIPT_ABORTED, debug_runner_script()->state);
}

static void a_shutdown_right_after_a_script_cancels_its_reconnect(void)
{
    start_app();
    load_script("build any\nwait 1500\n");
    fake_hal_queue_transition(KEY_POWER, true, now_ms);
    run_script_for(1800);
    CHECK_EQUAL(DEBUG_SCRIPT_FINISHED, debug_runner_script()->state);
    CHECK_EQUAL(0, fake_hal_saved_report_count());
    run_script_for(1200);
    CHECK_EQUAL(1, fake_hal_saved_report_count());
    fake_hal_queue_transition(KEY_POWER, false, now_ms);
    run_script_for(DEBUG_SCRIPT_END_MS + 1000);
    CHECK_EQUAL(0, fake_hal_usb_reconnect_count());
}

static void screen_off_darkens_the_screen_at_once_and_screen_on_lights_it(void)
{
    start_app();
    load_script("build any\nscreen off\nwait 300\nscreen on\nwait 300\n");
    run_script_for(40);
    CHECK(!fake_hal_display_on());
    run_script_for(200);
    CHECK(!fake_hal_display_on());
    run_script_for(200);
    CHECK(fake_hal_display_on());
    CHECK_EQUAL(DEBUG_LINE_OK, debug_runner_script()->status[1]);
    CHECK_EQUAL(DEBUG_LINE_OK, debug_runner_script()->status[3]);
    CHECK(title_is("Home"));
}

static void a_dark_screen_from_a_script_wakes_on_a_key_as_after_the_timeout(void)
{
    start_app();
    run_script("build any\nscreen off\n", 100);
    CHECK(!fake_hal_display_on());
    tap(KEY_POWER);
    wait_ms(50);
    CHECK(fake_hal_display_on());
}

typedef struct DarkState {
    bool display_on;
    uint32_t pass_ms;
    uint32_t clock_mhz;
} DarkState;

static DarkState dark_state(void)
{
    return (DarkState){fake_hal_display_on(), app_pass_interval_ms(), hal_system_clock_mhz()};
}

static void a_script_screen_off_reaches_the_same_dark_state_as_a_power_tap(void)
{
    start_app();
    wait_ms(1000);
    tap(KEY_POWER);
    wait_ms(1000);
    DarkState tapped = dark_state();
    CHECK(!tapped.display_on);
    tap(KEY_POWER);
    wait_ms(1000);
    CHECK(fake_hal_display_on());
    run_script("build any\nscreen off\n", 1000);
    DarkState scripted = dark_state();
    CHECK_EQUAL(tapped.display_on, scripted.display_on);
    CHECK_EQUAL(tapped.pass_ms, scripted.pass_ms);
    CHECK_EQUAL(tapped.clock_mhz, scripted.clock_mhz);
}

static void a_soak_waits_its_minutes_and_records_both_ends(void)
{
    start_app();
    fake_hal_set_power_levels(HAL_PROBE_CABLE | HAL_PROBE_CHARGE_KNOWN | HAL_PROBE_CHARGE_PIN);
    fake_hal_set_power_samples(40);
    load_script("build any\nsupply off\nscreen off\nsoak 2\nscreen on\nwait 1000\n");
    run_script_for(100);
    const DebugScriptRun *run = debug_runner_script();
    CHECK_EQUAL(0, run->soak_count);
    uint32_t started_ms = run->soaks[0].started_ms;
    run_script_minutes(1);
    CHECK_EQUAL(0, run->soak_count);
    CHECK(!fake_hal_display_on());
    fake_hal_set_power_samples(42);
    fake_hal_set_idle_microseconds(40000000);
    fake_hal_set_power_levels(HAL_PROBE_CABLE | HAL_PROBE_CHARGE_KNOWN);
    run_script_minutes(1);
    wait_ms(500);
    CHECK_EQUAL(1, run->soak_count);
    const DebugSoak *soak = &run->soaks[0];
    CHECK_EQUAL(4, soak->line);
    CHECK_EQUAL(DEBUG_SOAK_DONE, soak->end);
    CHECK(soak->ended_ms - started_ms >= 120000 && soak->ended_ms - started_ms < 121000);
    CHECK_EQUAL(DEBUG_SOAK_CABLE | DEBUG_SOAK_CHARGE_KNOWN | DEBUG_SOAK_CHARGE_PIN |
                    DEBUG_SOAK_SUPPLY_OFF,
                soak->start.levels);
    CHECK_EQUAL(DEBUG_SOAK_CABLE | DEBUG_SOAK_CHARGE_KNOWN | DEBUG_SOAK_SUPPLY_OFF,
                soak->finish.levels);
    CHECK_EQUAL(40, soak->start.sample);
    CHECK_EQUAL(42, soak->finish.sample);
    CHECK_EQUAL(24, soak->start.clock_mhz);
    CHECK_EQUAL(24, soak->finish.clock_mhz);
    CHECK_EQUAL(40000, soak->idle_ms);
    CHECK_EQUAL(DEBUG_LINE_OK, run->status[3]);
    CHECK(fake_hal_supply_held_off());
    wait_ms(100);
    CHECK(fake_hal_display_on());
}

static void a_soak_with_the_screen_on_and_music_playing_says_so(void)
{
    start_app_with_library();
    run_first_song_script("soak 1\n");
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    run_script_minutes(1);
    wait_ms(500);
    const DebugScriptRun *run = debug_runner_script();
    CHECK_EQUAL(1, run->soak_count);
    CHECK_EQUAL(DEBUG_SOAK_DONE, run->soaks[0].end);
    CHECK_EQUAL(DEBUG_SOAK_AUDIO | DEBUG_SOAK_SCREEN, run->soaks[0].start.levels);
    CHECK_EQUAL(200, run->soaks[0].start.clock_mhz);
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    CHECK((run->soaks[0].finish.levels & DEBUG_SOAK_AUDIO) != 0);
    CHECK_EQUAL(200, run->soaks[0].finish.clock_mhz);
}

static void a_soak_adds_its_minutes_to_the_scripts_time_limit_and_outlasts_auto_off(void)
{
    start_app();
    load_script("build any\nsoak 6\nwait 100\n");
    run_script_minutes(6);
    run_script_for(3000);
    const DebugScriptRun *run = debug_runner_script();
    CHECK_EQUAL(DEBUG_SCRIPT_FINISHED, run->state);
    CHECK_EQUAL(DEBUG_SOAK_DONE, run->soaks[0].end);
    CHECK_EQUAL(DEBUG_LINE_OK, run->status[2]);
    CHECK_EQUAL(0, fake_hal_power_off_count());
}

static void wait_in_half_seconds(uint32_t duration_ms)
{
    for (uint32_t elapsed = 0; elapsed < duration_ms; elapsed += 500) {
        wait_ms(500);
    }
}

static void pause_now_playing_into_standby(void)
{
    play_first_album_track();
    tap(KEY_PLAY);
    wait_ms(1000);
    wait_ms(PLAYER_PAUSE_RELEASE_MS);
    CHECK_EQUAL(1, fake_hal_audio_release_count());
}

static const DebugEvent *last_player_event(void)
{
    const DebugLog *log = debug_loop_log();
    for (uint32_t index = debug_log_count(log); index > 0; index--) {
        const DebugEvent *event = debug_log_at(log, index - 1);
        if (event->kind == DEBUG_EVENT_PLAYER) {
            return event;
        }
    }
    return NULL;
}

static void standby_and_the_resume_from_it_are_logged_with_the_track(void)
{
    start_app_with_library();
    pause_now_playing_into_standby();
    uint32_t track = app_player_status().track;
    CHECK_EQUAL(DEBUG_PLAYER_STANDBY | track << 8, last_player_event()->value);
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PLAYING | track << 8, last_player_event()->value);
}

static void a_scripts_standby_off_keeps_a_long_pause_powered_until_standby_on(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_PLAY);
    load_script("build any\nstandby off\nwait 50000\nstandby on\nwait 50000\n");
    wait_in_half_seconds(45000);
    CHECK_EQUAL(0, fake_hal_audio_release_count());
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    wait_in_half_seconds(40000);
    CHECK_EQUAL(1, fake_hal_audio_release_count());
}

static void auto_off_counts_from_the_last_key_while_the_player_rests_in_standby(void)
{
    start_app_with_library();
    play_first_album_track();
    uint32_t paused_ms = now_ms;
    tap(KEY_PLAY);
    wait_ms(1000);
    wait_ms(PLAYER_PAUSE_RELEASE_MS);
    CHECK_EQUAL(1, fake_hal_audio_release_count());
    wait_in_half_seconds(paused_ms + 5 * 60 * 1000 - 2000 - now_ms);
    CHECK_EQUAL(0, fake_hal_power_off_count());
    wait_ms(4000);
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(1, fake_hal_power_off_count());
    CHECK_EQUAL(DEBUG_REPORT_AUTO_OFF, fake_hal_saved_report(0));
}

static void the_sleep_timer_runs_out_on_time_while_the_player_rests_in_standby(void)
{
    start_app_with_library();
    fake_hal_set_battery(
        (HalBattery){.known = true, .percent = 80, .millivolts = 3900, .usb_power = true});
    play_first_album_track();
    tap(KEY_PLAY);
    hold_back();
    open_setting(SETTINGS_SLEEP_INDEX);
    move_down(1);
    uint32_t set_ms = now_ms;
    tap(KEY_PLAY);
    wait_ms(1000);
    wait_ms(PLAYER_PAUSE_RELEASE_MS);
    CHECK_EQUAL(1, fake_hal_audio_release_count());
    int plays = fake_hal_audio_play_count();
    wait_in_half_seconds(set_ms + FIFTEEN_MINUTES_MS - 2000 - now_ms);
    CHECK(!app_charging());
    wait_ms(4000);
    wait_ms(GOODBYE_MS);
    CHECK(app_charging());
    CHECK_EQUAL(plays, fake_hal_audio_play_count());
    CHECK_EQUAL(1, fake_hal_audio_release_count());
}

static void a_key_press_ends_a_soak_early_and_gives_the_supply_back(void)
{
    start_app();
    load_script("build any\nsupply off\nsoak 30\nwait 60000\n");
    run_script_minutes(2);
    const DebugScriptRun *run = debug_runner_script();
    CHECK_EQUAL(0, run->soak_count);
    CHECK(fake_hal_supply_held_off());
    tap(KEY_VOLUME_UP);
    wait_ms(50);
    CHECK_EQUAL(1, run->soak_count);
    CHECK_EQUAL(DEBUG_SOAK_KEY, run->soaks[0].end);
    CHECK((run->soaks[0].start.levels & DEBUG_SOAK_SUPPLY_OFF) != 0);
    CHECK((run->soaks[0].finish.levels & DEBUG_SOAK_SUPPLY_OFF) != 0);
    CHECK_EQUAL(DEBUG_LINE_CUT_SHORT, run->status[2]);
    CHECK(!fake_hal_supply_held_off());
    CHECK_EQUAL(DEBUG_SCRIPT_RUNNING, run->state);
}

static void a_key_the_script_pressed_before_a_soak_does_not_end_it(void)
{
    start_app();
    load_script("build any\nplay\nsoak 1\n");
    run_script_for(30000);
    const DebugScriptRun *run = debug_runner_script();
    CHECK_EQUAL(0, run->soak_count);
    CHECK_EQUAL(DEBUG_LINE_NOT_RUN, run->status[2]);
    CHECK(title_is("Music"));
}

static void a_soak_keeps_a_fallback_at_the_normal_battery_cutoff(void)
{
    start_app();
    load_script("build any\nsupply off\nsoak 30\n");
    fake_hal_set_battery((HalBattery){.known = true, .percent = 40, .millivolts = 3700});
    run_script_minutes(2);
    fake_hal_set_battery(
        (HalBattery){.known = true, .percent = 20, .millivolts = 3439, .usb_power = true});
    run_script_for(40000);
    fake_hal_set_battery(
        (HalBattery){.known = true, .percent = 21, .millivolts = 3440, .usb_power = true});
    run_script_for(40000);
    const DebugScriptRun *run = debug_runner_script();
    CHECK_EQUAL(0, run->soak_count);
    fake_hal_set_battery(
        (HalBattery){.known = true, .percent = 20, .millivolts = 3439, .usb_power = true});
    run_script_for(55000);
    CHECK_EQUAL(0, run->soak_count);
    run_script_for(30000);
    CHECK_EQUAL(1, run->soak_count);
    CHECK_EQUAL(DEBUG_SOAK_LOW_BATTERY, run->soaks[0].end);
    CHECK_EQUAL(DEBUG_LINE_CUT_SHORT, run->status[2]);
    CHECK(!fake_hal_supply_held_off());
}

static void a_usb_session_stops_a_soak_and_the_record_says_stopped(void)
{
    start_app();
    load_script("build any\nsupply off\nsoak 30\n");
    run_script_minutes(1);
    debug_runner_abort();
    const DebugScriptRun *run = debug_runner_script();
    CHECK_EQUAL(1, run->soak_count);
    CHECK_EQUAL(DEBUG_SOAK_STOPPED, run->soaks[0].end);
    CHECK_EQUAL(DEBUG_SCRIPT_ABORTED, run->state);
    CHECK(!fake_hal_supply_held_off());
}

static void a_script_keeps_two_soaks_and_does_not_start_a_third(void)
{
    start_app();
    load_script("build any\nsoak 1\nsoak 1\nsoak 1\nwait 100\n");
    run_script_minutes(2);
    run_script_for(2000);
    const DebugScriptRun *run = debug_runner_script();
    CHECK_EQUAL(2, run->soak_count);
    CHECK_EQUAL(DEBUG_LINE_FAILED, run->status[3]);
    CHECK_EQUAL(DEBUG_LINE_OK, run->status[4]);
}

static void set_chooses_a_settings_option_as_the_screen_does(void)
{
    start_app();
    const DebugScriptRun *run = run_script("build any\nset Brightness=3\nset text size = "
                                           "large\nset Repeat=All\nset Hold Menu=Up Next\n",
                                           100);
    CHECK_EQUAL(DEBUG_LINE_OK, run->status[1]);
    CHECK_EQUAL(DEBUG_LINE_OK, run->status[2]);
    CHECK_EQUAL(DEBUG_LINE_OK, run->status[3]);
    CHECK_EQUAL(3, fake_hal_display_brightness());
    CHECK_EQUAL(REPEAT_ALL, app_player_status().repeat);
    Settings saved;
    uint32_t size = 0;
    const uint8_t *bytes =
        fake_hal_internal_file_bytes("/" FIRMWARE_DATA_DIRECTORY "/settings.bin", &size);
    CHECK(bytes != NULL && settings_decode(bytes, size, &saved));
    CHECK_EQUAL(3, saved.brightness);
    CHECK_EQUAL(TEXT_SIZE_LARGE, saved.text_size);
    CHECK_EQUAL(2, saved.long_press_action);
}

static void set_refuses_what_settings_does_not_offer(void)
{
    start_app();
    const DebugScriptRun *run = run_script(
        "build any\nset Brightness=11\nset Flash=on\nset Brightness 3\nset Equalizer=#9\n", 100);
    CHECK_EQUAL(DEBUG_LINE_FAILED, run->status[1]);
    CHECK_EQUAL(DEBUG_LINE_FAILED, run->status[2]);
    CHECK_EQUAL(DEBUG_LINE_BAD_ARGUMENT, run->status[3]);
    CHECK_EQUAL(DEBUG_LINE_FAILED, run->status[4]);
}

static uint32_t little_endian(const uint8_t *bytes, int count)
{
    uint32_t value = 0;
    for (int index = count - 1; index >= 0; index--) {
        value = value << 8 | bytes[index];
    }
    return value;
}

static void a_screenshot_holds_the_frame_the_strip_renderer_draws(void)
{
    const char *path = NULL;
    uint32_t size = 0;
    start_app();
    wait_ms(SPLASH_MS);
    wait_ms(FRAME_PACER_IDLE_MS);
    const DebugScriptRun *run = run_script("build any\nscreenshot home\n", 60);
    const uint8_t *shot = fake_hal_screenshot(&path, &size);
    CHECK_EQUAL(DEBUG_LINE_OK, run->status[1]);
    CHECK_EQUAL(1, run->screenshot_count);
    CHECK_EQUAL(2, run->screenshot_lines[0]);
    CHECK(strcmp("/" FIRMWARE_DATA_DIRECTORY "/debug/shot0.565", path) == 0);
    CHECK_EQUAL(32 + FULL_FRAME_PIXELS * 2, size);
    CHECK_EQUAL(0, memcmp(shot, "DSSH\x01\x01", 6));
    CHECK_EQUAL(HAL_DISPLAY_WIDTH, little_endian(shot + 6, 2));
    CHECK_EQUAL(HAL_DISPLAY_HEIGHT, little_endian(shot + 8, 2));
    CHECK_EQUAL(32, little_endian(shot + 10, 2));
    CHECK_EQUAL(0, memcmp(shot + 16, "home\0\0\0\0\0\0\0\0", 12));
    int different = 0;
    for (int y = 0; y < HAL_DISPLAY_HEIGHT; y++) {
        for (int x = 0; x < HAL_DISPLAY_WIDTH; x++) {
            const uint8_t *pixel = shot + 32 + 2 * (y * HAL_DISPLAY_WIDTH + x);
            different += little_endian(pixel, 2) != fake_hal_pixel(x, y);
        }
    }
    CHECK_EQUAL(0, different);
}

static void a_script_takes_at_most_four_screenshots_in_numbered_files(void)
{
    const char *path = NULL;
    uint32_t size = 0;
    start_app();
    const DebugScriptRun *run = run_script(
        "build any\nscreenshot a\nscreenshot b\nscreenshot c\nscreenshot d\nscreenshot e\n", 200);
    fake_hal_screenshot(&path, &size);
    CHECK_EQUAL(DEBUG_SCRIPT_SCREENSHOTS, run->screenshot_count);
    CHECK(strcmp("/" FIRMWARE_DATA_DIRECTORY "/debug/shot3.565", path) == 0);
    CHECK_EQUAL(DEBUG_LINE_OK, run->status[4]);
    CHECK_EQUAL(DEBUG_LINE_FAILED, run->status[5]);
}

static void a_screenshot_that_cannot_be_stored_is_reported_as_failed(void)
{
    start_app();
    fake_hal_set_reserve_result(HAL_RESERVE_NO_SPACE);
    const DebugScriptRun *run = run_script("build any\nscreenshot home\n", 60);
    CHECK_EQUAL(DEBUG_LINE_FAILED, run->status[1]);
    CHECK_EQUAL(0, run->screenshot_count);
}

static void reconnect_ends_the_script_and_asks_for_usb_at_once(void)
{
    start_app();
    const DebugScriptRun *run = run_script("build any\nreconnect\nplay\n", 2 * SCRIPT_KEY_MS);
    CHECK_EQUAL(DEBUG_SCRIPT_FINISHED, run->state);
    CHECK_EQUAL(DEBUG_LINE_OK, run->status[1]);
    CHECK_EQUAL(DEBUG_LINE_NOT_RUN, run->status[2]);
    CHECK(title_is("Home"));
    CHECK_EQUAL(1, fake_hal_usb_reconnect_count());
    run_script_for(2 * DEBUG_SCRIPT_END_MS);
    CHECK_EQUAL(1, fake_hal_usb_reconnect_count());
}

static void a_script_that_ends_without_reconnect_reconnects_after_the_safety_time(void)
{
    start_app();
    const DebugScriptRun *run = run_script("build any\nwait 100\n", 200);
    CHECK_EQUAL(DEBUG_SCRIPT_FINISHED, run->state);
    CHECK_EQUAL(0, fake_hal_usb_reconnect_count());
    run_script_for(DEBUG_SCRIPT_END_MS);
    CHECK_EQUAL(1, fake_hal_usb_reconnect_count());
    run_script_for(DEBUG_SCRIPT_END_MS);
    CHECK_EQUAL(1, fake_hal_usb_reconnect_count());
}

static void a_script_past_its_time_limit_is_stopped_and_reconnects(void)
{
    start_app();
    app_settings.settings.guide_revision = GUIDE_REVISION;
    load_script("build any\nwait 60000\nwait 60000\nwait 60000\nwait 60000\nwait 60000\n"
                "wait 60000\nplay\n");
    for (uint32_t elapsed = 0; elapsed < DEBUG_SCRIPT_LIMIT_MS + 1000; elapsed += 500) {
        wait_ms(500);
    }
    const DebugScriptRun *run = debug_runner_script();
    CHECK_EQUAL(DEBUG_SCRIPT_TIMED_OUT, run->state);
    CHECK_EQUAL(1, fake_hal_usb_reconnect_count());
    CHECK_EQUAL(DEBUG_LINE_NOT_RUN, run->status[6]);
    CHECK(title_is("Home"));
}

static void an_aborted_script_lets_go_of_the_key_it_holds(void)
{
    start_app();
    load_script("build any\ndown:held\nplay\n");
    run_script_for(1000);
    debug_runner_abort();
    step();
    const Theme *theme = expected_theme();
    int selected = 0;
    while (selected < 6 &&
           !selected_at(theme->metrics.header_height + selected * theme->metrics.row_height + 16)) {
        selected++;
    }
    CHECK(selected < 6);
    long pixels = fake_hal_pixels_written();
    uint32_t before = debug_loop_log()->recorded;
    run_script_for(2000);
    CHECK_EQUAL(DEBUG_SCRIPT_ABORTED, debug_runner_script()->state);
    CHECK(title_is("Home"));
    CHECK_EQUAL(pixels, fake_hal_pixels_written());
    CHECK_EQUAL(0, events_of(DEBUG_EVENT_SCREEN, before));
    tap(KEY_PLAY);
    static const char *const titles[] = {"Music",    "My Mixes", "Recap",
                                         "USB mode", "Clock",    "Settings"};
    CHECK(selected < 6 && title_is(titles[selected]));
}

static void a_script_lights_the_screen_and_leaves_the_charge_screen_before_it_starts(void)
{
    fake_hal_reset();
    fake_hal_set_battery(ON_USB);
    fake_hal_set_usb_start(true);
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
    CHECK(app_charging());
    wait_ms(CHARGE_DARK_MS);
    CHECK(!fake_hal_display_on());
    load_script("build any\nplay\n");
    run_script_for(SPLASH_MS + 3 * SCRIPT_KEY_MS);
    CHECK(!app_charging());
    CHECK(fake_hal_display_on());
    CHECK(title_is("Music"));
}

static void the_script_mark_follows_the_line_and_clears_at_the_end(void)
{
    start_app();
    load_script("build any\nwait 200\n");
    run_script_for(100);
    CHECK_EQUAL(2, fake_hal_script_mark());
    run_script_for(200);
    CHECK_EQUAL(0, fake_hal_script_mark());
}

static void script_steps_and_states_are_logged(void)
{
    start_app();
    uint32_t before = debug_loop_log()->recorded;
    run_script("build any\nwait 8\n", 100);
    CHECK_EQUAL(4, events_of(DEBUG_EVENT_SCRIPT, before));
    CHECK_EQUAL(DEBUG_SCRIPT_EVENT_STATE + DEBUG_SCRIPT_FINISHED, last_event()->value);
}

static void menu_opens_now_playing_from_anywhere_while_playing(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    CHECK(title_is("Home"));
    tap(KEY_MENU);
    CHECK(title_is("Now Playing"));
    int depth = app_screen_depth();
    tap(KEY_MENU);
    CHECK(title_is("Quick Settings"));
    CHECK_EQUAL(depth + 1, app_screen_depth());
}

static void back_from_home_opens_now_playing_during_playback(void)
{
    start_app_with_library();
    tap(KEY_BACK);
    CHECK(title_is("Home"));

    play_first_album_track();
    hold_back();
    CHECK(title_is("Home"));
    hold_back();
    CHECK(title_is("Home"));

    int plays = fake_hal_audio_play_count();
    tap(KEY_BACK);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(2, app_screen_depth());
    CHECK_EQUAL(plays, fake_hal_audio_play_count());

    tap(KEY_BACK);
    CHECK(title_is("Home"));
    tap(KEY_BACK);
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    tap(KEY_BACK);
    CHECK(title_is("Home"));
    tap(KEY_BACK);
    CHECK(title_is("Home"));
}

static void menu_does_nothing_while_nothing_plays(void)
{
    start_app_with_library();
    tap(KEY_MENU);
    CHECK(title_is("Home"));
}

static Color status_text_ink(void)
{
    const Theme *theme = expected_theme();
    return color_blend(theme->colors.header_background, theme->colors.header_text,
                       THEME_HEADER_SECONDARY_ALPHA);
}

static Rect left_of_battery(void)
{
    Rect body = status_bar_battery_body(expected_theme());
    return (Rect){body.x - 60, body.y, 56, body.height};
}

static void battery_readout_choice_saves_all_three_modes(void)
{
    start_app_with_library();
    fake_hal_set_battery((HalBattery){.known = true, .percent = HALF_BATTERY, .millivolts = 3800});
    Color ink = status_text_ink();
    open_setting(SETTINGS_STATUS_BAR_INDEX);
    CHECK(title_is("Status bar"));
    move_down(STATUS_BAR_BATTERY_PERCENT_INDEX);
    CHECK(!area_has_color(left_of_battery(), ink));
    tap(KEY_PLAY);
    CHECK(title_is("Battery readout"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Status bar"));
    CHECK(area_has_color(left_of_battery(), ink));
    Settings chosen;
    CHECK(saved_settings(&chosen));
    CHECK(chosen.battery_percent);
    tap(KEY_PLAY);
    CHECK(title_is("Battery readout"));
    move_down(1);
    tap(KEY_PLAY);
    SettingsStore loaded;
    settings_store_load(&loaded);
    CHECK(loaded.settings.battery_percent);
    CHECK(loaded.battery.show_time);
    CHECK(area_has_color(left_of_battery(), ink));

    tap(KEY_PLAY);
    CHECK(title_is("Battery readout"));
    move_up(2);
    tap(KEY_PLAY);
    settings_store_load(&loaded);
    CHECK(!loaded.settings.battery_percent);
    CHECK(!loaded.battery.show_time);
    restart_app();
    CHECK(saved_settings(&chosen));
    CHECK(!chosen.battery_percent);
}

static void the_battery_percentage_returns_after_leaving_usb_power(void)
{
    start_app_with_library();
    SettingsStore saved;
    settings_store_load(&saved);
    saved.settings.battery_percent = true;
    CHECK(settings_store_save(&saved));
    app_reset_for_test();
    restart_app();

    HalBattery unplugged = {.known = true, .percent = 79, .millivolts = 3964};
    fake_hal_set_battery(unplugged);
    wait_ms(500);
    CHECK((app_status_items() & STATUS_BAR_PERCENT) != 0);

    HalBattery battery = {.known = true, .percent = 85, .usb_power = true, .charge_disabled = true};
    fake_hal_set_battery(battery);
    wait_ms(500);
    CHECK((app_status_items() & STATUS_BAR_PERCENT) == 0);

    fake_hal_set_battery(unplugged);
    wait_ms(500);
    CHECK((app_status_items() & STATUS_BAR_PERCENT) != 0);
}

static void check_time_left_label(const char *label, bool compact)
{
    static Color pixels[FULL_FRAME_PIXELS];
    Theme theme = *app_theme();
    CHECK_EQUAL(compact, theme.status_bar_compact);
    StatusBarState state = {
        .battery_known = true, .battery_percent = HALF_BATTERY, .percent = label};
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, HAL_DISPLAY_WIDTH, HAL_DISPLAY_HEIGHT});
    header_draw(&canvas, &theme, "");
    status_bar_draw(&canvas, &theme, state);
    Rect area = compact ? status_bar_battery_body(&theme)
                        : status_bar_item_area(&theme, &state, STATUS_BAR_PERCENT);
    CHECK(area.width > 0);
    for (int y = area.y; y < area.y + area.height; y++) {
        for (int x = area.x; x < area.x + area.width; x++) {
            CHECK_EQUAL(canvas_pixel_at(&canvas, x, y), fake_hal_pixel(x, y));
        }
    }
}

static void the_battery_estimate_refreshes_both_status_bar_layouts_at_the_same_percent(void)
{
    for (int compact = 0; compact < 2; compact++) {
        start_app_with_library();
        SettingsStore saved;
        settings_store_load(&saved);
        saved.settings.battery_percent = true;
        saved.settings.status_bar_compact = compact != 0;
        saved.settings.screen_timeout = SCREEN_TIMEOUT_OPTION_COUNT - 1;
        saved.settings.guide_revision = GUIDE_REVISION;
        saved.settings.auto_off = 0;
        CHECK(settings_store_save(&saved));
        saved.battery = (BatteryEstimate){.show_time = true,
                                          .habit = 400,
                                          .rate = {[BATTERY_LOAD_SCREEN] = 400},
                                          .learned = {[BATTERY_LOAD_SCREEN] = 2},
                                          .dirty = true};
        CHECK(battery_model_save(&saved.battery));
        app_reset_for_test();
        restart_app();
        fake_hal_set_battery(
            (HalBattery){.known = true, .percent = HALF_BATTERY, .millivolts = 3861});
        wait_ms(500);
        check_time_left_label("50%", compact != 0);
        int loads = fake_hal_module_loads();
        for (int i = 0; i < 4; i++) {
            wait_ms(BATTERY_ESTIMATE_SAMPLE_MS);
        }
        check_time_left_label("~13h", compact != 0);
        for (uint16_t mv = 3841; mv >= 3761; mv -= 20) {
            fake_hal_set_battery(
                (HalBattery){.known = true, .percent = HALF_BATTERY, .millivolts = mv});
            wait_ms(BATTERY_ESTIMATE_SAMPLE_MS);
        }
        check_time_left_label("~11h", compact != 0);
        CHECK_EQUAL(loads, fake_hal_module_loads());
    }
}

static void the_status_bar_shows_the_set_time_and_nothing_without_one(void)
{
    start_app_with_library();
    fake_hal_set_battery((HalBattery){.known = true, .percent = HALF_BATTERY, .millivolts = 3800});
    Color ink = status_text_ink();
    StatusBarState state = {
        .battery_known = true, .battery_percent = HALF_BATTERY, .clock = "09:41"};
    Rect clock = status_bar_clock_area(expected_theme(), state);
    wait_ms(500);
    CHECK(!area_has_color(clock, ink));
    fake_hal_set_wall(1794390060u, 0);
    wait_ms(500);
    CHECK(area_has_color(clock, ink));
    fake_hal_set_wall(0, 0);
    wait_ms(500);
    CHECK(!area_has_color(clock, ink));
}

static void check_status_clock(const char *text)
{
    static Color pixels[FULL_FRAME_PIXELS];
    const Theme *theme = expected_theme();
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, HAL_DISPLAY_WIDTH, HAL_DISPLAY_HEIGHT});
    StatusBarState state = {.battery_known = true, .battery_percent = HALF_BATTERY, .clock = text};
    header_draw(&canvas, theme, app_screen_title());
    status_bar_draw(&canvas, theme, state);
    Rect area = status_bar_clock_area(theme, state);
    CHECK(status_bar_clock_fits(theme, state));
    for (int y = area.y; y < area.y + area.height; y++) {
        for (int x = area.x; x < area.x + area.width; x++) {
            CHECK_EQUAL(canvas_pixel_at(&canvas, x, y), fake_hal_pixel(x, y));
        }
    }
}

static void date_and_time_opens_next_to_clock_format(void)
{
    start_app_with_library();
    open_setting(SETTINGS_DATE_TIME_INDEX);
    CHECK(title_is("Date & time"));
}

static void menu_moves_between_date_and_time_fields_with_a_track_loaded(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    CHECK(app_player_status().has_track);
    fake_hal_set_wall(1767225600u, 0);
    fake_hal_set_rtc_answer((HalRtcRead){.status = HAL_RTC_OK});
    open_setting(SETTINGS_DATE_TIME_INDEX);
    CHECK(title_is("Date & time"));
    for (int field = 0; field < 4; field++) {
        tap(BOARD_INPUT_HAS_WHEEL ? KEY_PLAY : KEY_MENU);
    }
    CHECK(title_is("Date & time"));
    tap(KEY_VOLUME_UP);
#if BOARD_INPUT_HAS_WHEEL
    tap(KEY_PLAY);
#else
    hold(KEY_MENU);
    tap(KEY_VOLUME_UP);
#endif
    tap(KEY_PLAY);
    CHECK(title_is("Display & text"));
    CHECK_EQUAL(BOARD_INPUT_HAS_WHEEL ? 1767225660u : 1767229260u, fake_hal_rtc_written());
}

static void start_app_without_back_hint(void)
{
    start_app_with_library();
    if (!BOARD_INPUT_HAS_WHEEL) {
        return;
    }
    SettingsStore saved;
    settings_store_load(&saved);
    saved.settings.hide_back_hint = true;
    CHECK(settings_store_save(&saved));
    app_reset_for_test();
    restart_app();
    wait_ms(800);
}

static void hiding_the_status_clock_keeps_the_clock_and_calendar_available(void)
{
    start_app_without_back_hint();
    SettingsStore saved;
    settings_store_load(&saved);
    saved.settings.status_clock = false;
    saved.settings.status_bar_compact = true;
    CHECK(settings_store_save(&saved));
    fake_hal_set_wall(1794390060u, 0);
    restart_app();
    move_down(4);
    tap(KEY_PLAY);
    CHECK(title_is("Clock"));
    CHECK((app_status_items() & STATUS_BAR_CLOCK) == 0);
    tap(KEY_PLAY);
    CHECK(title_is("Calendar"));
    CHECK((app_status_items() & STATUS_BAR_CLOCK) == 0);
}

static void a_failed_status_clock_save_keeps_the_time_visible_and_can_be_retried(void)
{
    start_app_without_back_hint();
    fake_hal_set_wall(1794390060u, 0);
    open_setting(SETTINGS_STATUS_BAR_INDEX);
    move_down(STATUS_BAR_CLOCK_INDEX);
    fake_hal_fail_internal_writes(SETTINGS_STORE_PATH);
    tap(KEY_PLAY);
    CHECK(toast_is(i18n_text(STR_SETTINGS_NOT_SAVED)));
    CHECK((app_status_items() & STATUS_BAR_CLOCK) != 0);
    fake_hal_fail_internal_writes(NULL);
    tap(KEY_PLAY);
    CHECK((app_status_items() & STATUS_BAR_CLOCK) == 0);
    CHECK(app_store_clock_offset(-480, true));
    Settings saved;
    CHECK(saved_settings(&saved));
    CHECK(!saved.status_clock);
    CHECK_EQUAL(-480, saved.clock_offset_minutes);
}

static void the_status_clock_can_be_hidden_across_restarts_and_shown_again(void)
{
    start_app_without_back_hint();
    fake_hal_set_wall(1794390060u, 0);
    wait_ms(500);
    CHECK((app_status_items() & STATUS_BAR_CLOCK) != 0);
    open_setting(SETTINGS_STATUS_BAR_INDEX);
    move_down(STATUS_BAR_CLOCK_INDEX);
    tap(KEY_PLAY);
    CHECK(title_is("Status bar"));
    CHECK((app_status_items() & STATUS_BAR_CLOCK) == 0);
    restart_app();
    wait_ms(800);
    CHECK((app_status_items() & STATUS_BAR_CLOCK) == 0);
    open_setting(SETTINGS_STATUS_BAR_INDEX);
    move_down(STATUS_BAR_CLOCK_INDEX);
    tap(KEY_PLAY);
    wait_ms(500);
    CHECK((app_status_items() & STATUS_BAR_CLOCK) != 0);
}

static void saving_date_and_time_refreshes_the_status_bar_without_restarting(void)
{
    start_app_without_back_hint();
    fake_hal_set_battery((HalBattery){.known = true, .percent = HALF_BATTERY, .millivolts = 4000});
    fake_hal_set_rtc_answer((HalRtcRead){.status = HAL_RTC_OK});
    open_setting(SETTINGS_DATE_TIME_INDEX);
    for (int field = 0; field < 4; field++) {
        tap(BOARD_INPUT_HAS_WHEEL ? KEY_PLAY : KEY_MENU);
    }
    tap(KEY_VOLUME_UP);
    tap(KEY_PLAY);
#if BOARD_INPUT_HAS_WHEEL
    tap(KEY_PLAY);
#endif
    CHECK(title_is("Display & text"));
    wait_ms(2000);
    settle();
    check_status_clock("00:01");
    CHECK_EQUAL(1767225660u, fake_hal_rtc_written());
}

static void the_clock_format_choice_is_saved_and_about_precedes_the_guide(void)
{
    start_app_without_back_hint();
    fake_hal_set_battery((HalBattery){.known = true, .percent = HALF_BATTERY, .millivolts = 3800});
    fake_hal_set_wall(1794390060u, 0);
    open_setting(SETTINGS_CLOCK_FORMAT_INDEX);
    CHECK(title_is("Display & text"));
    Settings chosen;
    CHECK(saved_settings(&chosen));
    CHECK(!chosen.clock_24h);
    wait_ms(500);
    check_status_clock("9:41 AM");
    fake_hal_set_wall(1794439800u, 0);
    wait_ms(500);
    check_status_clock("11:30 PM");
    restart_app();
    CHECK(saved_settings(&chosen));
    CHECK(!chosen.clock_24h);
    move_down(HOME_SETTINGS_INDEX);
    tap(KEY_PLAY);
    move_up(2);
    tap(KEY_PLAY);
    CHECK(title_is("About"));
}

static void a_calendar_month_title_keeps_its_room_before_the_status_clock(void)
{
    start_app_with_library();
    SettingsStore chosen;
    settings_store_load(&chosen);
    chosen.settings.clock_24h = false;
    chosen.settings.battery_percent = true;
    CHECK(settings_store_save(&chosen));
    fake_hal_set_wall(1794390060u, 0);
    fake_hal_set_battery((HalBattery){.known = true, .percent = 64, .millivolts = 3800});
    restart_app();
    move_down(4);
    tap(KEY_PLAY);
    CHECK(title_is("Clock"));
    tap(KEY_PLAY);
    CHECK(title_is("Calendar"));
    text_spy_reset();
    wait_ms(500);
#if BOARD_INPUT_HAS_WHEEL
    CHECK(text_shown("November 2026"));
    CHECK(text_shown("9:41 AM"));
#else
    static Color pixels[FULL_FRAME_PIXELS];
    Theme shown = *expected_theme();
    const Theme *theme = &shown;
    StatusBarState state = {.battery_known = true,
                            .battery_percent = 64,
                            .percent = "64%",
                            .clock = "9:41 AM",
                            .title_width = text_width(theme->fonts.header, "November 2026"),
                            .logo = true};
    Rect room = status_bar_title_area(theme, &state);
    shown.header_room = (HeaderRoom){(int16_t)room.x, (int16_t)(room.x + room.width), 0};
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, HAL_DISPLAY_WIDTH, HAL_DISPLAY_HEIGHT});
    header_draw(&canvas, theme, "November 2026");
    status_bar_draw(&canvas, theme, state);
    for (int y = 0; y < theme->metrics.header_height; y++) {
        for (int x = 0; x < theme->metrics.screen_width; x++) {
            CHECK_EQUAL(canvas_pixel_at(&canvas, x, y), fake_hal_pixel(x, y));
        }
    }
#endif
}

static void normalization_choices_apply_and_survive_restart(void)
{
    start_app_with_library();
    open_setting(SETTINGS_REPLAY_GAIN_INDEX);
    CHECK(title_is("ReplayGain"));
    move_down(2);
    tap(KEY_PLAY);
    CHECK(title_is("Sound"));
    Settings chosen;
    CHECK(saved_settings(&chosen));
    CHECK_EQUAL(REPLAY_GAIN_ALBUM, chosen.replay_gain.mode);
    CHECK(chosen.replay_gain.prevent_clipping);
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Sound"));
    CHECK(saved_settings(&chosen));
    CHECK_EQUAL(REPLAY_GAIN_ALBUM, chosen.replay_gain.mode);
    CHECK(!chosen.replay_gain.prevent_clipping);
    restart_app();
    CHECK(saved_settings(&chosen));
    CHECK_EQUAL(REPLAY_GAIN_ALBUM, chosen.replay_gain.mode);
    CHECK(!chosen.replay_gain.prevent_clipping);
}

static void store_normalization_record(uint8_t *record, uint32_t fingerprint, uint32_t index)
{
    uint8_t prefix[8];
    hash_store(prefix, fingerprint);
    hash_store(prefix + 4, index);
    hash_store(record, 75536 + index);
    hash_store(record + 4, 64536 + index);
    hash_store(record + 8, 32768 + index);
    hash_store(record + 12, 42768 + index);
    hash_store(record + 16,
               hash_update(hash_update(HASH_START, prefix, sizeof prefix), record, 16));
}

static void start_app_with_normalization_tags(void)
{
    static FixtureLibrary fixture;
    Library *library = fixture_library_open(&fixture);
    uint32_t fingerprint = library_fingerprint(library);
    uint32_t count = library_count(library, LIBRARY_TRACKS);
    uint8_t *header = fixture.bytes + fixture.size;
    memset(header, 0, 20 + count * 20);
    memcpy(header, "DSRG", 4);
    header[4] = 1;
    header[6] = 20;
    hash_store(header + 8, count);
    hash_store(header + 12, fingerprint);
    hash_store(header + 16, hash_update(HASH_START, header, 16));
    for (uint32_t index = 0; index < count; index++) {
        store_normalization_record(header + 20 + index * 20, fingerprint, index);
    }
    start_app_with_database(fixture.bytes, fixture.size + 20 + count * 20);
}

static void normalization_previews_current_and_queued_audio_and_back_restores_it(void)
{
    start_app_with_normalization_tags();
    play_first_album_track();
    int plays = fake_hal_audio_play_count();
    hold_back();
    open_setting(SETTINGS_REPLAY_GAIN_INDEX);
    move_down(1);
    CHECK_EQUAL(32768, fake_hal_audio_replay_gain());
    CHECK_EQUAL(32769, fake_hal_audio_queued_replay_gain());
    SettingsStore store;
    settings_store_load(&store);
    CHECK_EQUAL(REPLAY_GAIN_OFF, store.settings.replay_gain.mode);
    tap(KEY_BACK);
    CHECK_EQUAL(REPLAY_GAIN_UNITY, fake_hal_audio_replay_gain());
    CHECK_EQUAL(REPLAY_GAIN_UNITY, fake_hal_audio_queued_replay_gain());
    tap(KEY_PLAY);
    move_down(2);
    CHECK_EQUAL(42768, fake_hal_audio_replay_gain());
    tap(KEY_PLAY);
    CHECK_EQUAL(42768, fake_hal_audio_replay_gain());
    CHECK(saved_settings(&store.settings));
    CHECK_EQUAL(REPLAY_GAIN_ALBUM, store.settings.replay_gain.mode);
    CHECK_EQUAL(plays, fake_hal_audio_play_count());
}

static void clipping_toggles_inline_and_updates_current_and_queued_audio(void)
{
    start_app_with_normalization_tags();
    play_first_album_track();
    hold_back();
    open_setting(SETTINGS_REPLAY_GAIN_INDEX);
    move_down(1);
    tap(KEY_PLAY);
    move_down(SETTINGS_CLIPPING_INDEX - SETTINGS_REPLAY_GAIN_INDEX);
    tap(KEY_PLAY);
    CHECK(title_is("Sound"));
    CHECK_EQUAL(75536, fake_hal_audio_replay_gain());
    CHECK_EQUAL(75537, fake_hal_audio_queued_replay_gain());
    Settings chosen;
    CHECK(saved_settings(&chosen));
    CHECK(!chosen.replay_gain.prevent_clipping);
    tap(KEY_PLAY);
    CHECK_EQUAL(32768, fake_hal_audio_replay_gain());
    CHECK(saved_settings(&chosen));
    CHECK(chosen.replay_gain.prevent_clipping);
}

static void dac_choices_made_during_usb_are_saved_with_the_settings(void)
{
    fake_hal_reset();
    app_start();
    AppDacSettings dac = app_dac_settings();
    dac.volume = 21;
    dac.gain = GAIN_HIGH;
    dac.output = (uint8_t)(OUTPUT_CHOICE_COUNT - 1);
    dac.usb_audio = (UsbAudioChoices){.look = 4, .charging = 4, .brightness = 3};
    app_remember_dac(&dac);
    app_step();
    Settings saved;
    CHECK(saved_settings(&saved));
    CHECK_EQUAL(0xE4, saved.usb_audio);
    CHECK_EQUAL(settings_defaults().battery_care, saved.battery_care);
    CHECK_EQUAL(settings_defaults().brightness, saved.brightness);
    CHECK(usb_audio_same(dac.usb_audio, app_dac_settings().usb_audio));
    CHECK_EQUAL(21, saved.dac_volume);
    CHECK_EQUAL(GAIN_HIGH, saved.gain);
    CHECK_EQUAL(OUTPUT_CHOICE_COUNT - 1, saved.output);
    CHECK_EQUAL(21, app_dac_settings().volume);
    app_stop();
}

static void a_profile_chosen_in_dac_mode_is_committed_after_the_session(void)
{
    fake_hal_reset();
    CHECK_EQUAL(HAL_RESERVE_CREATED,
                hal_internal_file_reserve(HEADPHONE_STORE_PATH, HEADPHONE_FILE_BYTES));
    HeadphoneStore store;
    headphone_store_load(&store);
    HeadphoneProfiles profiles = headphone_profiles_defaults();
    profiles.count = 1;
    profiles.slots[0] = headphone_profile_defaults();
    profiles.slots[0].trim_half_db = 12;
    memcpy(profiles.slots[0].name, "Studio", sizeof "Studio");
    CHECK_EQUAL(STORE_DONE, headphone_file_save(&store.file, &profiles));
    app_start();
    settle();
    CHECK_EQUAL(1, app_headphone_profiles()->count);
    CHECK(headphone_profiles_valid(&profiles));
    CHECK(headphone_profiles_valid(app_headphone_profiles()));
    AppDacSettings dac = app_dac_settings();
    CHECK_EQUAL(HEADPHONE_PROFILE_NONE, dac.headphones);
    dac.volume = 20;
    dac.headphones = 0;
    app_remember_dac(&dac);
    app_step();
    CHECK_EQUAL(0, app_headphone_profiles()->current);
    CHECK(hal_audio_headphones().left < headphone_audio_defaults().left);
    Settings saved;
    CHECK(saved_settings(&saved));
    CHECK_EQUAL(20, saved.dac_volume);
    CHECK_EQUAL(0, app_dac_settings().headphones);
    app_stop();
}

static void play_on_usb_power_can_be_saved_and_is_applied_again_after_restart(void)
{
    start_app_with_library();
    const DebugScriptRun *run =
        run_script("build any\nset When plugged in=Run from USB power\n", 100);
    CHECK_EQUAL(DEBUG_LINE_OK, run->status[1]);
    CHECK_EQUAL(2, fake_hal_battery_care_mode());
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(2, settings.battery_care);
    restart_app();
    CHECK_EQUAL(2, fake_hal_battery_care_mode());
    run = run_script("build any\nset When plugged in=Charge & play\n", 100);
    CHECK_EQUAL(DEBUG_LINE_OK, run->status[1]);
    CHECK_EQUAL(0, fake_hal_battery_care_mode());
}

static void a_cable_with_play_on_usb_power_saved_says_which_mode_is_on(void)
{
    start_app_with_library();
    run_script("build any\nset When plugged in=Run from USB power\n", 100);
    wait_ms(2000);
    fake_hal_set_battery(ON_USB);
    wait_ms(500);
    CHECK(toast_is("Run from USB power"));
    CHECK_EQUAL(PLUG_CARE_USB, fake_hal_battery_care_mode());
}

static bool the_prompt_offers_usb_power(void)
{
    text_spy_reset();
    for (int row = 0; row < 4; row++) {
        move_down(1);
    }
    CHECK(text_shown("USB audio (DAC)"));
    return text_shown("Run from USB power");
}

static void unplugging_ends_a_one_time_play_on_usb_power(void)
{
    start_app_with_library();
    fake_hal_set_battery(ON_USB);
    wait_ms(500);
    app_ask_usb_mode();
    step();
    if (!BOARD_POWER_HAS_USB_SUPPLY_CONTROL) {
        CHECK(!the_prompt_offers_usb_power());
        return;
    }
    move_down(2);
    tap(KEY_PLAY);
    CHECK_EQUAL(PLUG_CARE_USB, fake_hal_battery_care_mode());
    HalBattery unplugged = ON_USB;
    unplugged.usb_power = false;
    unplugged.charging = false;
    fake_hal_set_battery(unplugged);
    wait_ms(500);
    CHECK_EQUAL(PLUG_CARE_FULL, fake_hal_battery_care_mode());
}

static const HalBluetoothDevice STANDBY_BUDS = {.address = {1, 2, 3, 4, 5, 6}, .name = "Buds"};

static void start_with_bluetooth_standby(bool enabled)
{
    start_app_with_library();
    Settings chosen = landscape_settings();
    chosen.standby_enabled = true;
    chosen.screen_timeout = SCREEN_TIMEOUT_OPTION_COUNT - 1;
    chosen.auto_off = 0;
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&chosen, bytes);
    CHECK(hal_internal_file_write(SETTINGS_STORE_PATH, bytes, sizeof bytes));
    BluetoothSaved saved = {.enabled = enabled, .count = 1};
    saved.devices[0] = STANDBY_BUDS;
    bluetooth_store_save(&saved);
    restart_app();
    wait_ms(SPLASH_MS + SPLASH_FADE_MS);
    CHECK_EQUAL(enabled, fake_hal_bluetooth_powered());
}

static void a_long_standby_restarts_the_radio_idle_budget_at_wake(void)
{
    for (int usb = 0; usb < 2; usb++) {
        start_with_bluetooth_standby(true);
        fake_hal_bluetooth()->state = HAL_BLUETOOTH_READY;
        step();
        tap(KEY_POWER);
        CHECK(app_standby()->active);
        CHECK_EQUAL(24, hal_system_clock_mhz());
        wait_ms(BLUETOOTH_LINK_IDLE_OFF_MS + 1000);
        CHECK(!fake_hal_bluetooth_powered());
        if (usb) {
            app_resume_after_usb();
            step();
        } else {
            tap(KEY_POWER);
        }
        CHECK(!app_standby()->active);
        CHECK(fake_hal_bluetooth_powered());
        CHECK(hal_system_clock_mhz() > 24);
        int attempts = fake_hal_bluetooth_connect_count();
        fake_hal_bluetooth()->state = HAL_BLUETOOTH_READY;
        step();
        CHECK_EQUAL(attempts + 1, fake_hal_bluetooth_connect_count());
        wait_ms(BLUETOOTH_LINK_IDLE_OFF_MS - 1);
        CHECK(fake_hal_bluetooth_powered());
        wait_ms(1);
        CHECK(!fake_hal_bluetooth_powered());
    }
}

static void standby_does_not_announce_a_lost_link_or_resume_audio(void)
{
    start_with_bluetooth_standby(true);
    fake_hal_audio_set_jack(HAL_AUDIO_JACK_NONE);
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_CONNECTED;
    fake_hal_bluetooth()->connected = STANDBY_BUDS;
    step();
    play_first_album_track();
    CHECK(fake_hal_bluetooth()->streaming);
    tap(KEY_POWER);
    CHECK(!fake_hal_bluetooth_powered());
    wait_ms(BLUETOOTH_LINK_IDLE_OFF_MS + 1000);
    tap(KEY_POWER);
    CHECK(!toast_is("Disconnected from Buds"));
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    CHECK(fake_hal_bluetooth_powered());
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_CONNECTED;
    fake_hal_bluetooth()->connected = STANDBY_BUDS;
    step();
    CHECK(toast_is("Connected to Buds"));
    CHECK(!fake_hal_bluetooth()->streaming);
    wait_ms(BLUETOOTH_LINK_IDLE_OFF_MS);
    CHECK(fake_hal_bluetooth_powered());
}

static void standby_keeps_a_disabled_or_dozing_radio_asleep(void)
{
    for (int enabled = 0; enabled < 2; enabled++) {
        start_with_bluetooth_standby(enabled != 0);
        wait_ms(BLUETOOTH_LINK_IDLE_OFF_MS);
        CHECK(!fake_hal_bluetooth_powered());
        tap(KEY_POWER);
        CHECK(app_standby()->active);
        tap(KEY_POWER);
        CHECK(!app_standby()->active);
        CHECK(!fake_hal_bluetooth_powered());
    }
}

static void standby_during_a_pairing_restart_wakes_the_link(void)
{
    start_with_bluetooth_standby(true);
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_READY;
    step();
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    open_setting(SETTINGS_GROUP_CONNECTIONS * SETTINGS_GROUP_ROWS + SETTINGS_BLUETOOTH_ITEM -
                 SETTINGS_CONNECTIONS_FIRST);
    CHECK(title_is("Bluetooth"));
    move_down(2);
    tap(KEY_PLAY);
    step();
    CHECK_EQUAL(HAL_BLUETOOTH_OFF, fake_hal_bluetooth()->state);
    tap(KEY_POWER);
    CHECK(app_standby()->active);
    wait_ms(BLUETOOTH_LINK_RESTART_MS + 1000);
    CHECK(!fake_hal_bluetooth_powered());
    tap(KEY_POWER);
    CHECK(!app_standby()->active);
    CHECK(fake_hal_bluetooth_powered());
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_READY;
    step();
    CHECK_EQUAL(2, fake_hal_bluetooth_connect_count());
}

static void standby_does_not_restart_an_unresponsive_radio(void)
{
    start_with_bluetooth_standby(true);
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_NO_REPLY;
    tap(KEY_POWER);
    CHECK(app_standby()->active);
    tap(KEY_POWER);
    CHECK(!app_standby()->active);
    CHECK(!fake_hal_bluetooth_powered());
}

static void a_dac_session_cancels_the_pending_standby_radio_wake(void)
{
    start_with_bluetooth_standby(true);
    tap(KEY_POWER);
    CHECK(app_standby()->active);
    app_bluetooth_off();
    app_resume_after_usb();
    step();
    CHECK(!app_standby()->active);
    CHECK(!fake_hal_bluetooth_powered());
    wait_ms(BLUETOOTH_LINK_IDLE_OFF_MS);
    CHECK(!fake_hal_bluetooth_powered());
}

static void standby_keeps_the_queue_and_position_until_power_wakes(void)
{
    start_app_with_library();
    Settings chosen = landscape_settings();
    chosen.standby_enabled = true;
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&chosen, bytes);
    CHECK(hal_internal_file_write(SETTINGS_STORE_PATH, bytes, sizeof bytes));
    restart_app();
    play_first_album_track();
    fake_hal_audio_set_position(PLAYING_POSITION_MS);
    step();
    uint32_t position = app_player_status().position_ms;
    int releases = fake_hal_audio_release_count();
    wait_ms(DEFAULT_TIMEOUT_MS);
    CHECK(!fake_hal_display_on());
    CHECK_EQUAL(200, hal_system_clock_mhz());
    tap(KEY_POWER);
    CHECK(!app_standby()->active);
    CHECK(fake_hal_display_on());
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK_EQUAL(releases, fake_hal_audio_release_count());
    wait_ms(300);
    tap(KEY_POWER);
    CHECK(app_standby()->active);
    CHECK(!fake_hal_display_on());
    CHECK(!fake_hal_bluetooth_powered());
    CHECK(fake_hal_audio_release_count() > releases);
    CHECK_EQUAL(24, hal_system_clock_mhz());
    CHECK_EQUAL(position, app_player_status().position_ms);
    tap(KEY_PLAY);
    hold(KEY_BACK);
    CHECK(app_standby()->active);
    CHECK(!fake_hal_display_on());
    tap(KEY_POWER);
    CHECK(!app_standby()->active);
    CHECK(fake_hal_display_on());
    CHECK_EQUAL(position, app_player_status().position_ms);
    CHECK_EQUAL(1, app_standby()->entries);
    CHECK_EQUAL(1, app_standby()->wakes);
    CHECK_EQUAL(0, fake_hal_power_off_count());
}

static void end_the_sleep_at_the_end_of_the_track(void)
{
    hold_back();
    open_setting(SETTINGS_SLEEP_INDEX);
    move_down(7);
    tap(KEY_PLAY);
    CHECK(fake_hal_audio_queued_path() == NULL);
}

static void songs_follow_each_other_again_after_an_end_of_track_sleep_on_usb_power(void)
{
    start_app_with_library();
    fake_hal_set_battery(ON_USB);
    play_first_album_track();
    end_the_sleep_at_the_end_of_the_track();
    fake_hal_audio_finish_track();
    step();
    wait_ms(GOODBYE_MS);
    CHECK(app_charging());
    hold_power();
    CHECK(!app_charging());
    wait_ms(SPLASH_MS);
    hold_back();
    move_up(HOME_SETTINGS_INDEX + 2);
    play_first_album_track();
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK(fake_hal_audio_queued_path() != NULL);
}

static void songs_follow_each_other_again_when_standby_ends_an_end_of_track_sleep(void)
{
    start_app_with_library();
    SettingsStore store;
    settings_store_load(&store);
    store.settings.standby_enabled = true;
    CHECK(settings_store_save(&store));
    restart_app();
    play_first_album_track();
    end_the_sleep_at_the_end_of_the_track();
    tap(KEY_POWER);
    CHECK(app_standby()->active);
    tap(KEY_POWER);
    CHECK(!app_standby()->active);
    headset(HAL_HEADSET_TOGGLE_PAUSE);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK(fake_hal_audio_queued_path() != NULL);
}

static void standby_restores_a_quick_settings_brightness_preview(void)
{
    start_app_with_library();
    Settings chosen = landscape_settings();
    chosen.standby_enabled = true;
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&chosen, bytes);
    CHECK(hal_internal_file_write(SETTINGS_STORE_PATH, bytes, sizeof bytes));
    restart_app();
    wait_ms(SPLASH_MS);
    play_first_album_track();
    tap(KEY_MENU);
    move_down(5);
    tap(KEY_PLAY);
    CHECK(title_is("Brightness"));
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(chosen.brightness + 1, fake_hal_display_brightness());
    tap(KEY_POWER);
    CHECK(app_standby()->active);
    CHECK_EQUAL(chosen.brightness, fake_hal_display_brightness());
    tap(KEY_POWER);
    CHECK(!app_standby()->active);
    CHECK_EQUAL(chosen.brightness, fake_hal_display_brightness());
}

static void standby_deadline_really_powers_off_instead_of_reentering(void)
{
    start_app_with_library();
    Settings chosen = landscape_settings();
    chosen.standby_enabled = true;
    chosen.standby_power_off_option = 0;
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&chosen, bytes);
    CHECK(hal_internal_file_write(SETTINGS_STORE_PATH, bytes, sizeof bytes));
    restart_app();
    step();
    tap(KEY_POWER);
    CHECK(app_standby()->active);
    now_ms += 1800000;
    step();
    CHECK_EQUAL(1, fake_hal_power_off_count());
    CHECK_EQUAL(1, app_standby()->entries);
}

static void standby_low_battery_really_powers_off(void)
{
    start_app_with_library();
    Settings chosen = landscape_settings();
    chosen.standby_enabled = true;
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&chosen, bytes);
    CHECK(hal_internal_file_write(SETTINGS_STORE_PATH, bytes, sizeof bytes));
    restart_app();
    step();
    tap(KEY_POWER);
    CHECK(app_standby()->active);
    fake_hal_set_battery((HalBattery){.known = true, .millivolts = 3400});
    wait_ms(300);
    wait_ms(2200);
    CHECK_EQUAL(1, fake_hal_power_off_count());
}

static Color header_capture[HAL_DISPLAY_LONG_SIDE * HAL_DISPLAY_SHORT_SIDE];

static void capture_panel(const char *name, int variant)
{
    bool portrait = orientation_is_portrait((Orientation)fake_hal_display_rotation());
    int width = portrait ? HAL_DISPLAY_SHORT_SIDE : HAL_DISPLAY_LONG_SIDE;
    int height = portrait ? HAL_DISPLAY_LONG_SIDE : HAL_DISPLAY_SHORT_SIDE;
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            header_capture[y * width + x] = fake_hal_pixel(x, y);
        }
    }
    Canvas canvas = canvas_make(header_capture, (Rect){0, 0, width, height});
    screen_snapshot_write(&canvas, name, variant);
}

static void start_portrait_home(bool compact, bool usb)
{
    start_app_with_library();
    SettingsStore store;
    settings_store_load(&store);
    store.settings.orientation = ORIENTATION_PORTRAIT;
    store.settings.status_bar_compact = compact;
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&store.settings, bytes);
    CHECK(hal_internal_file_write(SETTINGS_STORE_PATH, bytes, sizeof bytes));
    if (usb) {
        fake_hal_set_battery(ON_USB);
    }
    app_start();
    wait_ms(3000);
}

static void put_home_in_play_state(int state)
{
    if (state > 0) {
        play_first_album_track();
        wait_ms(500);
        if (state == 2) {
            tap(KEY_PLAY);
        }
        hold_back();
        wait_ms(1000);
    }
}

static void portrait_home_headers_in_every_play_and_power_state(void)
{
    for (int compact = 0; compact < 2; compact++) {
        for (int usb = 0; usb < 2; usb++) {
            for (int state = 0; state < 3; state++) {
                start_portrait_home(compact != 0, usb != 0);
                put_home_in_play_state(state);
                CHECK(title_is("Home"));
                capture_panel("home-header", compact * 100 + usb * 10 + state);
            }
        }
    }
}

#if BOARD_INPUT_HAS_WHEEL
static void spin_wheel(int8_t detents, uint16_t dt_ms)
{
    fake_hal_queue_wheel(detents, dt_ms, now_ms);
    now_ms += 20;
    step();
}

static void chord_wheel(Key held_key, int8_t detents, uint16_t dt_ms)
{
    fake_hal_queue_transition(held_key, true, now_ms);
    now_ms += 40;
    step();
    fake_hal_queue_wheel(detents, dt_ms, now_ms);
    now_ms += 20;
    step();
    fake_hal_queue_transition(held_key, false, now_ms);
    now_ms += 40;
    step();
}

static uint32_t logo_pixels(void)
{
    const ThemeMetrics *metrics = &expected_theme()->metrics;
    uint32_t hash = 1;
    for (int y = 0; y < metrics->header_height; ++y) {
        for (int x = 0; x < metrics->status_icon_size; ++x) {
            hash = hash * 31 + fake_hal_pixel(x + metrics->padding, y);
        }
    }
    return hash;
}

static void wheel_indicator_tracks_turns_expires_and_respects_settings(void)
{
    start_app_with_library();
    wait_ms(900);
    uint32_t logo = logo_pixels();
    spin_wheel(1, 150);
    uint32_t clockwise = logo_pixels();
    CHECK(clockwise != logo);
    wait_ms(450);
    spin_wheel(-1, 150);
    uint32_t reverse = logo_pixels();
    CHECK(reverse != logo && reverse != clockwise);
    wait_ms(400);
    CHECK_EQUAL(reverse, logo_pixels());
    wait_ms(300);
    CHECK_EQUAL(logo, logo_pixels());
    SettingsStore saved;
    settings_store_load(&saved);
    saved.settings.hide_wheel_feedback = true;
    CHECK(settings_store_save(&saved));
    app_reset_for_test();
    restart_app();
    wait_ms(900);
    spin_wheel(1, 150);
    CHECK_EQUAL(logo, logo_pixels());
}

static void wheel_is_ignored_while_the_screen_is_off_or_locked(void)
{
    start_app_with_library();
    play_first_album_track();
    CHECK(title_is("Now Playing"));
    uint8_t volume = fake_hal_audio_volume();
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    spin_wheel(4, 30);
    CHECK(!fake_hal_display_on());
    CHECK(!hal_input_waiting());
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    tap(KEY_POWER);
    CHECK(fake_hal_display_on());
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    hold_play_and_power();
    spin_wheel(3, 120);
    CHECK(!hal_input_waiting());
    CHECK_EQUAL(volume, fake_hal_audio_volume());
}

static void wheel_chords_control_back_quick_settings_seek_home_and_drain(void)
{
    start_app_with_library();
    play_first_album_track();
    CHECK(title_is("Now Playing"));
    uint8_t volume = fake_hal_audio_volume();
    fake_hal_audio_set_position(PLAYING_POSITION_MS / 2);
    step();
    chord_wheel(KEY_POWER, 1, 150);
    CHECK(fake_hal_display_on());
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(PLAYING_POSITION_MS / 2 + NOW_PLAYING_SEEK_TAP_MS, fake_hal_audio_last_seek());
    chord_wheel(KEY_VOLUME_DOWN, 1, 150);
    CHECK(title_is("Quick Settings"));
    CHECK_EQUAL(HAL_AUDIO_PLAYING, fake_hal_audio_state());
    chord_wheel(KEY_VOLUME_DOWN, -1, 150);
    CHECK(title_is("Now Playing"));
    fake_hal_queue_transition(KEY_VOLUME_DOWN, true, now_ms);
    now_ms += 40;
    step();
    fake_hal_queue_wheel(-1, 150, now_ms);
    fake_hal_queue_wheel(5, 30, now_ms + 5);
    now_ms += 20;
    step();
    fake_hal_queue_transition(KEY_VOLUME_DOWN, false, now_ms);
    now_ms += 40;
    step();
    CHECK(!title_is("Now Playing"));
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    chord_wheel(KEY_VOLUME_DOWN, 1, 150);
    CHECK(title_is("View options"));
    chord_wheel(KEY_VOLUME_DOWN, -1, 150);
    CHECK(!title_is("Now Playing"));
    chord_wheel(KEY_POWER, -1, 150);
    CHECK(fake_hal_display_on());
    CHECK(title_is("Home"));
}

static void release_with_wheel(Key held_key, int8_t detents)
{
    fake_hal_queue_transition(held_key, true, now_ms);
    now_ms += 40;
    step();
    if (detents != 0) {
        fake_hal_queue_wheel(detents, 150, now_ms);
    }
    fake_hal_queue_transition(held_key, false, now_ms + 5);
    now_ms += 40;
    step();
}

static void a_modifier_released_in_the_same_pass_as_a_detent_still_chords(void)
{
    start_app_with_library();
    play_first_album_track();
    CHECK(title_is("Now Playing"));
    uint8_t volume = fake_hal_audio_volume();
    fake_hal_audio_set_position(PLAYING_POSITION_MS / 2);
    step();
    release_with_wheel(KEY_POWER, 1);
    wait_ms(100);
    CHECK(fake_hal_display_on());
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(PLAYING_POSITION_MS / 2 + NOW_PLAYING_SEEK_TAP_MS, fake_hal_audio_last_seek());
    release_with_wheel(KEY_VOLUME_DOWN, 1);
    wait_ms(100);
    CHECK(title_is("Quick Settings"));
    CHECK_EQUAL(HAL_AUDIO_PLAYING, fake_hal_audio_state());
    release_with_wheel(KEY_VOLUME_DOWN, -1);
    wait_ms(100);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(HAL_AUDIO_PLAYING, fake_hal_audio_state());
    CHECK_EQUAL(volume, fake_hal_audio_volume());
}

static void a_detent_while_locked_leaves_a_power_tap_alone(void)
{
    bool lit[2];
    for (int turned = 0; turned < 2; turned++) {
        start_app_with_library();
        play_first_album_track();
        hold_play_and_power();
        wait_ms(500);
        CHECK(fake_hal_display_on());
        release_with_wheel(KEY_POWER, (int8_t)turned);
        wait_ms(100);
        lit[turned] = fake_hal_display_on();
    }
    CHECK_EQUAL(lit[0], lit[1]);
}

static void power_and_wheel_in_menus_go_home_whatever_hold_back_opens(void)
{
    start_app_with_library();
    Settings chosen = landscape_settings();
    chosen.hold_back_opens_start = true;
    chosen.start_screen = START_ALBUMS;
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&chosen, bytes);
    CHECK(hal_internal_file_write(SETTINGS_STORE_PATH, bytes, sizeof bytes));
    for (int8_t direction = -1; direction <= 1; direction += 2) {
        restart_app();
        wait_ms(1000);
        if (title_is("Home")) {
            open_music_entry(MUSIC_ALBUMS);
        }
        CHECK(title_is("Albums"));
        tap(KEY_PLAY);
        CHECK(!title_is("Albums"));
        chord_wheel(KEY_POWER, direction, 150);
        wait_ms(500);
        CHECK(fake_hal_display_on());
        CHECK(title_is("Home"));
    }
}

static void the_wheel_lights_the_charge_screen_and_side_cw_opens_usb_mode(void)
{
    start_charging_on_usb();
    spin_wheel(1, 150);
    CHECK(fake_hal_display_on());
    CHECK(app_charging());
    CHECK(!hal_input_waiting());
    chord_wheel(KEY_VOLUME_DOWN, 1, 150);
    CHECK(!app_charging());
    CHECK(title_is("USB mode"));
    CHECK(!hal_input_waiting());
    wait_ms(200);
    CHECK(title_is("USB mode"));
}

static void check_side_gestures_in_menu(const char *title)
{
    CHECK(title_is(title));
    uint8_t volume = fake_hal_audio_volume();
    press_key(KEY_VOLUME_UP);
    release_key(KEY_VOLUME_UP);
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
    press_key(KEY_VOLUME_DOWN);
    release_key(KEY_VOLUME_DOWN);
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    wait_ms(500);
    press_key(KEY_VOLUME_DOWN);
    keep_holding(900);
    release_key(KEY_VOLUME_DOWN);
    CHECK(fake_hal_audio_volume() + 2 < volume);
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    volume = fake_hal_audio_volume();
    wait_ms(500);
    press_key(KEY_VOLUME_UP);
    release_key(KEY_VOLUME_UP);
    press_key(KEY_VOLUME_UP);
    keep_holding(400);
    release_key(KEY_VOLUME_UP);
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    wait_ms(500);
    press_key(KEY_VOLUME_DOWN);
    release_key(KEY_VOLUME_DOWN);
    press_key(KEY_VOLUME_DOWN);
    keep_holding(400);
    release_key(KEY_VOLUME_DOWN);
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    wait_ms(500);
    int seeks = fake_hal_audio_seek_count();
    press_key(KEY_VOLUME_UP);
    release_key(KEY_VOLUME_UP);
    press_key(KEY_VOLUME_UP);
    keep_holding(1100);
    release_key(KEY_VOLUME_UP);
    CHECK(fake_hal_audio_seek_count() > seeks);
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    CHECK(title_is(title));
}

static void side_gestures_work_in_quick_settings_and_home_without_moving_the_selection(void)
{
    start_app_with_library();
    play_first_album_track();
    use_default_volume_holds();
    chord_wheel(KEY_VOLUME_DOWN, 1, 150);
    check_side_gestures_in_menu("Quick Settings");
    tap(KEY_PLAY);
    CHECK(title_is("Up Next"));
    hold_back();
    move_down(HOME_UP_NEXT_INDEX);
    CHECK_EQUAL(HOME_UP_NEXT_INDEX, app_screens.home.list.selected);
    check_side_gestures_in_menu("Home");
    CHECK_EQUAL(HOME_UP_NEXT_INDEX, app_screens.home.list.selected);
    tap(KEY_PLAY);
    CHECK(title_is("Up Next"));
}

static void menus_respect_custom_side_actions_and_leave_the_wheel_for_navigation(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    app_settings.settings.button_actions[PLAYBACK_VOLUME_UP_TAP] = BUTTON_ACTION_PLAY_PAUSE;
    app_settings.settings.button_actions[PLAYBACK_VOLUME_UP_HOLD] = BUTTON_ACTION_VOLUME_UP;
    app_use_screen_key_behaviors();
    uint8_t volume = fake_hal_audio_volume();
    press_key(KEY_VOLUME_UP);
    release_key(KEY_VOLUME_UP);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    press_key(KEY_VOLUME_UP);
    keep_holding(1100);
    release_key(KEY_VOLUME_UP);
    CHECK(fake_hal_audio_volume() > volume + 2);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    CHECK(title_is("Home"));
    spin_wheel(1, 150);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
}

static void charging_and_its_usb_chooser_ignore_mapped_side_actions(void)
{
    start_charging_on_usb();
    app_settings.settings.button_actions[PLAYBACK_VOLUME_UP_TAP] = BUTTON_ACTION_VOLUME_UP;
    app_settings.settings.button_actions[PLAYBACK_VOLUME_DOWN_HOLD] = BUTTON_ACTION_HOME;
    uint8_t volume = app_player.wired_steps;
    press_key(KEY_VOLUME_UP);
    release_key(KEY_VOLUME_UP);
    CHECK(app_charging());
    CHECK(fake_hal_display_on());
    CHECK_EQUAL(volume, app_player.wired_steps);
    chord_wheel(KEY_VOLUME_DOWN, 1, 150);
    CHECK(title_is("USB mode"));
    press_key(KEY_VOLUME_UP);
    release_key(KEY_VOLUME_UP);
    hold_for(KEY_VOLUME_DOWN, 900);
    CHECK_EQUAL(volume, app_player.wired_steps);
    CHECK(title_is("USB mode"));
}

static void a_side_hold_on_the_charge_screen_never_skips(void)
{
    start_app_with_library();
    play_first_album_track();
    app_settings.settings.button_actions[PLAYBACK_VOLUME_UP_HOLD] = BUTTON_ACTION_DEFAULT;
    app_settings.settings.button_actions[PLAYBACK_VOLUME_DOWN_HOLD] = BUTTON_ACTION_DEFAULT;
    uint16_t track = app_player_status().track;
    uint8_t volume = fake_hal_audio_volume();
    fake_hal_set_battery(ON_USB);
    app_power_state.charging = true;
    app_use_screen_key_behaviors();
    CHECK_EQUAL(0, app_input_state.keys.config.long_press_ms[KEY_VOLUME_UP]);
    CHECK_EQUAL(0, app_input_state.keys.config.long_press_ms[KEY_VOLUME_DOWN]);
    press_key(KEY_VOLUME_UP);
    release_key(KEY_VOLUME_UP);
    press_key(KEY_VOLUME_UP);
    keep_holding(400);
    release_key(KEY_VOLUME_UP);
    CHECK_EQUAL(track, app_player_status().track);
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    app_power_state.charging = false;
    app_power_state.display_on = true;
    app_use_screen_key_behaviors();
    CHECK_EQUAL(0, app_input_state.keys.config.long_press_ms[KEY_VOLUME_UP]);
    CHECK(app_input_state.keys.config.long_press_ms[KEY_VOLUME_DOWN] != 0);
}

static void neo_now_playing_always_shows_repeat_in_the_status_bar(void)
{
    start_app_with_library();
    CHECK((app_settings.settings.status_items & SETTINGS_STATUS_REPEAT) == 0);
    play_first_album_track();
    CHECK(title_is("Now Playing"));
    app_player.repeat = REPEAT_ALL;
    wait_ms(40);
    CHECK_EQUAL(REPEAT_ALL, app_render_state.status_bar.repeat);
    app_player.repeat = REPEAT_ONE;
    wait_ms(40);
    CHECK_EQUAL(REPEAT_ONE, app_render_state.status_bar.repeat);
    hold_back();
    CHECK(title_is("Home"));
    wait_ms(40);
    CHECK_EQUAL(REPEAT_OFF, app_render_state.status_bar.repeat);
}

static void volume_down_tap_immediately_followed_by_wheel_chord_still_navigates(void)
{
    start_app_with_library();
    play_first_album_track();
    uint16_t track = app_player_status().track;
    uint8_t volume = fake_hal_audio_volume();
    press_key(KEY_VOLUME_DOWN);
    release_key(KEY_VOLUME_DOWN);
    CHECK_EQUAL(volume - 1, fake_hal_audio_volume());
    press_key(KEY_VOLUME_DOWN);
    spin_wheel(1, 150);
    keep_holding(350);
    release_key(KEY_VOLUME_DOWN);
    CHECK(title_is("Quick Settings"));
    CHECK_EQUAL(track, app_player_status().track);
    CHECK_EQUAL(volume - 1, fake_hal_audio_volume());
}

static void a_power_tap_after_a_power_chord_in_the_same_pass_still_taps(void)
{
    start_app_with_library();
    play_first_album_track();
    CHECK(title_is("Now Playing"));
    fake_hal_audio_set_position(PLAYING_POSITION_MS / 2);
    step();
    fake_hal_queue_transition(KEY_POWER, true, now_ms);
    now_ms += 40;
    step();
    fake_hal_queue_wheel(1, 150, now_ms);
    fake_hal_queue_transition(KEY_POWER, false, now_ms + 5);
    fake_hal_queue_transition(KEY_POWER, true, now_ms + 10);
    fake_hal_queue_transition(KEY_POWER, false, now_ms + 20);
    now_ms += 40;
    step();
    wait_ms(300);
    CHECK_EQUAL(PLAYING_POSITION_MS / 2 + NOW_PLAYING_SEEK_TAP_MS, fake_hal_audio_last_seek());
    CHECK(!fake_hal_display_on());
}

static void a_detent_during_a_released_play_and_power_combo_does_nothing(void)
{
    start_app_with_library();
    play_first_album_track();
    CHECK(title_is("Now Playing"));
    uint8_t volume = fake_hal_audio_volume();
    fake_hal_queue_transition(KEY_PLAY, true, now_ms);
    fake_hal_queue_transition(KEY_POWER, true, now_ms + 5);
    fake_hal_queue_wheel(1, 150, now_ms + 10);
    fake_hal_queue_transition(KEY_PLAY, false, now_ms + 15);
    fake_hal_queue_transition(KEY_POWER, false, now_ms + 20);
    now_ms += 40;
    step();
    wait_ms(100);
    CHECK(fake_hal_display_on());
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(volume, fake_hal_audio_volume());
    CHECK_EQUAL(HAL_AUDIO_PLAYING, fake_hal_audio_state());
}

static void a_detent_before_a_center_tap_in_the_same_pass_opens_the_new_row(void)
{
    start_app_with_library();
    CHECK(title_is("Home"));
    tap(KEY_PLAY);
    CHECK(title_is("Music"));
    fake_hal_queue_wheel(1, 150, now_ms);
    fake_hal_queue_transition(KEY_PLAY, true, now_ms + 5);
    fake_hal_queue_transition(KEY_PLAY, false, now_ms + 15);
    fake_hal_queue_wheel(1, 150, now_ms + 20);
    now_ms += 40;
    step();
    wait_ms(400);
    CHECK(title_is("Albums"));
    CHECK(selected_at(expected_theme()->metrics.header_height +
                      expected_theme()->metrics.row_height / 2));
}

static void a_burst_of_more_than_eight_wheel_detents_is_deferred_not_dropped(void)
{
    start_app_with_library();
    play_first_album_track();
    CHECK(title_is("Now Playing"));
    uint8_t start_volume = fake_hal_audio_volume();
    for (int index = 0; index < 10; index++) {
        fake_hal_queue_wheel(1, 150, now_ms + (uint32_t)index);
    }
    now_ms += 40;
    step();
    CHECK(hal_input_waiting());
    CHECK_EQUAL(start_volume + 5, fake_hal_audio_volume());
    now_ms += 40;
    step();
    CHECK(!hal_input_waiting());
    CHECK_EQUAL(start_volume + 10, fake_hal_audio_volume());
}

static void a_wheel_burst_after_a_center_tap_does_not_leak_across_a_screen_change(void)
{
    start_app_with_library();
    CHECK(title_is("Home"));
    fake_hal_queue_transition(KEY_PLAY, true, now_ms);
    fake_hal_queue_transition(KEY_PLAY, false, now_ms + 10);
    for (int index = 0; index < 8; index++) {
        fake_hal_queue_wheel(1, 150, now_ms + 20 + (uint32_t)index);
    }
    now_ms += 40;
    step();
    CHECK(title_is("Music"));
    CHECK(!hal_input_waiting());
    now_ms += 40;
    step();
    CHECK(title_is("Music"));
    tap(KEY_PLAY);
    CHECK(title_is("Cover Flow"));
}

static void wheel_backpressure_does_not_turn_a_mapped_side_button_tap_into_a_hold(void)
{
    start_app_with_library();
    Settings chosen = plain_buttons(landscape_settings());
    chosen.button_actions[PLAYBACK_VOLUME_UP_TAP] = BUTTON_ACTION_PLAY_PAUSE;
    chosen.button_actions[PLAYBACK_VOLUME_UP_HOLD] = BUTTON_ACTION_NEXT;
    uint8_t button_bytes[SETTINGS_BUTTONS_FILE_SIZE];
    settings_buttons_encode_preserving(&chosen, NULL, button_bytes);
    CHECK(hal_internal_file_write(SETTINGS_BUTTONS_PATH, button_bytes, sizeof button_bytes));
    restart_app();
    play_first_album_track();
    CHECK(title_is("Now Playing"));
    uint32_t track = app_player_status().track;
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    uint32_t pressed_at = now_ms;
    fake_hal_queue_transition(KEY_VOLUME_UP, true, pressed_at);
    now_ms = pressed_at + 10;
    step();
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    for (int index = 0; index < 5; index++) {
        fake_hal_queue_wheel(1, 150, pressed_at + 300 + (uint32_t)index);
    }
    fake_hal_queue_transition(KEY_VOLUME_UP, false, pressed_at + 399);
    now_ms = pressed_at + 401;
    step();
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK_EQUAL(track, app_player_status().track);
    now_ms = pressed_at + 410;
    step();
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    CHECK_EQUAL(track, app_player_status().track);
}

static void a_detent_after_a_power_screen_off_tap_in_the_same_pass_does_not_change_volume(void)
{
    start_app_with_library();
    play_first_album_track();
    CHECK(title_is("Now Playing"));
    uint8_t volume = fake_hal_audio_volume();
    fake_hal_queue_transition(KEY_POWER, true, now_ms);
    fake_hal_queue_transition(KEY_POWER, false, now_ms + 10);
    fake_hal_queue_wheel(1, 150, now_ms + 15);
    now_ms += 40;
    step();
    wait_ms(300);
    CHECK(!fake_hal_display_on());
    CHECK_EQUAL(volume, fake_hal_audio_volume());
}

static void a_detent_during_a_charging_power_hold_still_leaves_charging(void)
{
    start_charging_on_usb();
    fake_hal_queue_transition(KEY_POWER, true, now_ms);
    now_ms += 40;
    step();
    spin_wheel(1, 150);
    CHECK(fake_hal_display_on());
    CHECK(app_charging());
    now_ms += 2000;
    step();
    fake_hal_queue_transition(KEY_POWER, false, now_ms);
    now_ms += 10;
    step();
    wait_ms(SPLASH_MS);
    wait_ms(GOODBYE_MS);
    CHECK(!app_charging());
}

enum {
    SPIN_CLICKS = 3
};

typedef struct SongSpin {
    uint16_t dt_ms;
    bool slow_wheel;
    int rows;
} SongSpin;

static bool spin_plays_row(SongSpin spin)
{
    static char paths[2][128];
    for (int run = 0; run < 2; run++) {
        start_app_with_library();
        SettingsStore saved;
        settings_store_load(&saved);
        saved.settings.text_size = TEXT_SIZE_LARGE;
        saved.settings.slow_wheel = spin.slow_wheel;
        CHECK(settings_store_save(&saved));
        app_reset_for_test();
        restart_app();
        open_music_entry(MUSIC_ALL_SONGS);
        if (run == 0) {
            app_input_state.wheel_turn = (WheelTurn){.direction = 1, .run = WHEEL_RAMP_START};
            spin_wheel(SPIN_CLICKS, spin.dt_ms);
        } else {
            move_down(spin.rows);
        }
        tap(KEY_PLAY);
        snprintf(paths[run], sizeof paths[run], "%s", fake_hal_audio_playing_path());
    }
    return strcmp(paths[0], paths[1]) == 0;
}

static void a_sustained_fast_spin_moves_further_than_the_same_slow_clicks(void)
{
    CHECK(spin_plays_row((SongSpin){150, false, SPIN_CLICKS}));
    CHECK(spin_plays_row((SongSpin){30, false, 2 * SPIN_CLICKS}));
    CHECK(!spin_plays_row((SongSpin){30, false, SPIN_CLICKS}));
}

static void disabling_wheel_acceleration_keeps_each_fast_detent_as_one_row_after_restart(void)
{
    CHECK(spin_plays_row((SongSpin){30, true, SPIN_CLICKS}));
}

static void a_turn_while_holding_center_preserves_track_actions(void)
{
    start_app_with_library();
    open_first_album();
    CHECK(title_is("Back In Black"));
    fake_hal_queue_transition(KEY_PLAY, true, now_ms);
    now_ms += 700;
    step();
    CHECK(title_is("Back In Black"));
    spin_wheel(-1, 150);
    fake_hal_queue_transition(KEY_PLAY, false, now_ms);
    now_ms += 40;
    step();
    CHECK(title_is("Hells Bells"));
}

static void a_side_shortcut_only_acts_once_until_release(void)
{
    start_app_with_library();
    open_first_album();
    CHECK(title_is("Back In Black"));
    fake_hal_queue_transition(KEY_VOLUME_DOWN, true, now_ms);
    wait_ms(350);
    spin_wheel(-1, 150);
    wait_ms(350);
    CHECK(title_is("Albums"));
    spin_wheel(1, 150);
    spin_wheel(-1, 150);
    fake_hal_queue_transition(KEY_VOLUME_DOWN, false, now_ms);
    wait_ms(400);
    CHECK(title_is("Albums"));
    tap(KEY_PLAY);
    CHECK(title_is("Back In Black"));
}

static bool back_named_and_reached(bool *reached)
{
    app_reset_for_test();
    restart_app();
    wait_ms(800);
    tap(KEY_PLAY);
    text_spy_reset();
    settle();
    CHECK(title_is("Music"));
    CHECK(text_shown("Music"));
    bool named = text_shown("Back");
    turn(-1);
    settle();
    *reached = app_theme()->back_selected;
    tap(KEY_PLAY);
    *reached = *reached && title_is("Home");
    return named;
}

static void hiding_the_back_hint_keeps_the_back_item(void)
{
    start_app_with_library();
    SettingsStore saved;
    settings_store_load(&saved);
    bool reached = false;
    CHECK(back_named_and_reached(&reached));
    CHECK(reached);
    saved.settings.hide_back_hint = true;
    CHECK(settings_store_save(&saved));
    CHECK(!back_named_and_reached(&reached));
    CHECK(reached);
    saved.settings.hide_back_hint = false;
    saved.settings.button_hints = false;
    CHECK(settings_store_save(&saved));
    CHECK(!back_named_and_reached(&reached));
    CHECK(reached);
}

static void side_cw_opens_view_options_while_a_song_plays(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_BACK);
    CHECK(title_is("Back In Black"));
    chord_wheel(KEY_VOLUME_DOWN, 1, 150);
    CHECK(title_is("View options"));
}
#endif

static void lyrics_explains_missing_characters(void)
{
    open_synced_lyrics(1100);
    wait_ms(TOAST_DURATION_MS + 1);
    Color pixels[32 * 32] = {0};
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, 32, 32});
    text_draw(&canvas, (TextStyle){BOARD_THEME.fonts.body, 1, false}, (Point){0, 24}, "힣");
    step();
    CHECK(app_toast_text() != NULL && strstr(app_toast_text(), MUSIC_FONT_URL) != NULL);
}

static void missing_cjk_in_music_shows_one_font_hint_per_boot(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_ALL_SONGS);
    wait_ms(TOAST_DURATION_MS + 1);
    Color pixels[32 * 32] = {0};
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, 32, 32});
    TextStyle style = {BOARD_THEME.fonts.body, 1, false};
    text_draw(&canvas, style, (Point){0, 24}, "힣");
    CHECK(text_missing_cjk_seen());
    step();
    CHECK(app_toast_text() != NULL && strstr(app_toast_text(), MUSIC_FONT_URL) != NULL);
    wait_ms(TOAST_DURATION_MS + 1);
    text_draw(&canvas, style, (Point){0, 24}, "힣");
    step();
    CHECK(app_toast_text() == NULL);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(lyrics_explains_missing_characters),
        TEST_CASE(missing_cjk_in_music_shows_one_font_hint_per_boot),
        TEST_CASE(standby_low_battery_really_powers_off),
        TEST_CASE(standby_deadline_really_powers_off_instead_of_reentering),
        TEST_CASE(standby_keeps_the_queue_and_position_until_power_wakes),
        TEST_CASE(a_long_standby_restarts_the_radio_idle_budget_at_wake),
        TEST_CASE(standby_does_not_announce_a_lost_link_or_resume_audio),
        TEST_CASE(standby_keeps_a_disabled_or_dozing_radio_asleep),
        TEST_CASE(standby_during_a_pairing_restart_wakes_the_link),
        TEST_CASE(standby_does_not_restart_an_unresponsive_radio),
        TEST_CASE(a_dac_session_cancels_the_pending_standby_radio_wake),
        TEST_CASE(an_idle_lit_screen_lowers_the_clock_after_audio_releases),
        TEST_CASE(leaving_or_darkening_bluetooth_allows_idle_power_off),
        TEST_CASE(enabled_bluetooth_stays_visible_after_the_module_dozes),
        TEST_CASE(the_quick_bluetooth_row_opens_bluetooth_screen),
        TEST_CASE(a_profile_chosen_in_dac_mode_is_committed_after_the_session),
        TEST_CASE(dac_choices_made_during_usb_are_saved_with_the_settings),
        TEST_CASE(play_on_usb_power_can_be_saved_and_is_applied_again_after_restart),
        TEST_CASE(a_cable_with_play_on_usb_power_saved_says_which_mode_is_on),
        TEST_CASE(unplugging_ends_a_one_time_play_on_usb_power),
        TEST_CASE(a_notice_is_drawn_at_once_over_the_current_screen),
        TEST_CASE(a_notice_turns_the_display_on),
        TEST_CASE(animating_a_working_notice_updates_its_figure_and_clears_when_ended),
        TEST_CASE(waking_keeps_the_screen_on_for_a_full_timeout),
        TEST_CASE(a_step_writes_one_full_frame_and_presents_it),
        TEST_CASE(quick_settings_choices_and_equalizers_rest_without_redrawing),
        TEST_CASE(paused_now_playing_rests_until_its_content_changes),
        TEST_CASE(a_list_does_not_redraw_when_only_the_playback_second_changes),
        TEST_CASE(a_list_rests_without_redrawing_while_the_music_is_paused),
        TEST_CASE(audio_gets_a_turn_after_every_strip),
        TEST_CASE(bluetooth_gets_a_turn_after_every_strip),
        TEST_CASE(an_unchanged_frame_sends_no_pixels),
        TEST_CASE(moving_the_selection_sends_only_part_of_the_screen),
        TEST_CASE(restarting_the_app_sends_a_whole_frame_again),
        TEST_CASE(steps_closer_than_the_frame_interval_draw_once),
        TEST_CASE(a_screen_that_stopped_changing_rests_until_a_key_arrives),
        TEST_CASE(a_resting_screen_is_redrawn_soon_after_what_it_shows_changes),
        TEST_CASE(a_resting_screen_asks_for_slow_passes_and_input_brings_fast_ones_back),
        TEST_CASE(the_home_menu_is_the_root),
        TEST_CASE(selecting_music_opens_the_music_menu),
        TEST_CASE(back_returns_to_the_previous_screen),
        TEST_CASE(repeated_play_on_a_listening_leaf_keeps_one_back_to_its_menu),
        TEST_CASE(listening_records_count_cold_boots_and_survive_a_storage_restart),
        TEST_CASE(a_storage_session_mid_slide_ends_the_slide_before_the_restart_draws),
        TEST_CASE(exporting_without_plays_settles_at_once_and_keeps_one_back),
        TEST_CASE(leaving_export_plays_with_menu_or_a_long_back_removes_the_partial_file),
        TEST_CASE(background_covers_defer_during_export_and_manual_covers_discards_stage),
        TEST_CASE(background_covers_defer_during_mixtape_save_and_run_while_charging_on_listening),
        TEST_CASE(a_long_back_returns_home_from_deep_screens),
        TEST_CASE(the_frame_overlay_is_off_until_enabled_in_diagnostics),
        TEST_CASE(the_frame_overlay_splits_the_frame_time),
        TEST_CASE(the_frame_overlay_stays_inside_the_portrait_panel),
        TEST_CASE(the_frame_overlay_splits_the_drawing),
        TEST_CASE(the_frame_overlay_shows_the_audio_numbers),
        TEST_CASE(the_frame_overlay_shows_average_and_longest_block_times),
        TEST_CASE(the_frame_overlay_shows_zero_before_any_block),
        TEST_CASE(diagnostics_shows_the_firmware_version_from_the_hal),
        TEST_CASE(diagnostics_names_the_player_this_build_is_for),
        TEST_CASE(albums_open_from_the_library),
        TEST_CASE(a_cue_album_lists_its_cue_tracks_and_each_plays_its_own_part),
        TEST_CASE(a_cue_backed_file_in_folders_plays_the_album_from_its_first_cue_track),
        TEST_CASE(a_cue_sheet_in_folders_opens_its_songs_and_plays_from_the_chosen_one),
        TEST_CASE(album_rows_show_a_chevron_and_track_rows_do_not),
        TEST_CASE(an_artist_leads_to_their_albums),
        TEST_CASE(a_battery_change_on_a_marquee_step_redraws_the_whole_screen),
        TEST_CASE(a_second_tick_on_now_playing_keeps_the_marquee_stepping_on_time),
        TEST_CASE(a_scrolling_title_leaves_the_active_pace_after_a_request),
        TEST_CASE(a_title_too_long_for_its_room_scrolls_only_in_the_header_once_idle),
        TEST_CASE(a_title_that_fits_never_wakes_the_screen),
        TEST_CASE(a_screen_the_gate_leaves_is_replaced_by_a_whole_frame),
        TEST_CASE(a_feedback_badge_that_ends_during_marquee_steps_is_cleared),
        TEST_CASE(an_artist_strip_opens_their_album_with_only_their_songs),
        TEST_CASE(an_artist_with_one_album_opens_that_album),
        TEST_CASE(holding_play_on_an_artist_strip_plays_all_their_albums),
        TEST_CASE(an_artist_strip_starts_at_the_playing_album),
        TEST_CASE(back_returns_to_the_previous_list),
        TEST_CASE(folders_can_be_browsed_down_to_an_album),
        TEST_CASE(a_song_played_from_folders_leaves_room_for_every_list_over_now_playing),
        TEST_CASE(without_a_library_the_lists_explain_what_is_missing),
        TEST_CASE(dismissing_view_options_keeps_the_browse_list_and_selection),
        TEST_CASE(holding_an_artist_offers_whole_album_playback),
        TEST_CASE(playing_a_genre_keeps_the_sort_chosen_for_songs),
        TEST_CASE(view_options_on_a_folder_include_only_its_own_tree),
        TEST_CASE(repeated_lyrics_and_menu_shortcuts_reuse_now_playing_depth),
        TEST_CASE(playback_speed_cycles_in_quick_settings_and_is_saved),
        TEST_CASE(queue_actions_and_menu_shortcuts_reuse_now_playing_before_home),
        TEST_CASE(menu_on_up_next_opens_now_playing_from_home_and_quick_settings),
        TEST_CASE(holding_back_from_mixtape_name_reaches_home),
        TEST_CASE(holding_back_from_a_busy_mixtape_save_reaches_home),
        TEST_CASE(a_slow_mixtape_save_animates_only_its_square_then_the_screen_rests),
        TEST_CASE(a_quick_mixtape_save_never_shows_its_motion),
        TEST_CASE(a_song_actions_menu_opens_its_metadata_and_personal_tags),
        TEST_CASE(track_info_opened_over_search_results_goes_back_to_the_song_then_now_playing),
        TEST_CASE(selecting_a_track_plays_it_and_shows_now_playing),
        TEST_CASE(selecting_the_paused_album_track_resumes_it),
        TEST_CASE(play_on_the_playing_track_opens_now_playing_without_restarting),
        TEST_CASE(play_on_another_track_starts_it),
        TEST_CASE(menu_opens_now_playing_from_anywhere_while_playing),
        TEST_CASE(back_from_home_opens_now_playing_during_playback),
        TEST_CASE(idling_in_the_menus_stays_put_while_playing),
        TEST_CASE(waking_the_screen_shows_now_playing_while_playing),
        TEST_CASE(waking_while_paused_keeps_the_screen),
        TEST_CASE(the_key_test_takes_every_ladder_key_until_power_leaves),
        TEST_CASE(in_portrait_the_key_test_names_the_physical_key),
        TEST_CASE(every_about_row_is_drawn_whole_in_portrait_at_large_text),
        TEST_CASE(all_about_rows_stay_on_screen_in_small_portrait_at_the_last_row),
        TEST_CASE(the_stall_question_always_opens_on_cancel),
        TEST_CASE(power_leaves_the_key_test_even_with_power_taps_ignored),
        TEST_CASE(testing_keys_keeps_the_screen_on),
        TEST_CASE(the_cpu_clock_cycles_through_24_96_and_200_mhz),
        TEST_CASE(the_stall_test_asks_before_it_freezes_the_main_loop),
        TEST_CASE(stray_presses_in_about_do_not_freeze_the_player),
        TEST_CASE(the_watchdog_test_row_stops_everything_on_purpose),
        TEST_CASE(ignored_power_taps_leave_the_screen_on_but_a_hold_still_switches_off),
        TEST_CASE(a_clock_that_does_not_lock_stays_where_it_was),
        TEST_CASE(menu_does_nothing_while_nothing_plays),
        TEST_CASE(a_new_player_opens_its_own_now_playing_style),
        TEST_CASE(a_new_player_shares_one_module_load_between_home_and_now_playing),
        TEST_CASE(home_keeps_its_cover_when_the_tape_module_is_damaged),
        TEST_CASE(now_playing_shows_the_album_cover),
        TEST_CASE(now_playing_without_a_cover_shows_fallback_art),
        TEST_CASE(now_playing_keys_control_the_player),
        TEST_CASE(now_playing_without_its_module_shows_the_track_pauses_and_goes_back),
        TEST_CASE(lists_still_move_as_soon_as_a_volume_key_goes_down),
        TEST_CASE(the_home_menu_shows_now_playing_first_once_a_track_is_loaded),
        TEST_CASE(the_home_menu_hides_now_playing_with_nothing_loaded),
        TEST_CASE(the_horizon_stays_inside_its_panel),
        TEST_CASE(home_art_shows_a_library_cover_when_idle),
        TEST_CASE(home_art_moves_on_and_skips_albums_without_a_cover),
        TEST_CASE(home_art_keeps_the_playing_album),
        TEST_CASE(settings_choose_shuffle_and_repeat),
        TEST_CASE(fine_volume_genre_view_and_auto_scan_save_the_volume_playing_now),
        TEST_CASE(turning_fine_volume_off_rounds_to_a_whole_level),
        TEST_CASE(large_volume_steps_change_two_levels_with_the_screen_on_or_off),
        TEST_CASE(genre_view_artists_is_saved_and_browses_through_a_compilation),
        TEST_CASE(folder_view_and_song_lists_save_and_update_browsing),
        TEST_CASE(a_restart_uses_the_saved_order_for_loose_songs),
        TEST_CASE(transitions_toggle_inline_and_show_length_only_when_enabled),
        TEST_CASE(normalization_choices_apply_and_survive_restart),
        TEST_CASE(normalization_previews_current_and_queued_audio_and_back_restores_it),
        TEST_CASE(clipping_toggles_inline_and_updates_current_and_queued_audio),
        TEST_CASE(battery_readout_choice_saves_all_three_modes),
        TEST_CASE(the_battery_percentage_returns_after_leaving_usb_power),
        TEST_CASE(the_battery_estimate_refreshes_both_status_bar_layouts_at_the_same_percent),
        TEST_CASE(the_status_bar_shows_the_set_time_and_nothing_without_one),
        TEST_CASE(date_and_time_opens_next_to_clock_format),
        TEST_CASE(menu_moves_between_date_and_time_fields_with_a_track_loaded),
        TEST_CASE(hiding_the_status_clock_keeps_the_clock_and_calendar_available),
        TEST_CASE(a_failed_status_clock_save_keeps_the_time_visible_and_can_be_retried),
        TEST_CASE(the_status_clock_can_be_hidden_across_restarts_and_shown_again),
        TEST_CASE(saving_date_and_time_refreshes_the_status_bar_without_restarting),
        TEST_CASE(the_clock_format_choice_is_saved_and_about_precedes_the_guide),
        TEST_CASE(a_calendar_month_title_keeps_its_room_before_the_status_clock),
        TEST_CASE(brightness_is_applied_and_saved),
        TEST_CASE(brightness_previews_without_saving_and_back_restores_it),
        TEST_CASE(a_failed_brightness_save_restores_the_saved_level),
        TEST_CASE(leaving_or_stopping_a_brightness_preview_restores_the_saved_level),
        TEST_CASE(quick_settings_brightness_previews_and_back_restores_it),
        TEST_CASE(play_keeps_a_quick_settings_brightness_only_once_it_is_saved),
        TEST_CASE(every_way_out_of_a_quick_settings_brightness_preview_restores_the_level),
        TEST_CASE(standby_restores_a_quick_settings_brightness_preview),
        TEST_CASE(songs_follow_each_other_again_after_an_end_of_track_sleep_on_usb_power),
        TEST_CASE(songs_follow_each_other_again_when_standby_ends_an_end_of_track_sleep),
        TEST_CASE(a_brightness_preview_is_restored_when_settings_cannot_come_back),
        TEST_CASE(a_brightness_preview_is_restored_through_settings_after_an_overlay),
        TEST_CASE(gain_waits_for_play_and_output_previews_without_restarting_music),
        TEST_CASE(medium_gain_is_applied_and_saved),
        TEST_CASE(each_gain_change_moves_both_volumes_by_its_steps_and_back),
        TEST_CASE(a_higher_gain_is_applied_only_after_both_volumes_are_lowered),
        TEST_CASE(both_volumes_rise_only_after_a_lower_gain_is_applied),
        TEST_CASE(choosing_the_same_gain_touches_neither_volume),
        TEST_CASE(muted_volumes_stay_muted_through_every_gain),
        TEST_CASE(a_lower_gain_stops_raising_at_full_volume),
        TEST_CASE(high_gain_lowers_from_the_headphone_ceiling),
        TEST_CASE(a_lower_gain_stops_raising_at_the_headphone_ceiling),
        TEST_CASE(a_dac_session_moves_the_music_volume_by_its_net_gain_change),
        TEST_CASE(a_dac_session_raises_the_music_volume_only_within_its_limits),
        TEST_CASE(high_gain_chosen_in_dac_mode_lowers_the_music_volume_before_it_is_saved),
        TEST_CASE(a_dac_session_moves_the_wired_volume_while_bluetooth_is_the_output),
        TEST_CASE(a_gain_change_moves_the_wired_volume_while_bluetooth_is_the_output),
        TEST_CASE(a_refused_high_gain_while_bluetooth_plays_keeps_both_volumes),
        TEST_CASE(a_refused_higher_gain_puts_back_the_lowered_volumes),
        TEST_CASE(a_refused_lower_gain_never_raises_the_volumes),
        TEST_CASE(a_gain_the_player_cannot_apply_is_reported_and_not_saved),
        TEST_CASE(cycle_gain_waits_while_discovery_is_busy),
        TEST_CASE(a_dac_filter_the_player_cannot_apply_is_reported_and_not_saved),
        TEST_CASE(the_dac_filter_applies_on_play_saves_and_returns_after_a_restart),
        TEST_CASE(shaping_is_reachable_from_equalizer_and_cancels_when_leaving_the_module),
        TEST_CASE(an_equalizer_preset_reaches_the_audio_and_survives_a_restart),
        TEST_CASE(browsing_equalizer_presets_previews_audio_but_saves_only_on_play),
        TEST_CASE(stopping_during_an_equalizer_preview_keeps_the_committed_curve),
        TEST_CASE(leaving_an_equalizer_preview_restores_the_curve_without_interrupting_music),
        TEST_CASE(home_and_shutdown_discard_uncommitted_equalizer_previews),
        TEST_CASE(a_new_parametric_curve_is_reachable_from_both_lists_without_saving_on_open),
        TEST_CASE(a_new_song_keeps_the_side_that_is_playing),
        TEST_CASE(usb_audio_starts_with_the_kept_curve_after_a_comparison),
        TEST_CASE(quick_settings_compares_a_highlighted_equalizer_with_the_one_in_use),
        TEST_CASE(quick_settings_equalizer_previews_end_like_the_settings_ones),
        TEST_CASE(the_quick_settings_list_ends_a_browser_preview_beneath_it),
        TEST_CASE(the_browser_beneath_restores_a_preset_kept_in_quick_settings),
        TEST_CASE(custom_eq_adjusts_a_band_with_the_volume_keys),
        TEST_CASE(custom_eq_stops_at_ten_decibels),
        TEST_CASE(custom_eq_back_discards_the_audible_draft_without_saving_it),
        TEST_CASE(custom_eq_saves_the_curve_into_a_numbered_slot),
        TEST_CASE(a_saved_slot_is_listed_after_the_presets_and_restores_its_curve),
        TEST_CASE(a_chosen_slot_opens_its_editor_and_saves_back_into_it),
        TEST_CASE(the_equalizer_row_names_the_matching_slot),
        TEST_CASE(quick_settings_loads_a_companion_profile_and_new_starts_from_a_blank_curve),
        TEST_CASE(an_eq_file_is_listed_by_name_and_loaded_on_choosing),
        TEST_CASE(an_unreadable_eq_file_changes_nothing),
        TEST_CASE(saved_settings_are_restored_at_start),
        TEST_CASE(headset_hold_mode_is_applied_at_start_and_after_a_settings_restore),
        TEST_CASE(the_color_setting_recolors_the_selection_and_is_saved),
        TEST_CASE(accent_color_previews_and_back_restores_the_saved_selection),
        TEST_CASE(text_size_previews_without_saving_and_back_restores_the_layout),
        TEST_CASE(orientation_previews_and_back_restores_the_display_rotation),
        TEST_CASE(scrolling_themes_previews_each_palette_without_saving),
        TEST_CASE(back_from_a_theme_preview_restores_the_saved_palette),
        TEST_CASE(choosing_a_preview_saves_it_and_keeps_it_after_restart),
        TEST_CASE(a_new_player_starts_in_sleeve_and_a_saved_theme_is_kept),
        TEST_CASE(a_theme_chosen_in_the_picker_is_kept_over_the_settings_byte),
        TEST_CASE(unreadable_settings_start_in_sleeve),
        TEST_CASE(sleeve_colors_now_playing_and_home_from_the_cover),
        TEST_CASE(sleeve_meter_stages_keep_the_theme_and_only_home_is_tinted),
        TEST_CASE(other_themes_keep_their_own_ground_on_now_playing),
        TEST_CASE(a_new_album_changes_every_sleeve_color_in_one_frame),
        TEST_CASE(home_takes_the_cover_colors_after_another_screen_was_loaded),
        TEST_CASE(opening_the_covers_again_forgets_the_last_covers_colors),
        TEST_CASE(leaving_or_stopping_during_a_preview_keeps_the_saved_palette),
        TEST_CASE(large_text_resizes_the_open_list_at_once_and_is_saved),
        TEST_CASE(small_text_resizes_the_open_list_at_once),
        TEST_CASE(the_text_size_survives_a_restart),
        TEST_CASE(power_rocker_skips_while_locked_without_a_power_tap),
        TEST_CASE(a_paused_chord_skip_loads_the_track_and_waits_for_play),
        TEST_CASE(a_paused_skip_with_the_screen_off_waits_for_play),
        TEST_CASE(a_paused_power_rocker_skip_while_locked_waits_for_play),
        TEST_CASE(a_paused_headset_skip_waits_for_play),
        TEST_CASE(configured_menu_hold_opens_quick_settings),
        TEST_CASE(configured_menu_hold_selects_the_other_destinations),
        TEST_CASE(configured_menu_hold_toggles_shuffle),
        TEST_CASE(power_menu_saves_a_screenshot_without_a_debug_script),
        TEST_CASE(power_after_a_chord_with_play_let_go_does_not_lock_the_keys),
        TEST_CASE(a_one_sample_idle_blip_under_play_still_allows_a_chord),
        TEST_CASE(a_menu_press_between_play_and_volume_makes_a_menu_chord),
        TEST_CASE(play_and_volume_in_a_list_select_before_moving_as_before),
        TEST_CASE(a_screen_change_during_a_chord_keeps_the_chord_tap),
        TEST_CASE(a_later_plain_press_in_the_same_batch_keeps_the_earlier_chord_tap),
        TEST_CASE(a_play_release_drained_by_a_usb_session_leaves_no_chord_behind),
        TEST_CASE(a_play_hold_cut_short_by_a_usb_session_does_not_act_afterwards),
        TEST_CASE(random_play_and_volume_gestures_keep_the_player_and_engine_together),
        TEST_CASE(a_chord_skip_as_the_next_part_begins_moves_past_that_part),
        TEST_CASE(a_chord_seek_as_the_next_part_begins_seeks_within_that_part),
        TEST_CASE(a_chord_back_late_in_a_song_says_it_went_back_to_the_start),
        TEST_CASE(a_chord_skip_at_the_end_of_the_queue_says_there_is_no_next_track),
        TEST_CASE(the_fallback_now_playing_skips_on_a_chord),
        TEST_CASE(play_held_through_a_usb_session_does_not_start_a_chord),
        TEST_CASE(a_chord_keeps_an_earlier_play_tap_from_the_same_batch),
        TEST_CASE(a_chord_tap_never_reaches_a_list_woken_mid_chord),
        TEST_CASE(a_chord_hold_stops_seeking_once_power_wakes_a_list),
        TEST_CASE(play_and_power_lock_and_unlock_the_buttons),
        TEST_CASE(a_toast_over_the_meter_stage_is_sent_whole_and_cleared_whole),
        TEST_CASE(holding_play_and_tapping_volume_skips_tracks_with_a_toast),
        TEST_CASE(releasing_play_after_a_chord_does_not_pause),
        TEST_CASE(holding_menu_and_volume_previews_then_seeks_once_on_release),
        TEST_CASE(a_menu_preview_stops_at_the_start_of_the_track),
        TEST_CASE(a_menu_preview_stops_a_second_before_the_end_of_the_track),
        TEST_CASE(a_menu_preview_commits_the_last_target_shown),
        TEST_CASE(back_or_play_during_a_menu_preview_cancels_it_and_does_nothing_else),
        TEST_CASE(power_during_a_menu_preview_cancels_it_and_turns_the_screen_off),
        TEST_CASE(a_play_cancel_needs_play_held_a_quarter_second_after_volume),
        TEST_CASE(play_and_power_after_a_menu_preview_leave_no_stuck_volume_key),
        TEST_CASE(a_menu_tap_held_back_past_the_long_press_by_the_play_band_is_a_tap),
        TEST_CASE(a_new_volume_press_in_the_same_pass_starts_a_new_preview),
        TEST_CASE(a_whole_tap_in_the_same_pass_follows_the_preview_it_ends),
        TEST_CASE(a_cable_plugged_during_a_menu_preview_cancels_it),
        TEST_CASE(a_release_as_the_sleep_timer_runs_out_does_not_seek),
        TEST_CASE(a_menu_preview_keeps_the_screen_awake),
        TEST_CASE(a_usb_session_during_a_menu_preview_cancels_it),
        TEST_CASE(the_sleep_timer_wins_over_a_pending_menu_preview),
        TEST_CASE(a_menu_hold_with_the_screen_off_rewinds_in_steps),
        TEST_CASE(a_menu_preview_ends_when_the_next_track_begins),
        TEST_CASE(a_menu_hold_let_go_before_the_long_press_moves_ten_seconds),
        TEST_CASE(a_menu_tap_as_the_next_track_begins_seeks_within_the_track_that_plays),
        TEST_CASE(holding_menu_and_tapping_volume_moves_ten_seconds_each_way),
        TEST_CASE(a_menu_seek_begun_in_the_dark_keeps_stepping_on_now_playing),
        TEST_CASE(a_menu_scrub_while_paused_stays_paused_at_the_new_place),
        TEST_CASE(menu_held_long_around_a_volume_press_opens_neither_lyrics_nor_quick_settings),
        TEST_CASE(holding_menu_alone_opens_lyrics_when_it_is_let_go),
        TEST_CASE(a_synced_lyric_line_appears_without_waiting_for_the_next_second),
        TEST_CASE(a_playing_lyrics_screen_draws_one_footer_band_each_second),
        TEST_CASE(a_paused_lyrics_screen_rests),
        TEST_CASE(a_menu_to_volume_reading_that_crosses_the_play_band_still_scrubs),
        TEST_CASE(slow_play_band_crossings_both_ways_still_scrub),
        TEST_CASE(a_power_shortcut_under_a_held_menu_runs_only_the_shortcut),
        TEST_CASE(the_menu_chord_does_not_seek_in_lists),
        TEST_CASE(volume_keys_alone_change_the_volume_without_skipping),
        TEST_CASE(both_chords_work_the_same_with_the_screen_off),
        TEST_CASE(the_play_chord_is_refused_while_locked),
        TEST_CASE(track_actions_on_now_playing_skip_to_the_next_song_and_back),
        TEST_CASE(show_in_folder_selects_the_song_and_back_returns_to_now_playing),
        TEST_CASE(show_in_folder_works_from_home_and_plays_on_without_growing_the_path),
        TEST_CASE(show_in_folder_keeps_the_folders_already_open_under_now_playing),
        TEST_CASE(show_in_folder_opens_the_cue_sheet_that_lists_the_song),
        TEST_CASE(show_in_folder_starts_over_when_no_deeper_list_is_free),
        TEST_CASE(show_in_folder_scrolls_a_long_folder_to_the_song),
        TEST_CASE(track_actions_leave_the_folder_out_when_it_cannot_be_found),
        TEST_CASE(show_in_folder_asks_for_a_rescan_when_the_folder_does_not_list_the_song),
        TEST_CASE(track_actions_in_a_list_have_no_folder_row),
        TEST_CASE(holding_play_opens_track_actions_and_back_restores_volume_keys),
        TEST_CASE(play_held_long_still_skips_once_for_each_volume_press),
        TEST_CASE(play_and_volume_together_do_not_skip_in_lists),
        TEST_CASE(holding_play_and_tapping_volume_jumps_in_a_book),
        TEST_CASE(the_lock_toasts_fit_a_portrait_screen_in_large_text),
        TEST_CASE(in_portrait_the_volume_keys_keep_their_labels_on_now_playing),
        TEST_CASE(in_portrait_the_volume_keys_keep_their_labels_with_the_screen_off),
        TEST_CASE(in_the_flipped_portrait_the_top_volume_key_is_louder_on_now_playing),
        TEST_CASE(in_the_flipped_portrait_the_top_volume_key_stays_louder_with_the_screen_off),
        TEST_CASE(the_lock_works_with_the_screen_off),
        TEST_CASE(the_home_menu_fits_its_rows_to_the_new_size_when_shown_again),
        TEST_CASE(the_orientation_setting_is_saved),
        TEST_CASE(choosing_portrait_turns_the_screen_and_redraws_it_upright),
        TEST_CASE(the_flipped_portrait_turns_the_panel_the_other_way),
        TEST_CASE(choosing_landscape_again_turns_the_screen_back),
        TEST_CASE(the_screen_starts_in_the_saved_orientation),
        TEST_CASE(portrait_lists_put_their_title_on_the_one_header_line_after_the_logo),
        TEST_CASE(in_portrait_the_volume_down_key_moves_down_the_list),
        TEST_CASE(in_the_flipped_portrait_the_rocker_keeps_its_landscape_direction),
        TEST_CASE(the_flipped_landscape_turns_the_panel_and_is_saved),
        TEST_CASE(in_the_flipped_landscape_the_right_volume_key_still_moves_down_the_list),
        TEST_CASE(in_the_flipped_landscape_the_right_volume_key_is_louder_on_now_playing),
        TEST_CASE(a_key_held_across_the_turn_keeps_the_direction_it_started_with),
        TEST_CASE(home_puts_the_album_art_above_the_menu_in_portrait),
        TEST_CASE(now_playing_centres_the_cover_under_the_status_row_in_portrait),
        TEST_CASE(cover_flow_stacks_the_albums_in_portrait),
        TEST_CASE(portrait_cover_flow_runs_left_to_right_when_chosen),
        TEST_CASE(a_new_screen_slides_in_from_the_right),
        TEST_CASE(a_navigation_key_cancels_an_active_slide_immediately),
        TEST_CASE(going_back_slides_the_screen_out_to_the_right),
        TEST_CASE(a_slide_draws_at_the_full_clock_and_the_screen_clock_returns_after),
        TEST_CASE(the_full_clock_stays_for_the_active_frames_after_a_movement),
        TEST_CASE(a_repeat_frame_after_a_coasted_pass_draws_without_the_coast),
        TEST_CASE(waking_draws_a_frame_before_the_backlight_comes_on),
        TEST_CASE(the_clock_never_changes_with_the_screen_while_audio_is_up),
        TEST_CASE(with_the_screen_off_the_cpu_drops_to_the_crystal_once_audio_is_down),
        TEST_CASE(screen_off_playback_uses_ten_millisecond_passes),
        TEST_CASE(screen_off_skips_status_clock_work_and_waking_refreshes_it),
        TEST_CASE(the_player_turns_itself_off_after_five_idle_minutes_on_battery),
        TEST_CASE(playing_or_usb_power_keeps_the_player_on),
        TEST_CASE(the_screen_turns_off_after_the_timeout),
        TEST_CASE(after_a_timeout_volume_changes_without_waking),
        TEST_CASE(the_timeout_setting_is_used),
        TEST_CASE(with_the_screen_off_media_keys_keep_working),
        TEST_CASE(headset_buttons_control_the_player_from_any_screen),
        TEST_CASE(headset_buttons_work_without_waking_the_screen),
        TEST_CASE(holding_power_saves_and_turns_the_player_off),
        TEST_CASE(holding_power_after_one_tap_still_turns_the_player_off),
        TEST_CASE(a_paused_volume_change_survives_power_off_and_cold_start),
        TEST_CASE(a_volume_change_survives_entry_to_and_return_from_usb_storage),
        TEST_CASE(saved_volume_wins_over_an_older_cards_resume_volume),
        TEST_CASE(reloading_settings_keeps_the_paused_position_without_a_cold_rewind),
        TEST_CASE(returning_from_storage_keeps_the_paused_position_without_a_cold_rewind),
        TEST_CASE(powering_on_still_applies_the_configured_cold_rewind),
        TEST_CASE(turning_off_while_playing_silences_the_music_before_cutting_power),
        TEST_CASE(turning_off_while_paused_releases_audio_before_the_goodbye_ends),
        TEST_CASE(the_sleep_timer_silences_the_music_before_cutting_power),
        TEST_CASE(end_of_track_sleep_does_not_start_the_queued_song),
        TEST_CASE(end_of_track_sleep_chosen_while_idle_waits_for_a_track_to_end),
        TEST_CASE(sleep_fade_tracks_the_deadline_and_off_cancels_it),
        TEST_CASE(a_one_second_power_hold_only_turns_the_screen_off),
        TEST_CASE(a_slightly_long_press_wakes_the_screen_without_switching_off),
        TEST_CASE(a_volume_hold_keeps_changing_the_volume),
        TEST_CASE(a_volume_hold_skips_and_tap_hold_scrolls_with_the_screen_off),
        TEST_CASE(volume_holds_keep_overrides_and_respect_shared_clock_controls),
        TEST_CASE(keys_are_ignored_while_saying_goodbye),
        TEST_CASE(the_splash_ignores_keys_until_it_ends),
        TEST_CASE(a_key_press_dismisses_the_boot_splash_without_activating_home),
        TEST_CASE(releasing_a_held_key_does_not_dismiss_the_boot_splash),
        TEST_CASE(holding_power_during_the_boot_splash_still_powers_off),
        TEST_CASE(the_start_animation_keeps_the_screen_clock),
        TEST_CASE(the_splash_draws_over_the_home_screen),
        TEST_CASE(the_start_flies_in_a_wireframe_and_hands_over_to_home_sooner),
        TEST_CASE(a_start_after_a_notice_keeps_the_plain_splash),
        TEST_CASE(a_start_with_the_animation_off_keeps_the_plain_splash),
        TEST_CASE(a_long_power_press_folds_the_wireframe_in_half_a_second),
        TEST_CASE(a_slow_save_does_not_skip_the_goodbye),
        TEST_CASE(a_power_press_in_settings_keeps_the_plain_goodbye),
        TEST_CASE(an_empty_battery_keeps_the_plain_goodbye),
        TEST_CASE(leaving_the_charge_screen_keeps_the_plain_splash),
        TEST_CASE(the_sleep_timer_turns_the_player_off),
        TEST_CASE(a_refused_track_says_why_it_was_skipped),
        TEST_CASE(a_refused_track_after_a_storage_restart_still_says_why),
        TEST_CASE(a_refused_track_is_logged_with_its_problem_and_track_and_kept_outside_the_ring),
        TEST_CASE(formatting_a_paused_card_clears_the_library_and_saved_playback_state),
        TEST_CASE(rescanning_without_a_card_says_so),
        TEST_CASE(a_rescan_of_an_empty_card_writes_an_empty_library),
        TEST_CASE(a_rescan_keeps_the_stall_watch_fed),
        TEST_CASE(a_rescan_rebuilds_the_covers_file_once_the_player_is_idle),
        TEST_CASE(settings_build_covers_runs_on_demand_and_reports_ready),
        TEST_CASE(background_covers_run_on_dark_charge_screen_and_in_standby_on_usb_power),
        TEST_CASE(background_covers_wait_while_music_plays_or_is_briefly_paused),
        TEST_CASE(a_requested_rescan_of_unchanged_music_says_the_library_is_up_to_date),
        TEST_CASE(a_requested_rescan_after_a_cut_short_scan_rebuilds_the_library),
        TEST_CASE(the_rescan_row_rebuilds_even_when_the_music_is_unchanged),
        TEST_CASE(a_requested_rescan_after_a_firmware_update_rebuilds_the_library),
        TEST_CASE(covers_left_pending_resume_after_a_restart),
        TEST_CASE(a_rescan_after_an_installed_update_asks_for_a_restart),
        TEST_CASE(after_an_installed_update_screens_use_the_resident_font),
        TEST_CASE(a_rescan_without_scratch_memory_says_so),
        TEST_CASE(a_failed_rescan_keeps_the_playback_position),
        TEST_CASE(a_successful_rescan_keeps_an_unloaded_players_seek),
        TEST_CASE(a_rescan_borrows_the_idle_audio_buffer_for_its_listing),
        TEST_CASE(each_way_a_scan_runs_out_has_its_own_message),
        TEST_CASE(the_music_check_after_an_installed_update_skips_the_walk),
        TEST_CASE(a_fresh_card_gets_the_player_files_and_a_first_scan),
        TEST_CASE(starting_makes_no_files_before_the_first_step),
        TEST_CASE(a_profile_file_made_while_preparing_storage_unblocks_profile_saves),
        TEST_CASE(each_big_file_is_made_in_its_own_step_after_the_screen_is_lit),
        TEST_CASE(a_card_with_the_files_is_prepared_within_the_first_step),
        TEST_CASE(a_card_that_has_the_files_is_not_rescanned),
        TEST_CASE(unchanged_music_is_not_rescanned_after_usb),
        TEST_CASE(a_different_stored_fingerprint_is_rescanned_after_usb),
        TEST_CASE(manual_scans_defer_changed_music_until_requested),
        TEST_CASE(a_new_firmware_refreshes_artwork_without_rescanning_tracks),
        TEST_CASE(the_music_check_after_usb_says_so_before_walking_the_card),
        TEST_CASE(a_new_firmware_rescans_music_that_changed),
        TEST_CASE(a_scan_notice_redraws_the_text_it_was_given),
        TEST_CASE(a_new_firmware_rebuilds_a_version_one_library),
        TEST_CASE(a_version_one_library_is_rebuilt_at_start_by_the_same_firmware),
        TEST_CASE(a_damaged_library_is_rebuilt_at_start_by_the_same_firmware),
        TEST_CASE(a_rebuilt_library_that_still_cannot_be_read_is_not_rebuilt_again),
        TEST_CASE(a_library_no_build_finished_waits_for_new_music),
        TEST_CASE(a_refused_library_on_a_changed_card_is_rebuilt_after_an_earlier_rebuild),
        TEST_CASE(a_new_firmware_rebuilds_a_library_no_build_finished),
        TEST_CASE(a_start_rebuild_that_fails_waits_for_the_next_start),
        TEST_CASE(a_check_that_cannot_load_its_module_neither_rebuilds_nor_repeats),
        TEST_CASE(a_card_that_cannot_be_walked_is_rescanned_after_usb),
        TEST_CASE(a_scan_cut_short_runs_again_at_the_next_start),
        TEST_CASE(after_three_scans_cut_short_the_next_start_scans_without_covers),
        TEST_CASE(a_start_after_the_coverless_scan_was_cut_short_scans_nothing),
        TEST_CASE(a_requested_rescan_after_scans_were_given_up_reads_covers),
        TEST_CASE(changed_music_after_scans_were_given_up_is_scanned_with_covers),
        TEST_CASE(a_waiting_update_comes_before_the_first_scan),
        TEST_CASE(a_waiting_update_comes_before_a_scan_cut_short),
        TEST_CASE(a_full_card_says_it_is_full),
        TEST_CASE(an_empty_battery_saves_and_turns_the_player_off),
        TEST_CASE(an_empty_battery_on_usb_power_keeps_playing),
        TEST_CASE(switching_off_on_usb_power_ends_the_sleep_timer),
        TEST_CASE(switching_off_on_usb_power_shows_the_charge_screen),
        TEST_CASE(charging_saves_the_final_position_once_after_the_farewell),
        TEST_CASE(power_and_volume_up_held_for_the_loader_neither_switch_off_nor_skip),
        TEST_CASE(a_brushed_volume_up_leaves_a_held_power_switching_off),
        TEST_CASE(a_brushed_volume_up_leaves_a_held_power_waking_the_charge_screen),
        TEST_CASE(rolling_from_the_lock_chord_to_the_loader_keys_does_not_lock),
        TEST_CASE(a_volume_up_held_before_power_stops_when_the_loader_keys_start),
        TEST_CASE(the_charge_screen_goes_dark_and_a_key_lights_it),
        TEST_CASE(charging_motion_waits_for_its_next_frame_and_stops_in_the_dark),
        TEST_CASE(charging_keeps_its_renderer_loaded_until_the_player_wakes),
        TEST_CASE(a_charged_battery_does_not_keep_redrawing_an_unchanged_screen),
        TEST_CASE(menu_on_the_charge_screen_opens_usb_mode_and_charge_only_returns_to_charging),
        TEST_CASE(a_host_found_while_playing_asks_and_playback_goes_on),
        TEST_CASE(pulling_the_cable_closes_the_prompt_and_applies_no_mode),
        TEST_CASE(pulling_the_cable_closes_the_counting_prompt_on_the_charge_screen),
        TEST_CASE(a_quiet_prompt_lapses_to_charge_only_and_playback_goes_on),
        TEST_CASE(one_press_in_the_prompt_connects_to_the_computer),
        TEST_CASE(the_prompt_gives_way_to_charge_only_when_the_screen_goes_dark),
        TEST_CASE(a_host_found_on_the_charge_screen_wakes_it_to_the_prompt),
        TEST_CASE(a_lapsed_prompt_on_the_charge_screen_goes_back_to_dark_charging),
        TEST_CASE(back_on_the_charge_screen_prompt_goes_back_to_charging),
        TEST_CASE(connecting_from_the_charge_screen_prompt_keeps_charging),
        TEST_CASE(a_host_found_with_usb_mode_open_turns_it_into_the_prompt),
        TEST_CASE(the_plug_in_answer_is_chosen_in_settings_applied_and_saved),
        TEST_CASE(the_power_on_choice_preserves_its_neighbouring_bits_and_survives_restart),
        TEST_CASE(the_home_menu_opens_the_same_three_mode_selector),
        TEST_CASE(storage_selection_and_return_keep_the_playback_session),
        TEST_CASE(holding_power_on_the_charge_screen_turns_the_player_on),
        TEST_CASE(pressing_power_leaves_charge_mode_only_when_selected),
        TEST_CASE(portrait_home_headers_in_every_play_and_power_state),
        TEST_CASE(unplugging_on_the_charge_screen_turns_the_player_off),
        TEST_CASE(a_cable_start_opens_the_charge_screen),
        TEST_CASE(a_scan_after_a_cable_start_keeps_the_player_charging),
        TEST_CASE(holding_play_on_a_folder_plays_everything_under_it_in_order),
        TEST_CASE(shuffled_folder_play_starts_from_a_random_song),
        TEST_CASE(the_home_now_playing_row_keeps_up_next_reachable),
        TEST_CASE(a_lone_track_in_up_next_returns_to_music_to_add_tracks),
        TEST_CASE(holding_play_on_a_folder_without_songs_shows_a_toast),
        TEST_CASE(holding_play_on_a_song_in_folders_still_opens_play_next),
        TEST_CASE(an_album_action_creates_a_playlist_across_module_changes),
        TEST_CASE(holding_play_on_an_album_adds_it_to_favorites),
        TEST_CASE(menu_on_now_playing_opens_quick_settings),
        TEST_CASE(quick_settings_switches_every_now_playing_style_pair_while_playing),
        TEST_CASE(quick_settings_switches_every_now_playing_style_pair_while_paused),
        TEST_CASE(a_style_chosen_in_quick_settings_is_kept_across_a_restart),
        TEST_CASE(a_meter_style_without_an_intact_stage_draws_cover_after_quick_settings),
        TEST_CASE(leaving_the_style_list_by_menu_or_hold_back_changes_nothing),
        TEST_CASE(choosing_a_song_in_up_next_plays_it),
        TEST_CASE(holding_play_on_a_song_offers_up_next),
        TEST_CASE(add_to_favorite_playlist_writes_a_playlist_file),
        TEST_CASE(now_playing_hold_play_adds_the_current_track_to_favorites),
        TEST_CASE(add_to_favorite_playlist_keeps_the_cue_part_apart),
        TEST_CASE(
            removing_a_song_from_favorite_tracks_refreshes_the_list_without_starting_playback),
        TEST_CASE(removing_the_next_favorite_does_not_interrupt_the_playing_song),
        TEST_CASE(a_failed_removal_reports_the_save_error_and_keeps_the_favorite),
        TEST_CASE(now_playing_does_not_offer_to_remove_imported_favorites),
        TEST_CASE(add_to_favorite_playlist_says_it_failed_when_its_module_cannot_load),
        TEST_CASE(a_favorite_shows_in_playlists_without_a_rescan),
        TEST_CASE(removing_a_favorite_playing_from_its_playlist_keeps_the_song_playing),
        TEST_CASE(play_next_from_a_list_queues_the_song),
        TEST_CASE(add_to_up_next_from_a_list_queues_the_song),
        TEST_CASE(play_next_with_nothing_playing_starts_the_song),
        TEST_CASE(holding_play_in_favorites_removes_the_album),
        TEST_CASE(favorites_survive_a_restart),
        TEST_CASE(a_toast_disappears_after_a_while),
        TEST_CASE(playlists_open_from_the_music_menu),
        TEST_CASE(the_start_screen_setting_opens_albums),
        TEST_CASE(the_now_playing_start_screen_requires_a_loaded_track),
#if !BOARD_INPUT_HAS_WHEEL
        TEST_CASE(hold_back_can_return_to_the_selected_start_screen),
#endif
        TEST_CASE(the_screen_transition_choice_saves_off),
        TEST_CASE(toggling_everscroll_saves_and_updates_marquee_mode),
        TEST_CASE(toggling_button_hints_saves_and_hides_hints_after_restart),
        TEST_CASE(the_header_shows_the_play_state_and_battery),
        TEST_CASE(now_playing_leaves_the_play_state_to_its_time_row),
        TEST_CASE(every_portrait_screen_has_one_header_line_led_by_the_logo),
        TEST_CASE(portrait_now_playing_keeps_no_play_icon_from_the_list_it_slid_over),
        TEST_CASE(the_header_battery_turns_green_on_usb_power),
        TEST_CASE(shuffle_shows_in_the_top_bar_as_songs_or_albums),
        TEST_CASE(cover_flow_opens_from_the_music_menu),
        TEST_CASE(cover_flow_needs_a_library),
        TEST_CASE(cover_flow_runs_by_album_artist_and_opens_the_centre_album),
        TEST_CASE(cover_flow_shows_the_centre_cover),
        TEST_CASE(cover_flow_starts_at_the_playing_album),
        TEST_CASE(cover_flow_colors_itself_and_leaves_the_playing_colors_alone),
        TEST_CASE(holding_play_in_cover_flow_toggles_a_favorite),
        TEST_CASE(holding_play_on_browse_and_cover_flow_opens_safe_context_menus),
        TEST_CASE(cover_flow_starts_with_a_random_album),
        TEST_CASE(stopping_the_app_saves_the_session),
        TEST_CASE(each_step_records_its_duration),
        TEST_CASE(the_profiler_row_switches_sampling_and_restarts_a_full_profile),
        TEST_CASE(about_wraps_from_keys_to_frame_time_without_experiment_rows),
        TEST_CASE(the_usb_sense_mode_is_normal_after_every_start),
        TEST_CASE(a_key_gesture_is_logged_with_its_key_and_time),
        TEST_CASE(a_script_opens_cover_flow_logging_its_covers_and_starts_a_rescan),
        TEST_CASE(key_repeats_are_left_out_of_the_log),
        TEST_CASE(ladder_readings_are_logged_only_while_the_key_test_is_open),
        TEST_CASE(a_screen_change_is_logged_with_its_depth_and_title),
        TEST_CASE(starting_and_pausing_a_track_is_logged_with_its_number),
        TEST_CASE(new_underruns_are_logged_once_with_their_count),
        TEST_CASE(the_frame_figures_follow_the_frame_time_overlay),
        TEST_CASE(a_long_power_press_saves_a_report_before_the_power_goes),
        TEST_CASE(switching_off_on_usb_power_saves_a_report_on_the_way_into_charge_mode),
        TEST_CASE(a_cable_start_into_charge_mode_saves_no_report),
        TEST_CASE(unplugging_in_charge_mode_saves_a_report_before_the_power_goes),
        TEST_CASE(an_empty_battery_saves_a_report_named_for_it),
        TEST_CASE(unplugging_from_charge_mode_after_low_battery_is_not_an_empty_power_off),
        TEST_CASE(returning_from_an_overlay_restores_settings_live_preview),
        TEST_CASE(returning_from_an_overlay_restores_quick_settings_and_equalizer_previews),
        TEST_CASE(auto_off_names_its_report),
        TEST_CASE(the_sleep_timer_names_its_report),
        TEST_CASE(a_script_presses_keys_as_the_buttons_would),
        TEST_CASE(a_script_moves_through_a_menu_without_changing_the_volume),
        TEST_CASE(a_key_list_runs_in_order_with_long_presses),
        TEST_CASE(a_script_plays_a_track),
        TEST_CASE(a_script_without_a_build_line_is_refused_and_still_reconnects),
        TEST_CASE(a_script_whose_code_cannot_load_is_aborted_and_still_reconnects),
        TEST_CASE(a_script_for_another_build_is_refused),
        TEST_CASE(a_script_for_this_build_runs),
        TEST_CASE(a_script_waits_while_an_update_awaits_its_restart),
        TEST_CASE(a_script_past_the_size_or_line_limit_is_refused),
        TEST_CASE(an_unknown_line_is_reported_and_the_script_goes_on),
        TEST_CASE(wait_holds_the_script_for_its_time),
        TEST_CASE(measure_resets_the_counters_and_records_the_window),
        TEST_CASE(measure_records_the_core_1_cycles_of_its_window),
        TEST_CASE(a_fifth_measure_is_reported_as_failed),
        TEST_CASE(profile_commands_switch_and_clear_the_profiler),
        TEST_CASE(usb_sense_commands_switch_the_experiment_without_hands),
        TEST_CASE(peek_poke_and_gpio_lines_ask_the_board_and_keep_what_it_answers),
        TEST_CASE(watch_and_frame_rate_lines_ask_the_board_with_both_words),
        TEST_CASE(a_probe_the_board_refuses_is_reported_and_leaves_no_record),
        TEST_CASE(dac_lines_ask_the_board_for_one_register_of_both_chips),
        TEST_CASE(rtc_read_lines_keep_the_registers_and_a_bus_error_fails_the_line),
        TEST_CASE(rtc_set_writes_the_synced_time_and_refuses_without_one),
        TEST_CASE(a_script_keeps_sixteen_probes_and_does_not_make_a_seventeenth),
        TEST_CASE(supply_off_holds_the_usb_supply_off_until_supply_on),
        TEST_CASE(the_supply_comes_back_when_a_script_ends_without_saying_so),
        TEST_CASE(the_supply_comes_back_when_a_script_is_aborted_or_times_out),
        TEST_CASE(the_supply_comes_back_and_the_script_stops_when_the_player_shuts_down),
        TEST_CASE(a_shutdown_right_after_a_script_cancels_its_reconnect),
        TEST_CASE(screen_off_darkens_the_screen_at_once_and_screen_on_lights_it),
        TEST_CASE(a_dark_screen_from_a_script_wakes_on_a_key_as_after_the_timeout),
        TEST_CASE(a_script_screen_off_reaches_the_same_dark_state_as_a_power_tap),
        TEST_CASE(a_soak_waits_its_minutes_and_records_both_ends),
        TEST_CASE(a_soak_with_the_screen_on_and_music_playing_says_so),
        TEST_CASE(a_soak_adds_its_minutes_to_the_scripts_time_limit_and_outlasts_auto_off),
        TEST_CASE(standby_and_the_resume_from_it_are_logged_with_the_track),
        TEST_CASE(a_scripts_standby_off_keeps_a_long_pause_powered_until_standby_on),
        TEST_CASE(auto_off_counts_from_the_last_key_while_the_player_rests_in_standby),
        TEST_CASE(the_sleep_timer_runs_out_on_time_while_the_player_rests_in_standby),
        TEST_CASE(a_key_press_ends_a_soak_early_and_gives_the_supply_back),
        TEST_CASE(a_key_the_script_pressed_before_a_soak_does_not_end_it),
        TEST_CASE(a_soak_keeps_a_fallback_at_the_normal_battery_cutoff),
        TEST_CASE(a_usb_session_stops_a_soak_and_the_record_says_stopped),
        TEST_CASE(a_script_keeps_two_soaks_and_does_not_start_a_third),
        TEST_CASE(set_chooses_a_settings_option_as_the_screen_does),
        TEST_CASE(set_refuses_what_settings_does_not_offer),
        TEST_CASE(a_screenshot_holds_the_frame_the_strip_renderer_draws),
        TEST_CASE(a_script_takes_at_most_four_screenshots_in_numbered_files),
        TEST_CASE(a_screenshot_that_cannot_be_stored_is_reported_as_failed),
        TEST_CASE(reconnect_ends_the_script_and_asks_for_usb_at_once),
        TEST_CASE(a_script_that_ends_without_reconnect_reconnects_after_the_safety_time),
        TEST_CASE(a_script_past_its_time_limit_is_stopped_and_reconnects),
        TEST_CASE(an_aborted_script_lets_go_of_the_key_it_holds),
        TEST_CASE(a_script_lights_the_screen_and_leaves_the_charge_screen_before_it_starts),
        TEST_CASE(the_script_mark_follows_the_line_and_clears_at_the_end),
        TEST_CASE(script_steps_and_states_are_logged),
#if BOARD_INPUT_HAS_WHEEL
        TEST_CASE(wheel_indicator_tracks_turns_expires_and_respects_settings),
        TEST_CASE(wheel_is_ignored_while_the_screen_is_off_or_locked),
        TEST_CASE(wheel_chords_control_back_quick_settings_seek_home_and_drain),
        TEST_CASE(a_sustained_fast_spin_moves_further_than_the_same_slow_clicks),
        TEST_CASE(disabling_wheel_acceleration_keeps_each_fast_detent_as_one_row_after_restart),
        TEST_CASE(a_modifier_released_in_the_same_pass_as_a_detent_still_chords),
        TEST_CASE(a_detent_while_locked_leaves_a_power_tap_alone),
        TEST_CASE(power_and_wheel_in_menus_go_home_whatever_hold_back_opens),
        TEST_CASE(the_wheel_lights_the_charge_screen_and_side_cw_opens_usb_mode),
        TEST_CASE(side_gestures_work_in_quick_settings_and_home_without_moving_the_selection),
        TEST_CASE(menus_respect_custom_side_actions_and_leave_the_wheel_for_navigation),
        TEST_CASE(charging_and_its_usb_chooser_ignore_mapped_side_actions),
        TEST_CASE(a_side_hold_on_the_charge_screen_never_skips),
        TEST_CASE(neo_now_playing_always_shows_repeat_in_the_status_bar),
        TEST_CASE(volume_down_tap_immediately_followed_by_wheel_chord_still_navigates),
        TEST_CASE(a_power_tap_after_a_power_chord_in_the_same_pass_still_taps),
        TEST_CASE(a_detent_during_a_released_play_and_power_combo_does_nothing),
        TEST_CASE(a_detent_before_a_center_tap_in_the_same_pass_opens_the_new_row),
        TEST_CASE(a_burst_of_more_than_eight_wheel_detents_is_deferred_not_dropped),
        TEST_CASE(a_wheel_burst_after_a_center_tap_does_not_leak_across_a_screen_change),
        TEST_CASE(wheel_backpressure_does_not_turn_a_mapped_side_button_tap_into_a_hold),
        TEST_CASE(a_detent_after_a_power_screen_off_tap_in_the_same_pass_does_not_change_volume),
        TEST_CASE(a_detent_during_a_charging_power_hold_still_leaves_charging),
        TEST_CASE(a_turn_while_holding_center_preserves_track_actions),
        TEST_CASE(a_side_shortcut_only_acts_once_until_release),
        TEST_CASE(hiding_the_back_hint_keeps_the_back_item),
        TEST_CASE(side_cw_opens_view_options_while_a_song_plays),
#endif
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
