#include <string.h>

#include "check.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "hal/audio.h"
#include "hal/display.h"
#include "hal/power.h"
#include "screens/usb_dac_menu.h"
#include "screens/usb_scene.h"

static UsbDacMenu menu;

static HeadphoneProfiles profiles;

static void open_menu(AppDacSettings settings)
{
    static Theme theme;
    theme = BOARD_THEME;
    usb_dac_menu_open(&menu, (UsbDacMenuConfig){&theme, settings, &profiles}, 0);
}

static void select_row(int row)
{
    for (int index = 0; index < row; index++) {
        usb_dac_menu_key(&menu, KEY_VOLUME_UP, 0);
    }
}

static void the_menu_shows_the_current_values_and_both_other_modes(void)
{
    open_menu((AppDacSettings){.volume = 35,
                               .gain = GAIN_HIGH,
                               .output = OUTPUT_BALANCED,
                               .headphones = HEADPHONE_PROFILE_NONE});
    CHECK_EQUAL(USB_DAC_ROW_COUNT, menu.model.count(menu.model.context));
#if !BOARD_INPUT_HAS_WHEEL
    CHECK(strcmp(menu.model.label(&menu, USB_DAC_ROW_VOLUME), i18n_text(STR_VOLUME)) == 0);
    CHECK(strcmp(menu.model.detail(&menu, USB_DAC_ROW_VOLUME), "35/60") == 0);
#endif
    CHECK(strcmp(menu.model.detail(&menu, USB_DAC_ROW_GAIN), i18n_text(STR_GAIN_HIGH)) == 0);
    CHECK(strcmp(menu.model.detail(&menu, USB_DAC_ROW_OUTPUT), i18n_text(STR_JACK_44)) == 0);
    CHECK(strcmp(menu.model.label(&menu, USB_DAC_ROW_COMPUTER), i18n_text(STR_PLUG_COMPUTER)) == 0);
    CHECK(strcmp(menu.model.label(&menu, USB_DAC_ROW_CHARGE), i18n_text(STR_PLUG_CHARGE_PLAY)) ==
          0);
    CHECK(strcmp(menu.model.label(&menu, USB_DAC_ROW_HEADPHONES), i18n_text(STR_HEADPHONES)) == 0);
}

#if !BOARD_INPUT_HAS_WHEEL
static void play_on_volume_adjusts_it_with_the_volume_keys_until_play(void)
{
    open_menu((AppDacSettings){.volume = 35,
                               .gain = GAIN_LOW,
                               .output = OUTPUT_AUTO,
                               .headphones = HEADPHONE_PROFILE_NONE});
    select_row(USB_DAC_ROW_VOLUME);
    CHECK_EQUAL(USB_DAC_ACTION_REDRAW, usb_dac_menu_key(&menu, KEY_PLAY, 0));
    CHECK(menu.adjusting);
    CHECK_EQUAL(USB_DAC_ACTION_VOLUME, usb_dac_menu_key(&menu, KEY_VOLUME_UP, 0));
    CHECK_EQUAL(36, menu.settings.volume);
    CHECK(strcmp(menu.model.detail(&menu, USB_DAC_ROW_VOLUME), "36/60") == 0);
    CHECK_EQUAL(USB_DAC_ACTION_REDRAW, usb_dac_menu_key(&menu, KEY_PLAY, 0));
    CHECK(!menu.adjusting);
    CHECK_EQUAL(USB_DAC_ACTION_REDRAW, usb_dac_menu_key(&menu, KEY_VOLUME_UP, 0));
    CHECK_EQUAL(USB_DAC_ROW_COMPUTER, menu.view.selected);
}

static void check_large_step(uint8_t volume, Key key, uint8_t expected)
{
    open_menu((AppDacSettings){
        .volume = volume, .headphones = HEADPHONE_PROFILE_NONE, .large_volume = true});
    select_row(USB_DAC_ROW_VOLUME);
    usb_dac_menu_key(&menu, KEY_PLAY, 0);
    CHECK_EQUAL(volume == expected ? USB_DAC_ACTION_NONE : USB_DAC_ACTION_VOLUME,
                usb_dac_menu_key(&menu, key, 0));
    CHECK_EQUAL(expected, menu.settings.volume);
}

