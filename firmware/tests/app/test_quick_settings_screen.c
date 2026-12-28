#include <stdio.h>
#include <string.h>

#include "check.h"
#include "core/hash.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "equalizer_ui.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "gfx/text.h"
#include "screen_snapshot.h"
#include "screens/quick_settings_screen.h"
#include "settings_actions.h"
#include "text_spy.h"
#include "ui/footer_hints.h"

enum {
    UP_NEXT_ROW,
    BLUETOOTH_ROW,
    SHUFFLE_ROW,
    REPEAT_ROW,
    SLEEP_ROW,
    BRIGHTNESS_ROW,
    EQUALIZER_ROW,
    HEADPHONES_ROW,
    SPEED_ROW,
    LYRICS_ROW,
    AB_ROW,
    STYLE_ROW,
    ROWS
};

static const StringId STYLE_VALUES[] = {STR_NOW_PLAYING_COVER,
                                        STR_NOW_PLAYING_EDGE_TO_EDGE,
                                        BOARD_OPEN_REEL ? STR_NOW_PLAYING_REELS
                                                        : STR_NOW_PLAYING_CASSETTE,
                                        STR_NOW_PLAYING_VU,
                                        STR_NOW_PLAYING_SPECTRUM,
                                        STR_NOW_PLAYING_SCOPE,
                                        STR_NOW_PLAYING_STEREO_WAVE};
static int style_row_for(NowPlayingStyle style)
{
    static const int ROWS[NOW_PLAYING_STYLE_COUNT] = {0, 2, 3, 4, 1, 5, 6};
    return ROWS[style];
}
static const int SUBMENU_ROWS[] = {SLEEP_ROW,      BRIGHTNESS_ROW, EQUALIZER_ROW,
                                   HEADPHONES_ROW, SPEED_ROW,      STYLE_ROW};
static const char *const SUBMENU_NAMES[] = {"sleep",      "brightness", "equalizer",
                                            "headphones", "speed",      "style"};

static QuickSettingsScreen panel;
static EqualizerUi equalizer;
static SettingsStore settings;
static HeadphoneStore headphones;
static Player player;
static FixtureLibrary fixture;
static Theme theme;
static PowerPolicy power;
static Toast toast;
static BluetoothLink bluetooth;
static Screen lyrics;
static Screen up_next;
static Color pixels[480 * 480];

static void start(void)
{
    fake_hal_reset();
    i18n_detach();
    CHECK(fixture_library_open(&fixture));
    player_init(&player, &fixture.library);
    settings_store_load(&settings);
    CHECK_EQUAL(HAL_RESERVE_CREATED,
                hal_internal_file_reserve(HEADPHONE_STORE_PATH, HEADPHONE_FILE_BYTES));
    headphone_store_load(&headphones);
    CHECK_EQUAL(HAL_RESERVE_CREATED, hal_internal_file_reserve(PARAMETRIC_STORE_PATH, 4096));
    power_policy_init(&power, 30000, 100);
    toast = (Toast){0};
    bluetooth = (BluetoothLink){.toast = &toast};
    theme = BOARD_THEME;
    equalizer_ui_init(&equalizer, &settings, &player, &toast, &theme);
    quick_settings_screen_init(
        &panel, (QuickSettingsConfig){.settings = {.store = &settings,
                                                   .headphones = &headphones,
                                                   .player = &player,
                                                   .power = &power,
                                                   .equalizer = &equalizer.browser.choice.screen,
                                                   .presets = equalizer.presets,
                                                   .toast = &toast},
                                      .theme = &theme,
                                      .lyrics = &lyrics,
                                      .up_next = &up_next,
                                      .bluetooth = &bluetooth});
    panel.screen.enter(&panel, 100);
}

static ScreenAction press(Key key)
{
    return panel.screen.handle_key(&panel, (KeyEvent){.key = key, .gesture = KEY_GESTURE_PRESS},
                                   100);
}

static ScreenAction press_values(Key key)
{
    return panel.values.screen.handle_key(
        &panel.values, (KeyEvent){.key = key, .gesture = KEY_GESTURE_PRESS}, 100);
}

static void choose(int index)
{
    list_view_select(&panel.list, index, 100);
    CHECK_EQUAL(SCREEN_ACTION_NONE, press(KEY_PLAY).type);
}

static void open_values(int row)
{
    list_view_select(&panel.list, row, 100);
    ScreenAction action = press(KEY_PLAY);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, action.type);
    CHECK(action.target == &panel.values.screen);
    panel.values.screen.enter(&panel.values, 100);
}

static void pick(int row, int value)
{
    open_values(row);
    list_view_select(&panel.values.list, value, 100);
    CHECK_EQUAL(SCREEN_ACTION_POP, press_values(KEY_PLAY).type);
    panel.screen.enter(&panel, 200);
    CHECK_EQUAL(row, panel.list.selected);
}

static bool row_detail_is(int row, StringId expected)
{
    return strcmp(i18n_text(expected), panel.model.detail(&panel, row)) == 0;
}

static void bluetooth_quick_action_disconnects_and_reconnects_the_last_device(void)
{
    start();
    bluetooth.saved.enabled = true;
    bluetooth.saved.count = 1;
    bluetooth.saved.devices[0] =
        (HalBluetoothDevice){.address = {1, 2, 3, 4, 5, 6}, .name = "Headphones"};
    fake_hal_bluetooth()->connected = bluetooth.saved.devices[0];
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_CONNECTED;
    bluetooth_link_step(&bluetooth, &player, 90);
    CHECK_EQUAL(ROWS, panel.model.count(&panel));
    int row = BLUETOOTH_ROW;
    CHECK(strcmp(panel.model.label(&panel, row), i18n_text(STR_BLUETOOTH)) == 0);
    CHECK_EQUAL(ICON_BLUETOOTH_SMALL, panel.model.icon(&panel, row));
    CHECK_EQUAL(ICON_SHUFFLE_SMALL, panel.model.icon(&panel, row + 1));
    CHECK(row_detail_is(row, STR_HINT_DISCONNECT));
    choose(row);
    CHECK_EQUAL(1, fake_hal_bluetooth_disconnect_count());
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_READY;
    bluetooth_link_step(&bluetooth, &player, 110);
    bluetooth_link_step(&bluetooth, &player, 110 + BLUETOOTH_LINK_IDLE_OFF_MS);
    CHECK(bluetooth.dozing);
    CHECK_EQUAL(0, fake_hal_bluetooth_connect_count());
    CHECK(row_detail_is(row, STR_HINT_RECONNECT));
    CHECK_EQUAL(SCREEN_ACTION_NONE,
                panel.screen
                    .handle_key(&panel, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS},
                                115 + BLUETOOTH_LINK_IDLE_OFF_MS)
                    .type);
    CHECK(fake_hal_bluetooth_powered());
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_READY;
    bluetooth_link_step(&bluetooth, &player, 120 + BLUETOOTH_LINK_IDLE_OFF_MS);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    CHECK(strcmp(fake_hal_bluetooth_connect_target()->name, "Headphones") == 0);
}

