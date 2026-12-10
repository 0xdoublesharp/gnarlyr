#include "plug_modes.h"

static const uint8_t SWITCH_ORDER[] = {PLUG_MODE_COMPUTER, PLUG_MODE_CHARGE, PLUG_MODE_USB_POWER,
                                       PLUG_MODE_DAC};
static const StringId NAMES[PLUG_MODE_COUNT] = {
    STR_PLUG_ASK, STR_PLUG_COMPUTER, STR_PLUG_CHARGE_PLAY, STR_PLUG_RUN_USB,
    STR_PLUG_DAC, STR_PLUG_CARE_80,  STR_PLUG_FULL_ONCE};
static const StringId LINES[PLUG_MODE_COUNT] = {
    STR_PLUG_ASK_LINE, STR_PLUG_COMPUTER_LINE, STR_PLUG_CHARGE_PLAY_LINE, STR_PLUG_RUN_USB_LINE,
    STR_PLUG_DAC_LINE, STR_PLUG_CARE_80_LINE,  STR_PLUG_FULL_ONCE_LINE};
static const uint8_t ICONS[PLUG_MODE_COUNT] = {ICON_USB,     ICON_COMPUTER, ICON_BOLT, ICON_PLUG,
                                               ICON_SPEAKER, ICON_BOLT,     ICON_BOLT};
static const uint8_t SAVED_BY_ANSWER[USB_CONNECT_COUNT] = {PLUG_MODE_ASK, PLUG_MODE_COMPUTER,
                                                           PLUG_MODE_CHARGE, PLUG_MODE_DAC};
static const uint8_t ANSWER_BY_MODE[PLUG_MODE_COUNT] = {
    USB_CONNECT_ASK, USB_CONNECT_STORAGE, USB_CONNECT_CHARGE, USB_CONNECT_CHARGE,
    USB_CONNECT_DAC, USB_CONNECT_CHARGE,  USB_CONNECT_CHARGE};

static void add(PlugChoices *choices, PlugMode mode)
{
    choices->modes[choices->count++] = (uint8_t)mode;
}

static uint8_t row_of(const PlugChoices *choices, PlugMode mode)
{
    for (uint8_t row = 0; row < choices->count; row++) {
        if (choices->modes[row] == mode) {
            return row;
        }
    }
    return PLUG_NOT_MARKED;
}

static PlugMode in_use(PlugState state)
{
    return state.care == PLUG_CARE_USB ? PLUG_MODE_USB_POWER
           : state.care == PLUG_CARE_FULL_ONCE && state.saved == PLUG_MODE_CHARGE_80
               ? PLUG_MODE_FULL_ONCE
               : PLUG_MODE_CHARGE;
}

PlugChoices plug_modes_choices(PlugState state)
{
    PlugChoices choices = {0};
    bool settings = state.place == PLUG_PLACE_SETTINGS;
    if (settings) {
        add(&choices, PLUG_MODE_ASK);
    }
    for (int index = 0; index < (int)sizeof SWITCH_ORDER; index++) {
        PlugMode mode = (PlugMode)SWITCH_ORDER[index];
        if (mode != PLUG_MODE_USB_POWER ||
            (BOARD_POWER_HAS_USB_SUPPLY_CONTROL && (settings || state.battery.usb_power))) {
            add(&choices, mode);
        }
        if (BOARD_POWER_HAS_USB_SUPPLY_CONTROL && mode == PLUG_MODE_CHARGE && !settings &&
            state.saved == PLUG_MODE_CHARGE_80 && state.battery.usb_power) {
            add(&choices, PLUG_MODE_FULL_ONCE);
        }
    }
    if (settings) {
        if (BOARD_POWER_HAS_USB_SUPPLY_CONTROL) {
            add(&choices, PLUG_MODE_CHARGE_80);
        }
    } else if (state.saved != PLUG_MODE_ASK) {
        add(&choices, PLUG_MODE_ASK);
    }
    PlugMode current = settings ? state.saved : in_use(state);
    bool prompt = state.place == PLUG_PLACE_PROMPT;
    choices.marked = settings || (state.battery.usb_power && !prompt) ? row_of(&choices, current)
                                                                      : PLUG_NOT_MARKED;
    choices.cursor = choices.marked == PLUG_NOT_MARKED ? 0 : choices.marked;
    return choices;
}

bool plug_modes_battery_ready(HalBattery battery)
{
    return battery.known && battery.millivolts >= PLUG_SAFE_MILLIVOLTS;
}

StringId plug_mode_name(PlugMode mode)
{
    return NAMES[mode];
}

StringId plug_mode_line(PlugMode mode, HalBattery battery)
{
    if (mode == PLUG_MODE_USB_POWER && battery.usb_power && !plug_modes_battery_ready(battery)) {
        return STR_PLUG_LOW_LINE;
    }
    return LINES[mode];
}

IconId plug_mode_icon(PlugMode mode)
{
    return (IconId)ICONS[mode];
}

PlugMode plug_mode_saved(const Settings *settings)
{
    if (BOARD_POWER_HAS_USB_SUPPLY_CONTROL && settings->battery_care == PLUG_CARE_USB) {
        return PLUG_MODE_USB_POWER;
    }
    return BOARD_POWER_HAS_USB_SUPPLY_CONTROL && settings->battery_care == PLUG_CARE_80
               ? PLUG_MODE_CHARGE_80
               : (PlugMode)SAVED_BY_ANSWER[settings->usb_connect];
}

void plug_mode_save(Settings *settings, PlugMode mode)
{
    settings->usb_connect = (UsbConnect)ANSWER_BY_MODE[mode];
    settings->battery_care = mode == PLUG_MODE_USB_POWER   ? PLUG_CARE_USB
                             : mode == PLUG_MODE_CHARGE_80 ? PLUG_CARE_80
                                                           : PLUG_CARE_FULL;
}