static void large_volume_steps_move_two_levels_and_stop_at_both_ends(void)
{
    check_large_step(35, KEY_VOLUME_UP, 37);
    check_large_step(35, KEY_VOLUME_DOWN, 33);
    check_large_step(HAL_AUDIO_VOLUME_MAX - 1, KEY_VOLUME_UP, HAL_AUDIO_VOLUME_MAX);
    check_large_step(HAL_AUDIO_VOLUME_MAX, KEY_VOLUME_UP, HAL_AUDIO_VOLUME_MAX);
    check_large_step(1, KEY_VOLUME_DOWN, 0);
    check_large_step(0, KEY_VOLUME_DOWN, 0);
}

static void the_volume_stays_within_the_dac_range(void)
{
    open_menu((AppDacSettings){.volume = HAL_AUDIO_VOLUME_MAX,
                               .gain = GAIN_LOW,
                               .output = OUTPUT_AUTO,
                               .headphones = HEADPHONE_PROFILE_NONE});
    select_row(USB_DAC_ROW_VOLUME);
    usb_dac_menu_key(&menu, KEY_PLAY, 0);
    CHECK_EQUAL(USB_DAC_ACTION_NONE, usb_dac_menu_key(&menu, KEY_VOLUME_UP, 0));
    CHECK_EQUAL(HAL_AUDIO_VOLUME_MAX, menu.settings.volume);
    open_menu((AppDacSettings){.volume = 0,
                               .gain = GAIN_LOW,
                               .output = OUTPUT_AUTO,
                               .headphones = HEADPHONE_PROFILE_NONE});
    select_row(USB_DAC_ROW_VOLUME);
    usb_dac_menu_key(&menu, KEY_PLAY, 0);
    CHECK_EQUAL(USB_DAC_ACTION_NONE, usb_dac_menu_key(&menu, KEY_VOLUME_DOWN, 0));
    CHECK_EQUAL(0, menu.settings.volume);
    CHECK(strcmp(menu.model.detail(&menu, USB_DAC_ROW_VOLUME), "0/60") == 0);
}
#endif

static void wheel_steps_stop_at_the_headphone_ceiling(void)
{
    AppDacSettings dac = {.volume = 27};
    CHECK_EQUAL(30, usb_dac_menu_level(&dac, 3, 60));
    CHECK_EQUAL(28, usb_dac_menu_level(&dac, 3, 28));
    dac.large_volume = true;
    CHECK_EQUAL(33, usb_dac_menu_level(&dac, 3, 60));
    CHECK_EQUAL(28, usb_dac_menu_level(&dac, 1, 28));
    CHECK_EQUAL(23, usb_dac_menu_level(&dac, -2, 28));
}

static void play_cycles_gain_and_output(void)
{
    open_menu((AppDacSettings){.volume = 35,
                               .gain = GAIN_LOW,
                               .output = OUTPUT_AUTO,
                               .headphones = HEADPHONE_PROFILE_NONE});
    select_row(USB_DAC_ROW_GAIN);
    CHECK_EQUAL(USB_DAC_ACTION_GAIN, usb_dac_menu_key(&menu, KEY_PLAY, 0));
    CHECK_EQUAL(GAIN_MEDIUM, menu.settings.gain);
    CHECK(strcmp(menu.model.detail(&menu, USB_DAC_ROW_GAIN), i18n_text(STR_GAIN_MEDIUM)) == 0);
    CHECK_EQUAL(USB_DAC_ACTION_GAIN, usb_dac_menu_key(&menu, KEY_PLAY, 0));
    CHECK_EQUAL(GAIN_HIGH, menu.settings.gain);
    CHECK_EQUAL(USB_DAC_ACTION_GAIN, usb_dac_menu_key(&menu, KEY_PLAY, 0));
    CHECK_EQUAL(GAIN_LOW, menu.settings.gain);
    select_row(1);
    for (int step = 1; step <= OUTPUT_CHOICE_COUNT; step++) {
        CHECK_EQUAL(USB_DAC_ACTION_OUTPUT, usb_dac_menu_key(&menu, KEY_PLAY, 0));
        CHECK_EQUAL(step % OUTPUT_CHOICE_COUNT, menu.settings.output);
    }
}