static bool redraw_asked(void)
{
    panel.screen.redraw = false;
    panel.screen.update(&panel, 200);
    return panel.screen.redraw;
}

static void a_resting_panel_redraws_when_bluetooth_starts_or_stops_connecting(void)
{
    start();
    bluetooth.saved.enabled = true;
    bluetooth.saved.count = 1;
    (void)redraw_asked();
    CHECK(panel.screen.rests);
    CHECK(!redraw_asked());
    bluetooth.attempting = true;
    CHECK(redraw_asked());
    CHECK(!redraw_asked());
    bluetooth.attempting = false;
    CHECK(redraw_asked());
    bluetooth.saved.enabled = false;
    CHECK(redraw_asked());
    CHECK(!redraw_asked());
}

static void bluetooth_can_be_enabled_and_reconnect_from_quick_settings(void)
{
    start();
    bluetooth.saved.count = 1;
    bluetooth.saved.devices[0] =
        (HalBluetoothDevice){.address = {1, 2, 3, 4, 5, 6}, .name = "Headphones"};
    CHECK_EQUAL(ROWS, panel.model.count(&panel));
    CHECK(row_detail_is(BLUETOOTH_ROW, STR_OFF));
    CHECK(!fake_hal_bluetooth_powered());
    choose(BLUETOOTH_ROW);
    CHECK(bluetooth.saved.enabled);
    CHECK(fake_hal_bluetooth_powered());
    fake_hal_bluetooth()->state = HAL_BLUETOOTH_READY;
    bluetooth_link_step(&bluetooth, &player, 120);
    CHECK_EQUAL(1, fake_hal_bluetooth_connect_count());
    CHECK(strcmp(fake_hal_bluetooth_connect_target()->name, "Headphones") == 0);
    CHECK(row_detail_is(BLUETOOTH_ROW, STR_BT_CONNECTING));
}

static void bluetooth_is_visible_without_a_saved_device(void)
{
    start();
    bluetooth.saved.enabled = true;
    CHECK_EQUAL(ROWS, panel.model.count(&panel));
    CHECK(row_detail_is(BLUETOOTH_ROW, STR_BT_NOT_CONNECTED));
    choose(BLUETOOTH_ROW);
    CHECK_EQUAL(0, fake_hal_bluetooth_connect_count());
    static BluetoothScreen bluetooth_screen = {.details = true};
    panel.config.bluetooth_screen = &bluetooth_screen;
    for (int attempting = 0; attempting <= 1; attempting++) {
        bluetooth.attempting = attempting != 0;
        CHECK(row_detail_is(BLUETOOTH_ROW,
                            attempting != 0 ? STR_BT_CONNECTING : STR_BT_NOT_CONNECTED));
        list_view_select(&panel.list, BLUETOOTH_ROW, 100);
        ScreenAction action = press(KEY_PLAY);
        CHECK_EQUAL(SCREEN_ACTION_PUSH, action.type);
        CHECK(action.target == &bluetooth_screen.screen);
        CHECK(!bluetooth_screen.details);
    }
    CHECK_EQUAL(0, fake_hal_bluetooth_connect_count());
}

static bool value_label_is(int value, const char *expected)
{
    return strcmp(expected, panel.values.model.label(&panel.values, value)) == 0;
}

static void playback_shortcuts_come_before_the_less_used_settings(void)
{
    static const StringId expected[] = {STR_UP_NEXT,   STR_BLUETOOTH,   STR_SHUFFLE,
                                        STR_REPEAT,    STR_SLEEP_TIMER, STR_BRIGHTNESS,
                                        STR_EQUALIZER, STR_HEADPHONES,  STR_SPEED,
                                        STR_LYRICS,    STR_AB_LOOP,     STR_NOW_PLAYING_STYLE};
    start();
    static const IconId icons[] = {ICON_QUEUE,    ICON_BLUETOOTH_SMALL, ICON_SHUFFLE_SMALL,
                                   ICON_REPEAT,   ICON_TIMEOUT,         ICON_COMPUTER,
                                   ICON_SETTINGS, ICON_AUDIO,           ICON_GAIN,
                                   ICON_KEY_MENU, ICON_REPEAT,          ICON_NOW_PLAYING};
    CHECK_EQUAL(sizeof expected / sizeof expected[0], panel.model.count(&panel));
    CHECK(panel.model.icon != NULL);
    for (int row = 0; row < panel.model.count(&panel); row++) {
        CHECK_EQUAL(icons[row], panel.model.icon(&panel, row));
        CHECK(strcmp(panel.model.label(&panel, row), i18n_text(expected[row])) == 0);
    }
}

static void navigation_wraps_and_back_closes_without_changing_a_value(void)
{
    start();
    CHECK_EQUAL(ROWS, panel.model.count(&panel));
    CHECK_EQUAL(UP_NEXT_ROW, panel.list.selected);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, press(KEY_PLAY).type);
    CHECK(press(KEY_PLAY).target == &up_next);
    press(KEY_VOLUME_DOWN);
    CHECK_EQUAL(STYLE_ROW, panel.list.selected);
    press(KEY_VOLUME_UP);
    CHECK_EQUAL(UP_NEXT_ROW, panel.list.selected);
    CHECK_EQUAL(SCREEN_ACTION_POP, press(KEY_BACK).type);
    CHECK_EQUAL(SHUFFLE_OFF, player.shuffle);
    CHECK_EQUAL(0, fake_hal_write_count());
    list_view_select(&panel.list, LYRICS_ROW, 100);
    CHECK(press(KEY_PLAY).target == &lyrics);
    panel.screen.enter(&panel, 200);
    CHECK_EQUAL(LYRICS_ROW, panel.list.selected);
}

