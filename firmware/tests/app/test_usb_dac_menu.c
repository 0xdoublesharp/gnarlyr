#include <string.h>

#include "check.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "hal/audio.h"
#include "screens/usb_dac_menu.h"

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

static void the_menu_lists_volume_gain_output_and_both_other_modes(void)
{
    open_menu((AppDacSettings){.volume = 35,
                               .gain = GAIN_HIGH,
                               .output = OUTPUT_BALANCED,
                               .headphones = HEADPHONE_PROFILE_NONE});
    CHECK_EQUAL(USB_DAC_ROW_COUNT, menu.model.count(menu.model.context));
    CHECK(strcmp(menu.model.label(&menu, USB_DAC_ROW_VOLUME), i18n_text(STR_VOLUME)) == 0);
    CHECK(strcmp(menu.model.detail(&menu, USB_DAC_ROW_VOLUME), "35/60") == 0);
    CHECK(strcmp(menu.model.detail(&menu, USB_DAC_ROW_GAIN), i18n_text(STR_GAIN_HIGH)) == 0);
    CHECK(strcmp(menu.model.detail(&menu, USB_DAC_ROW_OUTPUT), i18n_text(STR_JACK_44)) == 0);
    CHECK(strcmp(menu.model.label(&menu, USB_DAC_ROW_COMPUTER), i18n_text(STR_PLUG_COMPUTER)) == 0);
    CHECK(strcmp(menu.model.label(&menu, USB_DAC_ROW_CHARGE), i18n_text(STR_PLUG_CHARGE_PLAY)) ==
          0);
    CHECK(strcmp(menu.model.label(&menu, USB_DAC_ROW_HEADPHONES), i18n_text(STR_HEADPHONES)) == 0);
}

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
    CHECK_EQUAL(USB_DAC_ROW_SCREEN_TIMEOUT, menu.view.selected);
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
                 i18n_text(STR_USB_DAC_SCREEN_TIMEOUT)) == 0);
    CHECK(strcmp(menu.model.detail(&menu, USB_DAC_ROW_SCREEN_TIMEOUT), i18n_text(STR_OFF)) == 0);
    CHECK_EQUAL(USB_DAC_ACTION_SCREEN_TIMEOUT, usb_dac_menu_key(&menu, KEY_PLAY, 0));
    CHECK(menu.settings.use_screen_timeout);
    CHECK(strcmp(menu.model.detail(&menu, USB_DAC_ROW_SCREEN_TIMEOUT), i18n_text(STR_ON)) == 0);
    CHECK_EQUAL(USB_DAC_ACTION_SCREEN_TIMEOUT, usb_dac_menu_key(&menu, KEY_PLAY, 0));
    CHECK(!menu.settings.use_screen_timeout);
}

static void only_supported_boards_offer_session_charging(void)
{
    open_menu((AppDacSettings){0});
#if BOARD_POWER_HAS_DAC_CHARGE
    CHECK_EQUAL(8, menu.model.count(&menu));
    select_row(USB_DAC_ROW_CHARGING);
    CHECK(strcmp(menu.model.label(&menu, USB_DAC_ROW_CHARGING), i18n_text(STR_CHARGING)) == 0);
    CHECK(strcmp(menu.model.detail(&menu, USB_DAC_ROW_CHARGING), i18n_text(STR_OUTPUT_AUTO)) == 0);
    CHECK_EQUAL(USB_DAC_ACTION_CHARGING, usb_dac_menu_key(&menu, KEY_PLAY, 0));
    CHECK(menu.charging_off);
    CHECK(strcmp(menu.model.detail(&menu, USB_DAC_ROW_CHARGING), i18n_text(STR_OFF)) == 0);
    CHECK_EQUAL(USB_DAC_ACTION_CHARGING, usb_dac_menu_key(&menu, KEY_PLAY, 0));
    CHECK(!menu.charging_off);
    menu.battery_low = true;
    CHECK(strcmp(menu.model.detail(&menu, USB_DAC_ROW_CHARGING), i18n_text(STR_BATTERY_LOW)) == 0);
#else
    CHECK_EQUAL(7, menu.model.count(&menu));
#endif
}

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
        TEST_CASE(the_menu_lists_volume_gain_output_and_both_other_modes),
        TEST_CASE(play_on_volume_adjusts_it_with_the_volume_keys_until_play),
        TEST_CASE(large_volume_steps_move_two_levels_and_stop_at_both_ends),
        TEST_CASE(wheel_steps_stop_at_the_headphone_ceiling),
        TEST_CASE(the_volume_stays_within_the_dac_range),
        TEST_CASE(play_cycles_gain_and_output),
        TEST_CASE(play_on_headphones_cycles_off_and_every_profile),
        TEST_CASE(without_profiles_the_headphones_row_stays_off),
        TEST_CASE(while_the_profile_store_is_blocked_the_headphones_row_stays_put),
        TEST_CASE(screen_timeout_starts_off_and_can_be_toggled),
        TEST_CASE(only_supported_boards_offer_session_charging),
        TEST_CASE(the_mode_rows_ask_to_switch),
        TEST_CASE(back_or_menu_closes_and_moving_wraps),
        TEST_CASE(every_row_is_visible_at_every_size_and_orientation),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