static void play_on_headphones_cycles_off_and_every_profile(void)
{
    profiles = (HeadphoneProfiles){.count = 2, .current = HEADPHONE_PROFILE_NONE};
    profiles.slots[0].name[0] = 'A';
    open_menu((AppDacSettings){.volume = 35,
                               .gain = GAIN_LOW,
                               .output = OUTPUT_AUTO,
                               .headphones = HEADPHONE_PROFILE_NONE});
    CHECK(strcmp(menu.model.detail(&menu, USB_DAC_ROW_HEADPHONES), i18n_text(STR_OFF)) == 0);
    select_row(USB_DAC_ROW_HEADPHONES);
    CHECK_EQUAL(USB_DAC_ACTION_HEADPHONES, usb_dac_menu_key(&menu, KEY_PLAY, 0));
    CHECK_EQUAL(0, menu.settings.headphones);
    CHECK(strcmp(menu.model.detail(&menu, USB_DAC_ROW_HEADPHONES), "A") == 0);
    CHECK_EQUAL(USB_DAC_ACTION_HEADPHONES, usb_dac_menu_key(&menu, KEY_PLAY, 0));
    CHECK_EQUAL(1, menu.settings.headphones);
    CHECK(strcmp(menu.model.detail(&menu, USB_DAC_ROW_HEADPHONES), "Profile 2") == 0);
    CHECK_EQUAL(USB_DAC_ACTION_HEADPHONES, usb_dac_menu_key(&menu, KEY_PLAY, 0));
    CHECK_EQUAL(HEADPHONE_PROFILE_NONE, menu.settings.headphones);
    profiles = (HeadphoneProfiles){.current = HEADPHONE_PROFILE_NONE};
}

static void without_profiles_the_headphones_row_stays_off(void)
{
    profiles = (HeadphoneProfiles){.current = HEADPHONE_PROFILE_NONE};
    open_menu((AppDacSettings){.volume = 35,
                               .gain = GAIN_LOW,
                               .output = OUTPUT_AUTO,
                               .headphones = HEADPHONE_PROFILE_NONE});
    select_row(USB_DAC_ROW_HEADPHONES);
    CHECK_EQUAL(USB_DAC_ACTION_NONE, usb_dac_menu_key(&menu, KEY_PLAY, 0));
    CHECK_EQUAL(HEADPHONE_PROFILE_NONE, menu.settings.headphones);
}

static void while_the_profile_store_is_blocked_the_headphones_row_stays_put(void)
{
    profiles = (HeadphoneProfiles){.count = 2, .current = HEADPHONE_PROFILE_NONE};
    open_menu((AppDacSettings){.volume = 35,
                               .gain = GAIN_LOW,
                               .output = OUTPUT_AUTO,
                               .headphones = HEADPHONE_PROFILE_NONE,
                               .headphones_fixed = true});
    select_row(USB_DAC_ROW_HEADPHONES);
    CHECK_EQUAL(USB_DAC_ACTION_NONE, usb_dac_menu_key(&menu, KEY_PLAY, 0));
    CHECK_EQUAL(HEADPHONE_PROFILE_NONE, menu.settings.headphones);
    CHECK(strcmp(menu.model.detail(&menu, USB_DAC_ROW_HEADPHONES), i18n_text(STR_OFF)) == 0);
    profiles = (HeadphoneProfiles){.current = HEADPHONE_PROFILE_NONE};
}

static void screen_timeout_starts_off_and_can_be_toggled(void)
{
    open_menu((AppDacSettings){0});
    select_row(USB_DAC_ROW_SCREEN_TIMEOUT);
    CHECK(strcmp(menu.model.label(&menu, USB_DAC_ROW_SCREEN_TIMEOUT),
                 i18n_text(STR_USB_DAC_SCREEN_OFF)) == 0);
    CHECK(strcmp(menu.model.detail(&menu, USB_DAC_ROW_SCREEN_TIMEOUT), i18n_text(STR_NEVER)) == 0);
    CHECK_EQUAL(USB_DAC_ACTION_SCREEN_TIMEOUT, usb_dac_menu_key(&menu, KEY_PLAY, 0));
    CHECK(menu.settings.use_screen_timeout);
    CHECK(strcmp(menu.model.detail(&menu, USB_DAC_ROW_SCREEN_TIMEOUT),
                 i18n_text(STR_OUTPUT_AUTO)) == 0);
    CHECK_EQUAL(USB_DAC_ACTION_SCREEN_TIMEOUT, usb_dac_menu_key(&menu, KEY_PLAY, 0));
    CHECK(!menu.settings.use_screen_timeout);
}

static bool row_shows(int row, StringId detail)
{
    return strcmp(menu.model.detail(&menu, row), i18n_text(detail)) == 0;
}