static void rows_with_four_or_more_values_open_a_submenu_and_the_rest_act_in_place(void)
{
    start();
    player.loaded = true;
    for (int row = 0; row < ROWS; row++) {
        bool submenu = false;
        for (size_t index = 0; index < sizeof SUBMENU_ROWS / sizeof SUBMENU_ROWS[0]; index++) {
            submenu = submenu || SUBMENU_ROWS[index] == row;
        }
        bool push = row == LYRICS_ROW || row == UP_NEXT_ROW;
        list_view_select(&panel.list, row, 100);
        CHECK_EQUAL(submenu || push, panel.model.opens(&panel, row));
        ScreenAction action = press(KEY_PLAY);
        CHECK_EQUAL(submenu || push ? SCREEN_ACTION_PUSH : SCREEN_ACTION_NONE, action.type);
        if (submenu) {
            CHECK(action.target == &panel.values.screen);
            CHECK(panel.values.config.option_count >= 4);
        }
    }
}

static void cycle_rows_wrap_to_their_first_value(void)
{
    start();
    for (int index = 1; index <= SHUFFLE_MODE_COUNT; index++) {
        choose(SHUFFLE_ROW);
        CHECK_EQUAL(index % SHUFFLE_MODE_COUNT,
                    settings_action_current_shuffle(&panel.config.settings));
    }
    for (int index = 1; index <= REPEAT_MODE_COUNT; index++) {
        choose(REPEAT_ROW);
        CHECK_EQUAL(index % REPEAT_MODE_COUNT,
                    settings_action_current_repeat(&panel.config.settings));
    }
}

static void a_submenu_marks_and_highlights_the_current_value_on_entry(void)
{
    start();
    settings_action_choose_now_playing(&panel.config.settings, NOW_PLAYING_VU);
    open_values(STYLE_ROW);
    CHECK(strcmp(i18n_text(STR_NOW_PLAYING_STYLE), panel.values.screen.title) == 0);
    CHECK_EQUAL(NOW_PLAYING_STYLE_COUNT, panel.values.model.count(&panel.values));
    CHECK_EQUAL(NOW_PLAYING_VU, panel.values.list.selected);
    for (int value = 0; value < NOW_PLAYING_STYLE_COUNT; value++) {
        CHECK(value_label_is(value, i18n_text(STYLE_VALUES[value])));
        CHECK_EQUAL(value == NOW_PLAYING_VU,
                    panel.values.model.detail(&panel.values, value) != NULL);
    }
}

static Settings snapshot_settings(void)
{
    return settings.settings;
}

static void cancelling_any_submenu_leaves_every_value_unchanged(void)
{
    start();
    for (size_t index = 0; index < sizeof SUBMENU_ROWS / sizeof SUBMENU_ROWS[0]; index++) {
        Settings before = snapshot_settings();
        int writes = fake_hal_write_count();
        open_values(SUBMENU_ROWS[index]);
        press_values(KEY_VOLUME_UP);
        press_values(KEY_VOLUME_UP);
        CHECK_EQUAL(SCREEN_ACTION_POP, press_values(KEY_BACK).type);
        Settings after = snapshot_settings();
        CHECK(memcmp(&before, &after, sizeof before) == 0);
        CHECK_EQUAL(writes, fake_hal_write_count());
        CHECK_EQUAL(HEADPHONE_PROFILE_NONE, headphones.profiles.current);
        CHECK(!power.sleep_timer_active);
    }
}

static void every_eq_preset_and_used_slot_can_be_chosen_and_persists(void)
{
    start();
    int8_t gains[SETTINGS_EQUALIZER_BANDS] = {2, -2, 4, -4, 6, -6, 8, -8, 10, -10};
    CHECK(equalizer_presets_save_slot(panel.config.settings.presets, 5, gains));
    panel.screen.enter(&panel, 100);
    for (int index = 1; index < EQUALIZER_PRESET_COUNT; index++) {
        pick(EQUALIZER_ROW, index);
        CHECK_EQUAL(index, settings.settings.equalizer);
        CHECK(strcmp(panel.model.detail(&panel, EQUALIZER_ROW),
                     i18n_text(EQUALIZER_PRESET_NAMES[index])) == 0);
    }
    open_values(EQUALIZER_ROW);
    CHECK_EQUAL(EQUALIZER_PRESET_COUNT + 3, panel.values.model.count(&panel.values));
    CHECK(value_label_is(EQUALIZER_PRESET_COUNT + 1, "+ Parametric"));
    CHECK(value_label_is(EQUALIZER_PRESET_COUNT, equalizer_presets_slot_label(5)));
    pick(EQUALIZER_ROW, EQUALIZER_PRESET_COUNT);
    CHECK_EQUAL(EQUALIZER_CUSTOM, settings.settings.equalizer);
    CHECK(memcmp(gains, settings.settings.equalizer_gains, sizeof gains) == 0);
    CHECK(strcmp(panel.model.detail(&panel, EQUALIZER_ROW), equalizer_presets_slot_label(5)) == 0);
    SettingsStore restored;
    settings_store_load(&restored);
    CHECK(memcmp(gains, restored.settings.equalizer_gains, sizeof gains) == 0);
    settings_store_apply_hardware(&restored.settings);
    CHECK_EQUAL(SETTINGS_EQUALIZER_BANDS, fake_hal_audio_equalizer().band_count);
    pick(EQUALIZER_ROW, 0);
    CHECK_EQUAL(EQUALIZER_OFF, settings.settings.equalizer);
}

static bool heard(int preset)
{
    Settings chosen = settings.settings;
    chosen.equalizer = (uint8_t)preset;
    SettingsEqualizerCurve curve = settings_equalizer_curve(&chosen);
    HalAudioEqualizer playing = fake_hal_audio_equalizer();
    return playing.band_count == curve.band_count && playing.pre_gain == curve.pre_gain &&
           memcmp(playing.gain_half_db, curve.gain_half_db, curve.band_count) == 0;
}

static void scrolling_the_equalizer_list_previews_each_preset_without_saving(void)
{
    start();
    int writes = fake_hal_write_count();
    open_values(EQUALIZER_ROW);
    for (int preset = EQUALIZER_RETRO; preset < EQUALIZER_CUSTOM; preset++) {
        CHECK_EQUAL(SCREEN_ACTION_NONE, press_values(KEY_VOLUME_UP).type);
        CHECK(heard(preset));
        CHECK(fake_hal_audio_equalizer().preview);
        CHECK_EQUAL(EQUALIZER_OFF, settings.settings.equalizer);
        CHECK_EQUAL(writes, fake_hal_write_count());
    }
    CHECK_EQUAL(SCREEN_ACTION_NONE, press_values(KEY_VOLUME_DOWN).type);
    CHECK(heard(EQUALIZER_CUSTOM - 2));
    CHECK(fake_hal_audio_equalizer().preview);
    CHECK_EQUAL(SCREEN_ACTION_POP, press_values(KEY_BACK).type);
    CHECK(heard(EQUALIZER_OFF));
    CHECK(!fake_hal_audio_equalizer().preview);
    CHECK_EQUAL(writes, fake_hal_write_count());
    SettingsStore restored;
    settings_store_load(&restored);
    CHECK_EQUAL(EQUALIZER_OFF, restored.settings.equalizer);
}

