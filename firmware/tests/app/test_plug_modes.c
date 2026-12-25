#include <string.h>

#include "check.h"
#include "core/i18n.h"
#include "plug_modes.h"

static const HalBattery CHARGED = {
    .known = true, .percent = 90, .usb_power = true, .charging = true, .millivolts = 4100};
static const HalBattery LOW = {
    .known = true, .percent = 12, .usb_power = true, .charging = true, .millivolts = 3650};
static const HalBattery UNPLUGGED = {.known = true, .percent = 80, .millivolts = 3950};

static PlugChoices choices_at(PlugPlace place, PlugMode saved, HalBattery battery)
{
    return plug_modes_choices(
        (PlugState){.place = place, .saved = saved, .care = 0, .battery = battery});
}

static bool player_offers(PlugMode mode)
{
    bool charge_control =
        mode == PLUG_MODE_USB_POWER || mode == PLUG_MODE_CHARGE_80 || mode == PLUG_MODE_FULL_ONCE;
    return BOARD_POWER_HAS_USB_SUPPLY_CONTROL || !charge_control;
}

static int offered_only(const PlugMode *modes, int count, uint8_t *kept)
{
    int total = 0;
    for (int index = 0; index < count; index++) {
        if (player_offers(modes[index])) {
            kept[total++] = (uint8_t)modes[index];
        }
    }
    return total;
}

static void check_modes(PlugChoices choices, const PlugMode *expected, int count)
{
    uint8_t kept[PLUG_MODE_COUNT];
    int total = offered_only(expected, count, kept);
    CHECK_EQUAL(total, choices.count);
    for (int index = 0; index < total && index < choices.count; index++) {
        CHECK_EQUAL(kept[index], choices.modes[index]);
    }
}

static void no_place_offers_a_mode_the_player_lacks(PlugMode saved)
{
    for (int place = PLUG_PLACE_PROMPT; place <= PLUG_PLACE_SETTINGS; place++) {
        PlugChoices choices = choices_at((PlugPlace)place, saved, CHARGED);
        CHECK(choices.count > 0);
        for (int row = 0; row < choices.count; row++) {
            CHECK(player_offers((PlugMode)choices.modes[row]));
        }
    }
}

static void the_prompt_puts_connect_to_computer_first_and_highlights_it(void)
{
    static const PlugMode EXPECTED[] = {PLUG_MODE_COMPUTER, PLUG_MODE_CHARGE, PLUG_MODE_USB_POWER,
                                        PLUG_MODE_DAC};
    PlugChoices choices = choices_at(PLUG_PLACE_PROMPT, PLUG_MODE_ASK, CHARGED);
    check_modes(choices, EXPECTED, 4);
    CHECK_EQUAL(0, choices.cursor);
    CHECK_EQUAL(PLUG_NOT_MARKED, choices.marked);
}

static void switching_later_highlights_and_marks_the_mode_in_use(void)
{
    static const PlugMode EXPECTED[] = {PLUG_MODE_COMPUTER, PLUG_MODE_CHARGE, PLUG_MODE_USB_POWER,
                                        PLUG_MODE_DAC, PLUG_MODE_ASK};
    bool usb_power = player_offers(PLUG_MODE_USB_POWER);
    PlugChoices choices =
        plug_modes_choices((PlugState){.place = PLUG_PLACE_SWITCH,
                                       .saved = usb_power ? PLUG_MODE_CHARGE : PLUG_MODE_COMPUTER,
                                       .care = usb_power ? PLUG_CARE_USB : PLUG_CARE_FULL,
                                       .battery = CHARGED});
    check_modes(choices, EXPECTED, 5);
    CHECK_EQUAL(usb_power ? PLUG_MODE_USB_POWER : PLUG_MODE_CHARGE, choices.modes[choices.cursor]);
    CHECK_EQUAL(choices.cursor, choices.marked);
}

static void without_a_cable_usb_power_is_not_offered_and_nothing_is_marked(void)
{
    static const PlugMode EXPECTED[] = {PLUG_MODE_COMPUTER, PLUG_MODE_CHARGE, PLUG_MODE_DAC,
                                        PLUG_MODE_ASK};
    PlugChoices choices = choices_at(PLUG_PLACE_SWITCH, PLUG_MODE_CHARGE, UNPLUGGED);
    check_modes(choices, EXPECTED, 4);
    CHECK_EQUAL(0, choices.cursor);
    CHECK_EQUAL(PLUG_NOT_MARKED, choices.marked);
}