static void the_rows_come_in_the_agreed_order(void)
{
    static const StringId EXPECTED[] = {
        STR_USB_DAC_LOOK,  STR_BRIGHTNESS,      STR_USB_DAC_SCREEN_OFF,
#if BOARD_POWER_HAS_DAC_CHARGE
        STR_CHARGING,
#endif
        STR_GAIN,          STR_OUTPUT,          STR_HEADPHONES,
#if !BOARD_INPUT_HAS_WHEEL
        STR_VOLUME,
#endif
        STR_PLUG_COMPUTER, STR_PLUG_CHARGE_PLAY};
    open_menu((AppDacSettings){0});
    CHECK_EQUAL(sizeof EXPECTED / sizeof EXPECTED[0], menu.model.count(&menu));
    for (int row = 0; row < USB_DAC_ROW_COUNT; row++) {
        CHECK(strcmp(menu.model.label(&menu, row), i18n_text(EXPECTED[row])) == 0);
    }
    CHECK(row_shows(USB_DAC_ROW_LOOK, STR_USB_DAC_LEVELS));
    CHECK(row_shows(USB_DAC_ROW_BRIGHTNESS, STR_OUTPUT_AUTO));
    CHECK(strcmp(usb_dac_menu_title(&menu), i18n_text(STR_SETTINGS)) == 0);
}

static void every_row_draws_an_icon(void)
{
    static Color pixels[LIST_VIEW_ICON_BOX * LIST_VIEW_ICON_BOX];
    open_menu((AppDacSettings){0});
    for (int row = 0; row < USB_DAC_ROW_COUNT; row++) {
        memset(pixels, 0, sizeof pixels);
        Canvas canvas = canvas_make(pixels, (Rect){0, 0, LIST_VIEW_ICON_BOX, LIST_VIEW_ICON_BOX});
        icon_draw(&canvas, menu.model.icon(&menu, row),
                  (Rect){0, 0, LIST_VIEW_ICON_BOX, LIST_VIEW_ICON_BOX},
                  (IconInk){UINT16_MAX, UINT16_MAX});
        int drawn = 0;
        for (size_t index = 0; index < sizeof pixels / sizeof pixels[0]; index++) {
            drawn += pixels[index] != 0;
        }
        CHECK(drawn > 0);
    }
}

static void open_list_at(int row, UsbAudioChoices choices)
{
    open_menu((AppDacSettings){.usb_audio = choices});
    select_row(row);
    CHECK_EQUAL(USB_DAC_ACTION_LIST, usb_dac_menu_key(&menu, KEY_PLAY, 0));
    CHECK(menu.listing);
}

static void a_list_marks_the_value_in_use_and_play_keeps_the_highlighted_one(void)
{
    open_list_at(USB_DAC_ROW_BRIGHTNESS, (UsbAudioChoices){.brightness = 1, .charging = 2});
    CHECK_EQUAL(USB_AUDIO_BRIGHTNESS_COUNT, menu.model.count(&menu));
    CHECK_EQUAL(1, menu.view.selected);
    CHECK(strcmp(usb_dac_menu_title(&menu), i18n_text(STR_BRIGHTNESS)) == 0);
    CHECK(strcmp(menu.model.detail(&menu, 1), "\xE2\x9C\x93") == 0);
    CHECK(menu.model.detail(&menu, 0) == NULL);
    CHECK_EQUAL(USB_DAC_ACTION_PREVIEW, usb_dac_menu_key(&menu, KEY_VOLUME_UP, 0));
    CHECK_EQUAL(2, usb_dac_menu_shown(&menu).brightness);
    CHECK_EQUAL(1, menu.settings.usb_audio.brightness);
    CHECK_EQUAL(USB_DAC_ACTION_LIST, usb_dac_menu_key(&menu, KEY_PLAY, 0));
    CHECK(!menu.listing);
    CHECK_EQUAL(USB_DAC_ROW_BRIGHTNESS, menu.view.selected);
    CHECK_EQUAL(2, menu.settings.usb_audio.brightness);
    CHECK_EQUAL(2, menu.settings.usb_audio.charging);
    CHECK(row_shows(USB_DAC_ROW_BRIGHTNESS, STR_USB_DAC_LIGHT_MEDIUM));
}