static void play_keeps_and_saves_the_previewed_equalizer(void)
{
    start();
    open_values(EQUALIZER_ROW);
    for (int step = 0; step < EQUALIZER_POP; step++) {
        press_values(KEY_VOLUME_UP);
    }
    CHECK(heard(EQUALIZER_POP));
    CHECK(fake_hal_audio_equalizer().preview);
    CHECK_EQUAL(SCREEN_ACTION_POP, press_values(KEY_PLAY).type);
    CHECK(heard(EQUALIZER_POP));
    CHECK(!fake_hal_audio_equalizer().preview);
    CHECK_EQUAL(EQUALIZER_POP, settings.settings.equalizer);
    SettingsStore restored;
    settings_store_load(&restored);
    CHECK_EQUAL(EQUALIZER_POP, restored.settings.equalizer);
    CHECK(!equalizer.browser.previewing);
}

static void back_restores_the_equalizer_kept_when_the_list_opened(void)
{
    start();
    pick(EQUALIZER_ROW, EQUALIZER_POP);
    open_values(EQUALIZER_ROW);
    CHECK(heard(EQUALIZER_POP));
    press_values(KEY_VOLUME_UP);
    CHECK(heard(EQUALIZER_POP + 1));
    CHECK_EQUAL(SCREEN_ACTION_POP, press_values(KEY_BACK).type);
    CHECK(heard(EQUALIZER_POP));
    CHECK(!equalizer.browser.previewing);
}

static void reopening_the_equalizer_list_previews_a_preset_heard_before(void)
{
    start();
    open_values(EQUALIZER_ROW);
    press_values(KEY_VOLUME_UP);
    CHECK(heard(EQUALIZER_RETRO));
    press_values(KEY_BACK);
    CHECK(heard(EQUALIZER_OFF));
    open_values(EQUALIZER_ROW);
    press_values(KEY_VOLUME_UP);
    CHECK(heard(EQUALIZER_RETRO));
}

static void a_failed_equalizer_save_keeps_the_equalizer_heard_before_the_list(void)
{
    start();
    open_values(EQUALIZER_ROW);
    press_values(KEY_VOLUME_UP);
    CHECK(heard(EQUALIZER_RETRO));
    fake_hal_fail_internal_writes(SETTINGS_STORE_PATH);
    CHECK_EQUAL(SCREEN_ACTION_POP, press_values(KEY_PLAY).type);
    CHECK(strcmp(toast.text, i18n_text(STR_SETTINGS_NOT_SAVED)) == 0);
    CHECK(heard(EQUALIZER_OFF));
    CHECK_EQUAL(EQUALIZER_OFF, settings.settings.equalizer);
    CHECK(!equalizer.browser.previewing);
}

static void headphone_links_select_only_valid_saved_slots(void)
{
    start();
    const char *path = "/" FIRMWARE_DATA_DIRECTORY "/sound.bin";
    int8_t gains[SETTINGS_EQUALIZER_BANDS] = {4, -3};
    CHECK(equalizer_presets_save_slot(equalizer.presets, 2, gains));
    uint8_t sound[204] = {'E', 'Q', '1', '1', 3, 8, 255};
    memcpy(sound + 8 + 2 * 24, "Evening", 8);
    hash_store(sound + 200, hash_update(HASH_START, sound, 200));
    CHECK_EQUAL(HAL_RESERVE_CREATED, hal_internal_file_reserve(path, sizeof sound));
    CHECK(hal_internal_file_write(path, sound, sizeof sound));
    equalizer_presets_scan(equalizer.presets);
    CHECK(strcmp(equalizer_presets_slot_label(2), "Evening") == 0);
    pick(HEADPHONES_ROW, 2);
    pick(HEADPHONES_ROW, 3);
    CHECK_EQUAL(EQUALIZER_OFF, settings.settings.equalizer);
    pick(HEADPHONES_ROW, 1);
    CHECK_EQUAL(EQUALIZER_CUSTOM, settings.settings.equalizer);
    CHECK(memcmp(gains, settings.settings.equalizer_gains, sizeof gains) == 0);
    sound[200] ^= 1;
    CHECK(hal_internal_file_write(path, sound, sizeof sound));
    equalizer_presets_scan(equalizer.presets);
    CHECK_EQUAL(-1, equalizer_presets_headphone_slot(0));
    CHECK(strcmp(equalizer_presets_slot_label(2), i18n_text(STR_EQ_SLOT_3)) == 0);
}

static void headphone_profiles_are_chosen_from_off_and_the_four_slots_and_survive_reload(void)
{
    start();
    open_values(HEADPHONES_ROW);
    CHECK_EQUAL(HEADPHONE_PROFILE_LIMIT + 1, panel.values.model.count(&panel.values));
    CHECK(value_label_is(0, i18n_text(STR_OFF)));
    CHECK_EQUAL(0, panel.values.list.selected);
    for (int slot = 0; slot < HEADPHONE_PROFILE_LIMIT; slot++) {
        pick(HEADPHONES_ROW, slot + 1);
        HeadphoneStore restored;
        headphone_store_load(&restored);
        CHECK_EQUAL(slot, restored.profiles.current);
        CHECK(strcmp(panel.model.detail(&panel, HEADPHONES_ROW),
                     restored.profiles.slots[slot].name) == 0);
        open_values(HEADPHONES_ROW);
        CHECK_EQUAL(slot + 1, panel.values.list.selected);
        CHECK(value_label_is(slot + 1, restored.profiles.slots[slot].name));
    }
    pick(HEADPHONES_ROW, 0);
    HeadphoneStore restored;
    headphone_store_load(&restored);
    CHECK_EQUAL(HEADPHONE_PROFILE_NONE, restored.profiles.current);
    CHECK(row_detail_is(HEADPHONES_ROW, STR_OFF));
}