static void an_always_answer_adds_ask_every_time_last_without_taking_focus(void)
{
    static const PlugMode EXPECTED[] = {PLUG_MODE_COMPUTER, PLUG_MODE_CHARGE, PLUG_MODE_USB_POWER,
                                        PLUG_MODE_DAC, PLUG_MODE_ASK};
    for (int saved = PLUG_MODE_COMPUTER; saved < PLUG_MODE_CHARGE_80; saved++) {
        for (int place = PLUG_PLACE_PROMPT; place <= PLUG_PLACE_SWITCH; place++) {
            PlugChoices choices = choices_at((PlugPlace)place, (PlugMode)saved, CHARGED);
            check_modes(choices, EXPECTED, 5);
            CHECK(choices.modes[choices.cursor] != PLUG_MODE_ASK);
            CHECK(choices.marked == PLUG_NOT_MARKED ||
                  choices.modes[choices.marked] != PLUG_MODE_ASK);
        }
    }
    PlugChoices asking = choices_at(PLUG_PLACE_SWITCH, PLUG_MODE_ASK, CHARGED);
    check_modes(asking, EXPECTED, 4);
}

static void battery_care_offers_a_full_charge_this_time_while_a_cable_is_in(void)
{
    if (!player_offers(PLUG_MODE_CHARGE_80)) {
        no_place_offers_a_mode_the_player_lacks(PLUG_MODE_CHARGE);
        return;
    }
    static const PlugMode EXPECTED[] = {PLUG_MODE_COMPUTER,  PLUG_MODE_CHARGE, PLUG_MODE_FULL_ONCE,
                                        PLUG_MODE_USB_POWER, PLUG_MODE_DAC,    PLUG_MODE_ASK};
    PlugState state = {.place = PLUG_PLACE_SWITCH,
                       .saved = PLUG_MODE_CHARGE_80,
                       .care = PLUG_CARE_80,
                       .battery = CHARGED};
    PlugChoices limited = plug_modes_choices(state);
    check_modes(limited, EXPECTED, 6);
    CHECK_EQUAL(PLUG_MODE_CHARGE, limited.modes[limited.cursor]);
    CHECK_EQUAL(limited.cursor, limited.marked);
    state.care = PLUG_CARE_FULL_ONCE;
    PlugChoices lifted = plug_modes_choices(state);
    CHECK_EQUAL(PLUG_MODE_FULL_ONCE, lifted.modes[lifted.cursor]);
    CHECK_EQUAL(lifted.cursor, lifted.marked);
    static const PlugMode UNPLUGGED_MODES[] = {PLUG_MODE_COMPUTER, PLUG_MODE_CHARGE, PLUG_MODE_DAC,
                                               PLUG_MODE_ASK};
    check_modes(choices_at(PLUG_PLACE_SWITCH, PLUG_MODE_CHARGE_80, UNPLUGGED), UNPLUGGED_MODES, 4);
    PlugChoices settings = choices_at(PLUG_PLACE_SETTINGS, PLUG_MODE_CHARGE_80, CHARGED);
    CHECK_EQUAL(PLUG_SAVED_MODE_COUNT, settings.count);
}

static void settings_offer_ask_and_every_mode_with_the_saved_one_marked(void)
{
    static const PlugMode EXPECTED[] = {PLUG_MODE_ASK,    PLUG_MODE_COMPUTER,
                                        PLUG_MODE_CHARGE, PLUG_MODE_USB_POWER,
                                        PLUG_MODE_DAC,    PLUG_MODE_CHARGE_80};
    PlugMode saved = player_offers(PLUG_MODE_CHARGE_80) ? PLUG_MODE_CHARGE_80 : PLUG_MODE_DAC;
    PlugChoices choices = choices_at(PLUG_PLACE_SETTINGS, saved, UNPLUGGED);
    check_modes(choices, EXPECTED, 6);
    CHECK_EQUAL(choices.count - 1, choices.cursor);
    CHECK_EQUAL(choices.count - 1, choices.marked);
}

static void a_low_battery_explains_that_usb_power_charges_first(void)
{
    i18n_detach();
    CHECK_EQUAL(STR_PLUG_LOW_LINE, plug_mode_line(PLUG_MODE_USB_POWER, LOW));
    CHECK_EQUAL(STR_PLUG_LOW_LINE,
                plug_mode_line(PLUG_MODE_USB_POWER, (HalBattery){.usb_power = true}));
    CHECK_EQUAL(STR_PLUG_RUN_USB_LINE, plug_mode_line(PLUG_MODE_USB_POWER, CHARGED));
    CHECK_EQUAL(STR_PLUG_CHARGE_PLAY_LINE, plug_mode_line(PLUG_MODE_CHARGE, LOW));
    CHECK(!plug_modes_battery_ready(LOW));
    CHECK(plug_modes_battery_ready(CHARGED));
}