static void back_from_a_list_restores_the_old_value(void)
{
    static const Key LEAVE[] = {KEY_BACK, KEY_MENU};
    for (size_t index = 0; index < sizeof LEAVE / sizeof LEAVE[0]; index++) {
        open_list_at(USB_DAC_ROW_LOOK, (UsbAudioChoices){.look = USB_DAC_LOOK_VU});
        usb_dac_menu_key(&menu, KEY_VOLUME_UP, 0);
        CHECK_EQUAL(USB_DAC_LOOK_SPECTRUM, usb_dac_menu_shown(&menu).look);
        CHECK_EQUAL(USB_DAC_ACTION_LIST, usb_dac_menu_key(&menu, LEAVE[index], 0));
        CHECK(!menu.listing);
        CHECK_EQUAL(USB_DAC_LOOK_VU, usb_dac_menu_shown(&menu).look);
        CHECK_EQUAL(USB_DAC_LOOK_VU, menu.settings.usb_audio.look);
        CHECK_EQUAL(USB_DAC_ACTION_CLOSE, usb_dac_menu_key(&menu, LEAVE[index], 0));
    }
}

static void quiet_dims_the_screen_unless_a_brightness_is_chosen(void)
{
    UsbAudioChoices choices = {.look = USB_DAC_LOOK_LEVELS};
    CHECK_EQUAL(7, usb_dac_menu_light(choices, 7));
    choices.look = USB_DAC_LOOK_QUIET;
    CHECK_EQUAL(HAL_DISPLAY_BRIGHTNESS_MIN, usb_dac_menu_light(choices, 7));
    int previous = HAL_DISPLAY_BRIGHTNESS_MIN;
    for (int level = USB_AUDIO_BRIGHTNESS_LOW; level < USB_AUDIO_BRIGHTNESS_COUNT; level++) {
        choices.brightness = (uint8_t)level;
        CHECK(usb_dac_menu_light(choices, 7) > previous);
        previous = usb_dac_menu_light(choices, 7);
    }
    CHECK_EQUAL(HAL_DISPLAY_BRIGHTNESS_MAX, previous);
}

static void each_charging_choice_has_its_own_care_mode(void)
{
#if BOARD_POWER_HAS_USB_SUPPLY_CONTROL
    static const uint8_t CARE[USB_AUDIO_CHARGE_COUNT] = {0, 0, 3, 2, HAL_POWER_CARE_OFF};
    for (uint8_t player = 0; player <= 3; player++) {
        CHECK_EQUAL(player, usb_dac_menu_care(USB_AUDIO_CHARGE_LIKE_PLAYER, player));
        for (uint8_t choice = USB_AUDIO_CHARGE_FULL; choice < USB_AUDIO_CHARGE_COUNT; choice++) {
            CHECK_EQUAL(CARE[choice], usb_dac_menu_care(choice, player));
        }
    }
#else
    for (uint8_t player = 0; player <= 3; player++) {
        for (uint8_t choice = 0; choice < USB_AUDIO_CHARGE_COUNT; choice++) {
            uint8_t expected = choice == USB_AUDIO_CHARGE_OFF ? HAL_POWER_CARE_OFF : 0;
            CHECK_EQUAL(expected, usb_dac_menu_care(choice, player));
        }
    }
#endif
}

#if BOARD_POWER_HAS_DAC_CHARGE
static void charging_offers_its_board_choices_and_reports_a_low_battery(void)
{
#if BOARD_POWER_HAS_USB_SUPPLY_CONTROL
    static const StringId EXPECTED[USB_AUDIO_CHARGE_COUNT] = {
        STR_USB_DAC_LIKE_PLAYER, STR_USB_DAC_CHARGE_FULL, STR_USB_DAC_CHARGE_80,
        STR_USB_DAC_CHARGE_HOLD, STR_USB_DAC_CHARGE_OFF};
    for (uint8_t choice = 0; choice < USB_AUDIO_CHARGE_COUNT; choice++) {
        open_list_at(USB_DAC_ROW_CHARGING, (UsbAudioChoices){0});
        CHECK_EQUAL(USB_AUDIO_CHARGE_COUNT, menu.model.count(&menu));
        CHECK(strcmp(menu.model.label(&menu, choice), i18n_text(EXPECTED[choice])) == 0);
        select_row(choice);
        CHECK_EQUAL(0, usb_dac_menu_shown(&menu).charging);
        usb_dac_menu_key(&menu, KEY_PLAY, 0);
        CHECK_EQUAL(choice, menu.settings.usb_audio.charging);
        CHECK(row_shows(USB_DAC_ROW_CHARGING, choice == 0 ? STR_OUTPUT_AUTO : EXPECTED[choice]));
    }
#else
    static const StringId EXPECTED[] = {STR_USB_DAC_CHARGE_FULL, STR_USB_DAC_CHARGE_OFF};
    static const StringId SHOWN[] = {STR_ON, STR_OFF};
    static const uint8_t STORED[] = {USB_AUDIO_CHARGE_FULL, USB_AUDIO_CHARGE_OFF};
    open_menu((AppDacSettings){0});
    CHECK(row_shows(USB_DAC_ROW_CHARGING, STR_ON));
    for (uint8_t index = 0; index < 2; index++) {
        open_list_at(USB_DAC_ROW_CHARGING, (UsbAudioChoices){0});
        CHECK_EQUAL(2, menu.model.count(&menu));
        CHECK(strcmp(menu.model.label(&menu, index), i18n_text(EXPECTED[index])) == 0);
        select_row(index);
        CHECK_EQUAL(0, usb_dac_menu_shown(&menu).charging);
        usb_dac_menu_key(&menu, KEY_PLAY, 0);
        CHECK_EQUAL(STORED[index], menu.settings.usb_audio.charging);
        CHECK(row_shows(USB_DAC_ROW_CHARGING, SHOWN[index]));
    }
#endif
    menu.battery_low = true;
    CHECK(row_shows(USB_DAC_ROW_CHARGING, STR_BATTERY_LOW));
}
#endif