static void sleep_is_chosen_for_the_same_session_timer_and_does_not_persist(void)
{
    start();
    for (int option = 1; option < SLEEP_TIMER_OPTION_COUNT; option++) {
        pick(SLEEP_ROW, option);
        CHECK(power.sleep_timer_active);
        CHECK_EQUAL(settings_sleep_option_minutes(option) * 60000, power.sleep_duration_ms);
        CHECK_EQUAL(option, settings_action_current_sleep(&panel.config.settings));
    }
    SettingsContext other = panel.config.settings;
    settings_action_choose_sleep(&other, 1);
    CHECK_EQUAL(1, settings_action_current_sleep(&panel.config.settings));
    open_values(SLEEP_ROW);
    CHECK_EQUAL(1, panel.values.list.selected);
    pick(SLEEP_ROW, 2);
    CHECK_EQUAL(2, settings_action_current_sleep(&other));
    settings_action_choose_sleep(&other, 0);
    CHECK(!power.sleep_timer_active);
    CHECK_EQUAL(0, fake_hal_write_count());
}

static void speed_is_listed_only_while_playback_can_change_speed(void)
{
    start();
    CHECK(strcmp(panel.model.label(&panel, SPEED_ROW), i18n_text(STR_SPEED)) == 0);
    CHECK(row_detail_is(SPEED_ROW, STR_SPEED_100));
    CHECK_EQUAL(LIST_ROW_PLAIN, panel.model.role(&panel, SPEED_ROW));
    pick(SPEED_ROW, SETTINGS_SPEED_NORMAL + 1);
    CHECK_EQUAL(SETTINGS_SPEED_NORMAL + 1, settings.settings.playback_speed);
    CHECK_EQUAL(LIST_ROW_ACTIVE, panel.model.role(&panel, SPEED_ROW));
    CHECK(row_detail_is(SPEED_ROW, SETTINGS_SPEED_LABELS[SETTINGS_SPEED_NORMAL + 1]));
    SettingsStore restored;
    settings_store_load(&restored);
    CHECK_EQUAL(SETTINGS_SPEED_NORMAL + 1, restored.settings.playback_speed);
    panel.config.settings.player = NULL;
    CHECK_EQUAL(ROWS - 1, panel.model.count(&panel));
    CHECK(strcmp(panel.model.label(&panel, SPEED_ROW), i18n_text(STR_LYRICS)) == 0);
    panel.config.settings.player = &player;
    CHECK_EQUAL(ROWS, panel.model.count(&panel));
}

static void losing_speed_support_keeps_the_selection_inside_the_panel(void)
{
    start();
    list_view_select(&panel.list, STYLE_ROW, 100);
    panel.config.settings.player = NULL;
    panel.screen.update(&panel, 200);
    CHECK_EQUAL(STYLE_ROW - 1, panel.list.selected);
    CHECK(strcmp(panel.model.label(&panel, panel.list.selected),
                 i18n_text(STR_NOW_PLAYING_STYLE)) == 0);
}

static void brightness_persists_and_updates_the_display(void)
{
    start();
    open_values(BRIGHTNESS_ROW);
    CHECK_EQUAL(settings.settings.brightness - SETTINGS_BRIGHTNESS_MIN, panel.values.list.selected);
    CHECK(value_label_is(0, "1"));
    CHECK(value_label_is(SETTINGS_BRIGHTNESS_MAX - SETTINGS_BRIGHTNESS_MIN, "10"));
    CHECK_EQUAL(SCREEN_ACTION_POP, press_values(KEY_BACK).type);
    pick(BRIGHTNESS_ROW, SETTINGS_BRIGHTNESS_MAX - SETTINGS_BRIGHTNESS_MIN);
    CHECK_EQUAL(SETTINGS_BRIGHTNESS_MAX, fake_hal_display_brightness());
    SettingsStore restored;
    settings_store_load(&restored);
    CHECK_EQUAL(SETTINGS_BRIGHTNESS_MAX, restored.settings.brightness);
}

static bool memory_matches_storage(void)
{
    SettingsStore restored;
    settings_store_load(&restored);
    const Settings *stored = &restored.settings;
    const Settings *shown = &settings.settings;
    return stored->equalizer == shown->equalizer &&
           stored->playback_speed == shown->playback_speed &&
           stored->brightness == shown->brightness &&
           settings_now_playing_style(stored) == settings_now_playing_style(shown);
}

static void check_failed_save(int row, int value, bool cycle)
{
    start();
    char before[64];
    snprintf(before, sizeof before, "%s", panel.model.detail(&panel, row));
    Player player_before = player;
    uint8_t brightness_before = fake_hal_display_brightness();
    fake_hal_fail_internal_writes(SETTINGS_STORE_PATH);
    if (cycle) {
        choose(row);
    } else {
        pick(row, value);
    }
    CHECK(strcmp(toast.text, i18n_text(STR_SETTINGS_NOT_SAVED)) == 0);
    CHECK(strcmp(before, panel.model.detail(&panel, row)) == 0);
    CHECK(memory_matches_storage());
    CHECK_EQUAL(player_before.shuffle, player.shuffle);
    CHECK_EQUAL(player_before.repeat, player.repeat);
    CHECK_EQUAL(player_before.replay_gain.mode, player.replay_gain.mode);
    CHECK_EQUAL(player_before.fade_transitions, player.fade_transitions);
    CHECK_EQUAL(player_before.speed, player.speed);
    CHECK_EQUAL(brightness_before, fake_hal_display_brightness());
}

static void a_failed_save_leaves_every_saving_row_at_its_stored_value(void)
{
    check_failed_save(SHUFFLE_ROW, 0, true);
    check_failed_save(REPEAT_ROW, 0, true);
    check_failed_save(EQUALIZER_ROW, EQUALIZER_RETRO, false);
    check_failed_save(SPEED_ROW, SETTINGS_SPEED_NORMAL + 1, false);
    check_failed_save(BRIGHTNESS_ROW, SETTINGS_BRIGHTNESS_MAX - SETTINGS_BRIGHTNESS_MIN, false);
    check_failed_save(STYLE_ROW, NOW_PLAYING_VU, false);
    start();
    fake_hal_fail_internal_writes(HEADPHONE_STORE_PATH);
    pick(HEADPHONES_ROW, 1);
    CHECK_EQUAL(HEADPHONE_PROFILE_NONE, headphones.profiles.current);
    CHECK(strcmp(toast.text, i18n_text(STR_SETTINGS_NOT_SAVED)) == 0);
}