static void every_mode_has_one_name_one_line_and_one_icon(void)
{
    i18n_detach();
    static const char *const NAMES[PLUG_MODE_COUNT] = {"Ask",
                                                       "Connect to computer",
                                                       "Charge & play",
                                                       "Run from USB power",
                                                       "USB audio (DAC)",
                                                       "Battery care (80%)",
                                                       "Charge to 100% this time"};
    static const IconId ICONS[PLUG_MODE_COUNT] = {ICON_USB,     ICON_COMPUTER, ICON_BOLT, ICON_PLUG,
                                                  ICON_SPEAKER, ICON_BOLT,     ICON_BOLT};
    for (int mode = 0; mode < PLUG_MODE_COUNT; mode++) {
        CHECK(strcmp(NAMES[mode], i18n_text(plug_mode_name((PlugMode)mode))) == 0);
        CHECK_EQUAL(ICONS[mode], plug_mode_icon((PlugMode)mode));
        CHECK(i18n_text(plug_mode_line((PlugMode)mode, CHARGED))[0] != '\0');
    }
}

static void the_saved_mode_round_trips_through_the_settings(void)
{
    for (int mode = 0; mode < PLUG_SAVED_MODE_COUNT; mode++) {
        Settings settings = settings_defaults();
        plug_mode_save(&settings, (PlugMode)mode);
        uint8_t bytes[SETTINGS_FILE_SIZE];
        settings_encode(&settings, bytes);
        Settings loaded = settings_defaults();
        CHECK(settings_decode(bytes, sizeof bytes, &loaded));
        PlugMode expected = player_offers((PlugMode)mode) ? (PlugMode)mode : PLUG_MODE_CHARGE;
        CHECK_EQUAL(expected, plug_mode_saved(&loaded));
    }
}

static void play_on_usb_power_is_charge_only_with_charging_held_off(void)
{
    Settings settings = settings_defaults();
    plug_mode_save(&settings, PLUG_MODE_USB_POWER);
    CHECK_EQUAL(USB_CONNECT_CHARGE, settings.usb_connect);
    CHECK_EQUAL(PLUG_CARE_USB, settings.battery_care);
    plug_mode_save(&settings, PLUG_MODE_DAC);
    CHECK_EQUAL(USB_CONNECT_DAC, settings.usb_connect);
    CHECK_EQUAL(PLUG_CARE_FULL, settings.battery_care);
}

static void the_default_is_to_ask(void)
{
    Settings settings = settings_defaults();
    CHECK_EQUAL(PLUG_MODE_ASK, plug_mode_saved(&settings));
}

static void full_once_care_without_saved_battery_care_marks_charge_and_play(void)
{
    PlugChoices choices = plug_modes_choices((PlugState){.place = PLUG_PLACE_SWITCH,
                                                         .saved = PLUG_MODE_ASK,
                                                         .care = PLUG_CARE_FULL_ONCE,
                                                         .battery = CHARGED});
    CHECK(choices.marked != PLUG_NOT_MARKED);
    CHECK_EQUAL(PLUG_MODE_CHARGE, choices.modes[choices.marked]);
    CHECK_EQUAL(choices.marked, choices.cursor);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(full_once_care_without_saved_battery_care_marks_charge_and_play),
        TEST_CASE(the_prompt_puts_connect_to_computer_first_and_highlights_it),
        TEST_CASE(switching_later_highlights_and_marks_the_mode_in_use),
        TEST_CASE(without_a_cable_usb_power_is_not_offered_and_nothing_is_marked),
        TEST_CASE(an_always_answer_adds_ask_every_time_last_without_taking_focus),
        TEST_CASE(battery_care_offers_a_full_charge_this_time_while_a_cable_is_in),
        TEST_CASE(settings_offer_ask_and_every_mode_with_the_saved_one_marked),
        TEST_CASE(a_low_battery_explains_that_usb_power_charges_first),
        TEST_CASE(every_mode_has_one_name_one_line_and_one_icon),
        TEST_CASE(the_saved_mode_round_trips_through_the_settings),
        TEST_CASE(play_on_usb_power_is_charge_only_with_charging_held_off),
        TEST_CASE(the_default_is_to_ask),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