static void the_mode_rows_ask_to_switch(void)
{
    open_menu((AppDacSettings){.volume = 35,
                               .gain = GAIN_LOW,
                               .output = OUTPUT_AUTO,
                               .headphones = HEADPHONE_PROFILE_NONE});
    select_row(USB_DAC_ROW_COMPUTER);
    CHECK_EQUAL(USB_DAC_ACTION_COMPUTER, usb_dac_menu_key(&menu, KEY_PLAY, 0));
    select_row(1);
    CHECK_EQUAL(USB_DAC_ACTION_CHARGE, usb_dac_menu_key(&menu, KEY_PLAY, 0));
}

static void back_or_menu_closes_and_moving_wraps(void)
{
    open_menu((AppDacSettings){.volume = 35,
                               .gain = GAIN_LOW,
                               .output = OUTPUT_AUTO,
                               .headphones = HEADPHONE_PROFILE_NONE});
    usb_dac_menu_key(&menu, KEY_VOLUME_DOWN, 0);
    CHECK_EQUAL(USB_DAC_ROW_CHARGE, menu.view.selected);
    CHECK_EQUAL(USB_DAC_ACTION_CLOSE, usb_dac_menu_key(&menu, KEY_BACK, 0));
    CHECK_EQUAL(USB_DAC_ACTION_CLOSE, usb_dac_menu_key(&menu, KEY_MENU, 0));
}

static void every_row_is_visible_at_every_size_and_orientation(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = BOARD_THEME;
            default_theme_set_text_size(&theme, (TextSize)size);
            default_theme_set_orientation(&theme, (Orientation)orientation);
            CHECK(usb_dac_menu_rows(&theme) >= 3);
        }
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(the_menu_shows_the_current_values_and_both_other_modes),
#if !BOARD_INPUT_HAS_WHEEL
        TEST_CASE(play_on_volume_adjusts_it_with_the_volume_keys_until_play),
        TEST_CASE(large_volume_steps_move_two_levels_and_stop_at_both_ends),
        TEST_CASE(the_volume_stays_within_the_dac_range),
#endif
        TEST_CASE(wheel_steps_stop_at_the_headphone_ceiling),
        TEST_CASE(play_cycles_gain_and_output),
        TEST_CASE(play_on_headphones_cycles_off_and_every_profile),
        TEST_CASE(without_profiles_the_headphones_row_stays_off),
        TEST_CASE(while_the_profile_store_is_blocked_the_headphones_row_stays_put),
        TEST_CASE(screen_timeout_starts_off_and_can_be_toggled),
        TEST_CASE(the_rows_come_in_the_agreed_order),
        TEST_CASE(every_row_draws_an_icon),
        TEST_CASE(a_list_marks_the_value_in_use_and_play_keeps_the_highlighted_one),
        TEST_CASE(back_from_a_list_restores_the_old_value),
        TEST_CASE(quiet_dims_the_screen_unless_a_brightness_is_chosen),
        TEST_CASE(each_charging_choice_has_its_own_care_mode),
#if BOARD_POWER_HAS_DAC_CHARGE
        TEST_CASE(charging_offers_its_board_choices_and_reports_a_low_battery),
#endif
        TEST_CASE(the_mode_rows_ask_to_switch),
        TEST_CASE(back_or_menu_closes_and_moving_wraps),
        TEST_CASE(every_row_is_visible_at_every_size_and_orientation),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