static void new_parametric_suggests_a_free_slot_without_changing_the_saved_curve(void)
{
    start();
    int8_t gains[SETTINGS_EQUALIZER_BANDS] = {4};
    CHECK(equalizer_presets_save_slot(equalizer.presets, 0, gains));
    settings.settings.parametric.preamp = -35;
    panel.screen.enter(&panel, 100);
    open_values(EQUALIZER_ROW);
    list_view_select(&panel.values.list, equalizer_presets_new_option(equalizer.presets), 100);
    ScreenAction action = press_values(KEY_PLAY);
    CHECK_EQUAL(SCREEN_ACTION_REPLACE, action.type);
    CHECK(action.target == &equalizer.parametric.screen);
    action.target->enter(action.target->context, 100);
    CHECK_EQUAL(1, equalizer.parametric.slot);
    CHECK_EQUAL(0, equalizer.parametric.working.preamp);
    CHECK_EQUAL(-35, settings.settings.parametric.preamp);
    CHECK_EQUAL(4, equalizer.presets->slots.gains[0][0]);
    action.target->enter(action.target->context, 200);
    CHECK_EQUAL(-35, equalizer.parametric.working.preamp);
}

static void a_rebuild_after_the_slot_file_fails_clamps_the_equalizer_list(void)
{
    start();
    int8_t gains[SETTINGS_EQUALIZER_BANDS] = {2, -2, 4, -4, 6, -6, 8, -8, 10, -10};
    CHECK(equalizer_presets_save_slot(equalizer.presets, 2, gains));
    CHECK(equalizer_presets_save_slot(equalizer.presets, 5, gains));
    CHECK(equalizer_presets_save_slot(equalizer.presets, 7, gains));
    panel.screen.enter(&panel, 100);
    open_values(EQUALIZER_ROW);
    CHECK_EQUAL(EQUALIZER_PRESET_COUNT + 5, panel.values.model.count(&panel.values));
    list_view_select(&panel.values.list, EQUALIZER_PRESET_COUNT + 2, 100);
    uint8_t junk[EQUALIZER_SLOTS_FILE_SIZE];
    memset(junk, 0xA5, sizeof junk);
    CHECK(hal_internal_file_write(EQUALIZER_SLOTS_PATH, junk, sizeof junk));
    *equalizer.presets = (EqualizerPresets){0};
    equalizer_presets_scan(equalizer.presets);
    quick_settings_screen_refit(&panel);
    int count = panel.values.model.count(&panel.values);
    CHECK_EQUAL(EQUALIZER_PRESET_COUNT + 2, count);
    CHECK_EQUAL(count - 1, panel.values.list.selected);
    for (int value = 0; value < count; value++) {
        CHECK(panel.values.model.label(&panel.values, value) != NULL);
    }
    Canvas canvas =
        canvas_make(pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
    panel.values.screen.draw(&panel.values, &canvas);
    CHECK_EQUAL(SCREEN_ACTION_REPLACE, press_values(KEY_PLAY).type);
    CHECK_EQUAL(EQUALIZER_OFF, settings.settings.equalizer);
}

static void a_rebuild_keeps_the_headphone_names(void)
{
    start();
    open_values(HEADPHONES_ROW);
    quick_settings_screen_refit(&panel);
    CHECK_EQUAL(HEADPHONE_PROFILE_LIMIT + 1, panel.values.model.count(&panel.values));
    CHECK(value_label_is(0, i18n_text(STR_OFF)));
    for (int value = 1; value <= HEADPHONE_PROFILE_LIMIT; value++) {
        CHECK(panel.values.model.label(&panel.values, value) != NULL);
        CHECK(panel.values.model.label(&panel.values, value)[0] != '\0');
    }
}

static void a_b_repeat_sets_a_then_b_then_clears(void)
{
    start();
    player.loaded = true;
    CHECK(strcmp(i18n_text(STR_AB_LOOP), panel.model.label(&panel, AB_ROW)) == 0);
    CHECK(row_detail_is(AB_ROW, STR_OFF));
    choose(AB_ROW);
    CHECK_EQUAL(1, player.ab_repeat);
    CHECK(row_detail_is(AB_ROW, STR_AB_ROW_A));
    choose(AB_ROW);
    CHECK_EQUAL(2, player.ab_repeat);
    CHECK(row_detail_is(AB_ROW, STR_AB_ROW_LOOP));
    choose(AB_ROW);
    CHECK_EQUAL(0, player.ab_repeat);
    CHECK(row_detail_is(AB_ROW, STR_OFF));
    CHECK_EQUAL('\0', toast.text[0]);
}

static void a_b_with_b_before_a_keeps_a_and_says_why(void)
{
    start();
    player.loaded = true;
    choose(AB_ROW);
    fake_hal_audio_refuse_repeat_b(true);
    choose(AB_ROW);
    CHECK_EQUAL(1, player.ab_repeat);
    CHECK(row_detail_is(AB_ROW, STR_AB_ROW_A));
    CHECK(strcmp(toast.text, i18n_text(STR_AB_B_AFTER_A)) == 0);
    fake_hal_audio_refuse_repeat_b(false);
    choose(AB_ROW);
    CHECK_EQUAL(2, player.ab_repeat);
}

static void a_b_without_a_track_stays_off(void)
{
    start();
    choose(AB_ROW);
    CHECK_EQUAL(0, player.ab_repeat);
    CHECK(row_detail_is(AB_ROW, STR_OFF));
}

static NowPlayingStyle saved_style(void)
{
    SettingsStore restored;
    settings_store_load(&restored);
    return settings_now_playing_style(&restored.settings);
}

static void now_playing_style_is_chosen_from_its_submenu_and_persists(void)
{
    start();
    CHECK(strcmp(i18n_text(STR_NOW_PLAYING_STYLE), panel.model.label(&panel, STYLE_ROW)) == 0);
    CHECK(row_detail_is(STYLE_ROW,
                        BOARD_OPEN_REEL ? STR_NOW_PLAYING_EDGE_TO_EDGE : STR_NOW_PLAYING_CASSETTE));
    static const NowPlayingStyle order[] = {NOW_PLAYING_VU,           NOW_PLAYING_SCOPE,
                                            NOW_PLAYING_STEREO_WAVE,  NOW_PLAYING_SPECTRUM,
                                            NOW_PLAYING_EDGE_TO_EDGE, NOW_PLAYING_CASSETTE,
                                            NOW_PLAYING_COVER};
    for (int step = 0; step < NOW_PLAYING_STYLE_COUNT; step++) {
        int index = style_row_for(order[step]);
        pick(STYLE_ROW, index);
        CHECK_EQUAL(order[step], settings_now_playing_style(&settings.settings));
        CHECK_EQUAL(order[step], saved_style());
        CHECK(row_detail_is(STYLE_ROW, STYLE_VALUES[index]));
    }
    CHECK_EQUAL(SHUFFLE_OFF, player.shuffle);
    CHECK_EQUAL('\0', toast.text[0]);
}

static void the_style_follows_the_settings_choice_both_ways(void)
{
    start();
    SettingsContext other = panel.config.settings;
    settings_action_choose_now_playing(&other, style_row_for(NOW_PLAYING_VU));
    CHECK_EQUAL(NOW_PLAYING_VU, saved_style());
    CHECK(row_detail_is(STYLE_ROW, STR_NOW_PLAYING_VU));
    pick(STYLE_ROW, style_row_for(NOW_PLAYING_SPECTRUM));
    CHECK_EQUAL(style_row_for(NOW_PLAYING_SPECTRUM), settings_action_current_now_playing(&other));
    settings_action_choose_now_playing(&other, style_row_for(NOW_PLAYING_CASSETTE));
    CHECK(row_detail_is(STYLE_ROW,
                        BOARD_OPEN_REEL ? STR_NOW_PLAYING_REELS : STR_NOW_PLAYING_CASSETTE));
    open_values(STYLE_ROW);
    CHECK_EQUAL(style_row_for(NOW_PLAYING_CASSETTE), panel.values.list.selected);
}

static void a_failed_style_save_keeps_the_stored_style(void)
{
    start();
    pick(STYLE_ROW, style_row_for(NOW_PLAYING_COVER));
    fake_hal_fail_internal_writes(SETTINGS_STORE_PATH);
    pick(STYLE_ROW, style_row_for(NOW_PLAYING_CASSETTE));
    CHECK_EQUAL(NOW_PLAYING_COVER, settings_now_playing_style(&settings.settings));
    CHECK_EQUAL(NOW_PLAYING_COVER, saved_style());
    CHECK(row_detail_is(STYLE_ROW, STR_NOW_PLAYING_COVER));
    CHECK(strcmp(toast.text, i18n_text(STR_SETTINGS_NOT_SAVED)) == 0);
}

static void set_layout(int orientation, int size)
{
    theme = BOARD_THEME;
    default_theme_set_text_size(&theme, (TextSize)size);
    default_theme_set_orientation(&theme, (Orientation)orientation);
}

static Canvas full_canvas(void)
{
    return canvas_make(pixels,
                       (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
}

static const FooterHint QUICK_SETTINGS_HINTS[] = {{FOOTER_KEY_PLAY, STR_HINT_CHANGE},
                                                  {FOOTER_KEY_BACK, STR_HINT_CLOSE}};

static void all_rows_fit_every_theme_orientation_and_text_size(void)
{
    start();
    for (int appearance = 0; appearance < APPEARANCE_THEME_COUNT; appearance++) {
        for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
            for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
                set_layout(orientation, size);
                default_theme_set_appearance(&theme, (AppearanceTheme)appearance);
                panel.screen.enter(&panel, 100);
                CHECK(panel.list.visible_rows > 0);
                FooterHints footer = {
                    .items = QUICK_SETTINGS_HINTS, .count = 2, .align = FOOTER_ALIGN_END};
                int line = font_line_height(theme.fonts.small) + FOOTER_LINE_SPACE;
                CHECK_EQUAL(theme_is_portrait(&theme) ? 2 * line : line,
                            footer_hints_height(&theme, footer));
                for (int row = 0; row < panel.model.count(&panel); row++) {
                    list_view_select(&panel.list, row, 100);
                    Canvas canvas = full_canvas();
                    text_spy_reset();
                    panel.screen.draw(&panel, &canvas);
                    CHECK(panel.list.top <= row);
                    CHECK(panel.list.top + panel.list.visible_rows > row);
                }
            }
        }
    }
}

static bool shown_whole(const char *text)
{
    for (int index = 0; index < text_spy_count(); index++) {
        const TextSpyEntry *entry = text_spy_entry(index);
        if (strcmp(entry->shown, text) == 0 && strcmp(entry->rest, text) == 0) {
            return true;
        }
    }
    return false;
}

static bool rows_may_scroll(void)
{
    CHECK_EQUAL(LIST_LINES_ONE, panel.list.lines);
    CHECK_EQUAL(theme.metrics.row_height, list_view_row_height(&panel.list));
    return theme_is_portrait(&theme);
}

static void the_footer_names_the_current_play_action(void)
{
    static const int rows[] = {UP_NEXT_ROW, SHUFFLE_ROW, STYLE_ROW};
    static const StringId hints[] = {STR_HINT_OPEN, STR_HINT_CHANGE, STR_HINT_OPEN};
    start();
    Canvas canvas = full_canvas();
    for (size_t index = 0; index < sizeof rows / sizeof rows[0]; index++) {
        list_view_select(&panel.list, rows[index], 100);
        text_spy_reset();
        panel.screen.draw(&panel, &canvas);
        CHECK(shown_whole(i18n_text(hints[index])));
    }
}

static void bluetooth_actions_fit_every_text_size_and_orientation(void)
{
    start();
    bluetooth.saved.enabled = true;
    bluetooth.saved.count = 1;
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            set_layout(orientation, size);
            panel.screen.enter(&panel, 100);
            list_view_select(&panel.list, BLUETOOTH_ROW, 100);
            for (int connected = 0; connected < 2; connected++) {
                bluetooth.connected = connected != 0;
                Canvas canvas = full_canvas();
                text_spy_reset();
                panel.screen.draw(&panel, &canvas);
                bool scrolls = rows_may_scroll();
                CHECK(scrolls || shown_whole(i18n_text(STR_BLUETOOTH)));
                CHECK(scrolls ||
                      shown_whole(i18n_text(connected ? STR_HINT_DISCONNECT : STR_HINT_RECONNECT)));
                int variant = 2 * (orientation * TEXT_SIZE_COUNT + size) + connected;
                screen_snapshot_write(&canvas, "quick-settings-bluetooth", variant);
            }
        }
    }
}

static void the_a_b_row_fits_every_text_size_and_orientation(void)
{
    static const StringId values[] = {STR_OFF, STR_AB_ROW_A, STR_AB_ROW_LOOP};
    start();
    player.loaded = true;
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            for (int state = 0; state < 3; state++) {
                set_layout(orientation, size);
                panel.screen.enter(&panel, 100);
                player.ab_repeat = (uint8_t)state;
                list_view_select(&panel.list, AB_ROW, 100);
                Canvas canvas = full_canvas();
                text_spy_reset();
                panel.screen.draw(&panel, &canvas);
                CHECK(rows_may_scroll() || shown_whole(i18n_text(STR_AB_LOOP)));
                CHECK(shown_whole(i18n_text(values[state])));
                screen_snapshot_write(&canvas, "quick-settings-ab",
                                      (orientation * TEXT_SIZE_COUNT + size) * 3 + state);
            }
        }
    }
}

static void the_style_row_fits_every_text_size_and_orientation(void)
{
    start();
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            for (int style = 0; style < NOW_PLAYING_STYLE_COUNT; style++) {
                set_layout(orientation, size);
                panel.screen.enter(&panel, 100);
                settings_set_now_playing_style(&settings.settings, (NowPlayingStyle)style);
                list_view_select(&panel.list, STYLE_ROW, 100);
                Canvas canvas = full_canvas();
                text_spy_reset();
                panel.screen.draw(&panel, &canvas);
                bool scrolls = rows_may_scroll();
                CHECK(scrolls || shown_whole(i18n_text(STR_NOW_PLAYING_STYLE)));
                CHECK(scrolls ||
                      shown_whole(i18n_text(STYLE_VALUES[style_row_for((NowPlayingStyle)style)])));
                screen_snapshot_write(
                    &canvas, "quick-settings-style",
                    (orientation * TEXT_SIZE_COUNT + size) * NOW_PLAYING_STYLE_COUNT + style);
            }
        }
    }
}

static void check_submenu_fits(size_t submenu, int layout)
{
    open_values(SUBMENU_ROWS[submenu]);
    int count = panel.values.model.count(&panel.values);
    for (int value = count - 1; value >= 0; value--) {
        list_view_select(&panel.values.list, value, 100);
        Canvas canvas = full_canvas();
        text_spy_reset();
        panel.values.screen.draw(&panel.values, &canvas);
        CHECK(shown_whole(panel.values.screen.title));
        CHECK(shown_whole(panel.values.model.label(&panel.values, value)));
        CHECK(panel.values.list.top <= value);
        CHECK(panel.values.list.top + panel.values.list.visible_rows > value);
        if (value == 0) {
            screen_snapshot_write(&canvas, SUBMENU_NAMES[submenu], layout);
        }
    }
}

static void every_row_label_and_value_can_be_read_at_every_size_and_orientation(void)
{
    start();
    player.loaded = true;
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            set_layout(orientation, size);
            panel.screen.enter(&panel, 100);
            for (int row = ROWS - 1; row >= 0; row--) {
                list_view_select(&panel.list, row, 100);
                Canvas canvas = full_canvas();
                text_spy_reset();
                panel.screen.draw(&panel, &canvas);
                bool scrolls = rows_may_scroll();
                CHECK(scrolls || shown_whole(panel.model.label(&panel, row)));
                const char *value = panel.model.detail(&panel, row);
                CHECK(scrolls || value == NULL || shown_whole(value));
            }
        }
    }
}

static void every_submenu_fits_every_text_size_and_orientation(void)
{
    start();
    int8_t gains[SETTINGS_EQUALIZER_BANDS] = {1};
    CHECK(equalizer_presets_save_slot(panel.config.settings.presets, 0, gains));
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            set_layout(orientation, size);
            panel.screen.enter(&panel, 100);
            for (size_t submenu = 0; submenu < sizeof SUBMENU_ROWS / sizeof SUBMENU_ROWS[0];
                 submenu++) {
                check_submenu_fits(submenu, orientation * TEXT_SIZE_COUNT + size);
            }
        }
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(playback_shortcuts_come_before_the_less_used_settings),
        TEST_CASE(bluetooth_quick_action_disconnects_and_reconnects_the_last_device),
        TEST_CASE(a_resting_panel_redraws_when_bluetooth_starts_or_stops_connecting),
        TEST_CASE(bluetooth_can_be_enabled_and_reconnect_from_quick_settings),
        TEST_CASE(bluetooth_is_visible_without_a_saved_device),
        TEST_CASE(navigation_wraps_and_back_closes_without_changing_a_value),
        TEST_CASE(rows_with_four_or_more_values_open_a_submenu_and_the_rest_act_in_place),
        TEST_CASE(cycle_rows_wrap_to_their_first_value),
        TEST_CASE(a_submenu_marks_and_highlights_the_current_value_on_entry),
        TEST_CASE(cancelling_any_submenu_leaves_every_value_unchanged),
        TEST_CASE(every_eq_preset_and_used_slot_can_be_chosen_and_persists),
        TEST_CASE(scrolling_the_equalizer_list_previews_each_preset_without_saving),
        TEST_CASE(play_keeps_and_saves_the_previewed_equalizer),
        TEST_CASE(back_restores_the_equalizer_kept_when_the_list_opened),
        TEST_CASE(reopening_the_equalizer_list_previews_a_preset_heard_before),
        TEST_CASE(a_failed_equalizer_save_keeps_the_equalizer_heard_before_the_list),
        TEST_CASE(headphone_links_select_only_valid_saved_slots),
        TEST_CASE(headphone_profiles_are_chosen_from_off_and_the_four_slots_and_survive_reload),
        TEST_CASE(sleep_is_chosen_for_the_same_session_timer_and_does_not_persist),
        TEST_CASE(speed_is_listed_only_while_playback_can_change_speed),
        TEST_CASE(losing_speed_support_keeps_the_selection_inside_the_panel),
        TEST_CASE(brightness_persists_and_updates_the_display),
        TEST_CASE(a_failed_save_leaves_every_saving_row_at_its_stored_value),
        TEST_CASE(new_parametric_suggests_a_free_slot_without_changing_the_saved_curve),
        TEST_CASE(a_rebuild_after_the_slot_file_fails_clamps_the_equalizer_list),
        TEST_CASE(a_rebuild_keeps_the_headphone_names),
        TEST_CASE(a_b_repeat_sets_a_then_b_then_clears),
        TEST_CASE(a_b_with_b_before_a_keeps_a_and_says_why),
        TEST_CASE(a_b_without_a_track_stays_off),
        TEST_CASE(now_playing_style_is_chosen_from_its_submenu_and_persists),
        TEST_CASE(the_style_follows_the_settings_choice_both_ways),
        TEST_CASE(a_failed_style_save_keeps_the_stored_style),
        TEST_CASE(all_rows_fit_every_theme_orientation_and_text_size),
        TEST_CASE(the_footer_names_the_current_play_action),
        TEST_CASE(bluetooth_actions_fit_every_text_size_and_orientation),
        TEST_CASE(the_a_b_row_fits_every_text_size_and_orientation),
        TEST_CASE(the_style_row_fits_every_text_size_and_orientation),
        TEST_CASE(every_row_label_and_value_can_be_read_at_every_size_and_orientation),
        TEST_CASE(every_submenu_fits_every_text_size_and_orientation),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
