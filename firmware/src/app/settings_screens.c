#include "settings_screens.h"
#include "app/app.h"
#include "audio_settings.h"
#include "battery_model.h"
#include "missing_fonts.h"
#include "settings_actions.h"

#include <stddef.h>
#include <string.h>

#include "core/deadline.h"
#include "core/i18n.h"
#include "core/string_builder.h"
#include "default_theme.h"
#include "hal/audio.h"
#include "hal/clock.h"
#include "hal/input.h"
#include "hal/power.h"
#include "hal/system.h"

enum {
    MILLISECONDS_PER_MINUTE = 60000,
    SAFE_VOLUME_OPTION_COUNT = SETTINGS_SAFE_VOLUME_OPTIONS,
    SAFE_VOLUME_STEP = 6,
    SAFE_VOLUME_TEXT_CAPACITY = 4,
    MODE_ROW_FIRST = PLUG_MODE_COMPUTER,
    MODE_ROW_COUNT = PLUG_MODE_CHARGE_80 - MODE_ROW_FIRST,
    ALWAYS_CAPACITY = 64
};

enum {
    CHOICE_SHUFFLE = 0,
    CHOICE_REPEAT = 1,
    CHOICE_SLEEP_TIMER = 2,
    CHOICE_AUTO_OFF = 3,
    CHOICE_SCREEN_TIMEOUT = 4,
    CHOICE_CLOCK_FORMAT = 5,
    CHOICE_BRIGHTNESS = 6,
    CHOICE_ACCENT = 7,
    CHOICE_TEXT_SIZE = 8,
    CHOICE_ORIENTATION = 9,
    CHOICE_GAIN = 11,
    CHOICE_DAC_FILTER = 12,
    CHOICE_OUTPUT = 13,
    CHOICE_EQUALIZER = 14,
    CHOICE_REPLAY_GAIN = 15,
    CHOICE_PREVENT_CLIPPING = 16,
    CHOICE_START_SCREEN = 17,
    CHOICE_THEME = 19,
    CHOICE_PLAYBACK_SPEED = 21,
    CHOICE_REWIND_ON_RESUME = 22,
    CHOICE_SAFE_START_VOLUME = 23,
    CHOICE_TRANSITIONS = 24,
    CHOICE_TRANSITION_LENGTH = 25,
    CHOICE_USB_ANSWER = 26,
    CHOICE_POWER_ON = 27,
    CHOICE_SKIP_SILENCE = 28,
    CHOICE_SPEECH_BOOST = 29,
    CHOICE_CROSSFEED = 30,
    CHOICE_STATUS_VOLUME = SETTINGS_MAIN_CHOICE_COUNT,
    CHOICE_STATUS_REPEAT = SETTINGS_MAIN_CHOICE_COUNT + 1,
    CHOICE_STATUS_POSITION = SETTINGS_MAIN_CHOICE_COUNT + 2,
    CHOICE_BATTERY_STYLE = SETTINGS_MAIN_CHOICE_COUNT + 3,
    CHOICE_STATUS_LAYOUT = SETTINGS_MAIN_CHOICE_COUNT + 4,
    CHOICE_STANDBY_ENABLED = SETTINGS_STANDBY_CHOICE,
    CHOICE_STANDBY_TIMEOUT = SETTINGS_STANDBY_CHOICE + 1,
    CHOICE_STARTUP_ANIMATION = SETTINGS_STANDBY_CHOICE + 2
};

#define SETTING_BOOL(member)                                                                       \
    {.offset = (uint16_t)offsetof(Settings, member), .kind = SETTING_FIELD_BOOL}
#define SETTING_U8(member)                                                                         \
    {.offset = (uint16_t)offsetof(Settings, member), .kind = SETTING_FIELD_U8}
#define SETTING_BIT(member, bit)                                                                   \
    {.offset = (uint16_t)offsetof(Settings, member), .kind = SETTING_FIELD_BIT, .mask = (bit)}
#define SETTING_ENUM(member)                                                                       \
    {.offset = (uint16_t)offsetof(Settings, member),                                               \
     .kind = sizeof(((Settings *)0)->member) == 1   ? SETTING_FIELD_U8                             \
             : sizeof(((Settings *)0)->member) == 2 ? SETTING_FIELD_U16                            \
                                                    : SETTING_FIELD_U32}

_Static_assert(sizeof(AccentColor) == 1 || sizeof(AccentColor) == 2 || sizeof(AccentColor) == 4,
               "enum field size supported");

static const StringId AUTO_OFF_OPTIONS[AUTO_OFF_OPTION_COUNT] = {STR_OFF, STR_MINUTES_1,
                                                                 STR_MINUTES_5, STR_MINUTES_10};
static const StringId TIMEOUT_OPTIONS[SCREEN_TIMEOUT_OPTION_COUNT] = {
    STR_SECONDS_10, STR_SECONDS_20, STR_SECONDS_30, STR_MINUTES_1,
    STR_MINUTES_2,  STR_MINUTES_5,  STR_NEVER};
static const StringId CLOCK_FORMAT_OPTIONS[] = {STR_CLOCK_12H, STR_CLOCK_24H};
static const StringId POWER_ON_OPTIONS[] = {STR_POWER_ON_HOLD, STR_POWER_ON_PRESS};
static const StringId ACCENT_OPTIONS[ACCENT_COLOR_COUNT] = {
    STR_COLOR_BLUE, STR_COLOR_RED,    STR_COLOR_ORANGE, STR_COLOR_GREEN,
    STR_COLOR_TEAL, STR_COLOR_PURPLE, STR_COLOR_PINK,   STR_COLOR_GRAPHITE};
static const StringId THEME_OPTIONS[APPEARANCE_THEME_COUNT] = {
    STR_THEME_GRAPHITE, STR_THEME_NEON_NOIR,  STR_THEME_SUNSET, STR_THEME_SEA_GLASS,
    STR_THEME_CLASSIC,  STR_THEME_INSTRUMENT, STR_THEME_SLEEVE,
};
static const StringId TEXT_SIZE_OPTIONS[TEXT_SIZE_COUNT] = {STR_SIZE_SMALL, STR_SIZE_MEDIUM,
                                                            STR_SIZE_LARGE};
static const StringId ORIENTATION_OPTIONS[ORIENTATION_COUNT] = {
    STR_LANDSCAPE, STR_LANDSCAPE_FLIPPED, STR_PORTRAIT, STR_PORTRAIT_FLIPPED};
static const StringId GAIN_OPTIONS[GAIN_LEVEL_COUNT] = {STR_GAIN_LOW, STR_GAIN_MEDIUM,
                                                        STR_GAIN_HIGH};
static const StringId FILTER_OPTIONS[DAC_FILTER_COUNT] = {
    STR_FILTER_FAST_LOW_LATENCY, STR_FILTER_FAST_PHASE_COMPENSATED, STR_FILTER_SLOW_LOW_LATENCY,
    STR_FILTER_SLOW_PHASE_COMPENSATED, STR_FILTER_NON_OVERSAMPLING};
static const StringId OUTPUT_OPTIONS[OUTPUT_JACK_COUNT] = {STR_OUTPUT_AUTO, STR_JACK_35,
                                                           STR_JACK_44};
static const StringId OUTPUT_MESSAGES[OUTPUT_JACK_COUNT] = {STR_OUTPUT_FOLLOWS, STR_OUTPUT_USING_35,
                                                            STR_OUTPUT_USING_44};
static const StringId PREFERRED_OUTPUT_OPTIONS[] = {STR_RECAP_WIRED, STR_BLUETOOTH};
static const StringId START_OPTIONS[START_SCREEN_COUNT] = {
    STR_START_MAIN_MENU, STR_NOW_PLAYING, STR_ALBUMS,    STR_ARTISTS,
    STR_FAVORITES,       STR_PLAYLISTS,   STR_COVER_FLOW};
#if !BOARD_INPUT_HAS_WHEEL
static const StringId HOLD_BACK_OPTIONS[] = {STR_START_MAIN_MENU, STR_START_SCREEN};
#endif
static const StringId SCREEN_TRANSITION_OPTIONS[SCREEN_TRANSITION_COUNT] = {
    STR_SCREEN_SLIDE_HORIZONTAL, STR_SCREEN_SLIDE_VERTICAL, STR_SCREEN_WIPE, STR_SCREEN_FADE,
    STR_OFF};
static const StringId USB_ANSWER_OPTIONS[PLUG_SAVED_MODE_COUNT] = {
    STR_PLUG_ASK,     STR_PLUG_COMPUTER, STR_PLUG_CHARGE_PLAY,
    STR_PLUG_RUN_USB, STR_PLUG_DAC,      STR_PLUG_CARE_80};
static const StringId *const USB_MODE_OPTIONS = USB_ANSWER_OPTIONS + MODE_ROW_FIRST;
static const StringId PREAMP_OPTIONS[REPLAY_GAIN_PREAMP_COUNT] = {
    STR_DB_MINUS_6, STR_DB_MINUS_3, STR_DB_0, STR_DB_PLUS_3, STR_DB_PLUS_6, STR_DB_PLUS_9};
static const StringId UNTAGGED_OPTIONS[REPLAY_GAIN_UNTAGGED_COUNT] = {
    STR_DB_0, STR_DB_MINUS_3, STR_DB_MINUS_6, STR_DB_MINUS_9, STR_DB_MINUS_12};
static const StringId REPLAY_GAIN_OPTIONS[REPLAY_GAIN_MODE_COUNT] = {
    STR_OFF, STR_REPLAY_GAIN_TRACK, STR_REPLAY_GAIN_ALBUM, STR_REPLAY_GAIN_AUTO};
static const StringId OFF_ON_OPTIONS[] = {STR_OFF, STR_ON};
static const StringId BATTERY_READOUT_OPTIONS[] = {STR_OFF, STR_BATTERY_READOUT_PERCENT,
                                                   STR_BATTERY_READOUT_TIME};
static const StringId STATUS_LAYOUT_OPTIONS[] = {STR_STATUS_STANDARD, STR_STATUS_COMPACT};
static const StringId BATTERY_STYLE_OPTIONS[] = {STR_BATTERY_SOLID, STR_BATTERY_SEGMENTED};
static const StringId INTENSITY_OPTIONS[] = {STR_OFF, STR_CROSSFEED_LOW, STR_CROSSFEED_MEDIUM,
                                             STR_CROSSFEED_HIGH};
static const StringId STANDBY_OPTIONS[] = {STR_MINUTES_30, STR_STANDBY_HOURS_2,
                                           STR_STANDBY_HOURS_8};
static const StringId GENRE_VIEW_OPTIONS[] = {STR_ALBUMS, STR_ARTISTS};
static const StringId COVER_DIRECTION_OPTIONS[] = {STR_TOP_TO_BOTTOM, STR_LEFT_TO_RIGHT};
enum {
    VOLUME_STEPS_LARGE,
    VOLUME_STEPS_NORMAL,
    VOLUME_STEPS_FINE,
    VOLUME_STEPS_COUNT
};
static const StringId VOLUME_STEPS_OPTIONS[VOLUME_STEPS_COUNT] = {
    STR_SIZE_LARGE, STR_ABOUT_TAPS_NORMAL, STR_VOLUME_FINE};
static const StringId TRANSITION_OPTIONS[] = {STR_OFF, STR_TRANSITION_FADE};
static const StringId TRANSITION_LENGTH_OPTIONS[] = {
    STR_SECONDS_0_5, STR_SECONDS_1, STR_SECONDS_1_5, STR_SECONDS_2,
    STR_SECONDS_3,   STR_SECONDS_4, STR_SECONDS_6};
static const uint8_t TRANSITION_TENTHS[] = {5, 10, 15, 20, 30, 40, 60};
static const char *const SAFE_VOLUME_LEVELS[SAFE_VOLUME_OPTION_COUNT] = {"",   "12", "18",
                                                                         "24", "30", "36"};

static const Settings *settings_of(const void *context)
{
    const SettingsContext *settings = context;
    return &settings->store->settings;
}

static int read_setting_field(const Settings *settings, SettingField field)
{
    const uint8_t *bytes = (const uint8_t *)settings + field.offset;
    switch (field.kind) {
    case SETTING_FIELD_BOOL: {
        bool value;
        memcpy(&value, bytes, sizeof value);
        return value ? 1 : 0;
    }
    case SETTING_FIELD_U8:
        return *bytes;
    case SETTING_FIELD_U16: {
        uint16_t value;
        memcpy(&value, bytes, sizeof value);
        return value;
    }
    case SETTING_FIELD_U32: {
        uint32_t value;
        memcpy(&value, bytes, sizeof value);
        return (int)value;
    }
    case SETTING_FIELD_BIT:
        return (*bytes & field.mask) != 0 ? 1 : 0;
    default:
        return 0;
    }
}

static void write_setting_field(Settings *settings, SettingField field, int index)
{
    uint8_t *bytes = (uint8_t *)settings + field.offset;
    switch (field.kind) {
    case SETTING_FIELD_BOOL: {
        bool value = index != 0;
        memcpy(bytes, &value, sizeof value);
        break;
    }
    case SETTING_FIELD_U8:
        *bytes = (uint8_t)index;
        break;
    case SETTING_FIELD_U16: {
        uint16_t value = (uint16_t)index;
        memcpy(bytes, &value, sizeof value);
        break;
    }
    case SETTING_FIELD_U32: {
        uint32_t value = (uint32_t)index;
        memcpy(bytes, &value, sizeof value);
        break;
    }
    case SETTING_FIELD_BIT:
        *bytes = (uint8_t)((*bytes & ~field.mask) | (index != 0 ? field.mask : 0));
        break;
    default:
        break;
    }
}

static int choice_current(const SettingChoice *choice, const SettingsContext *context)
{
    if (choice->current != NULL) {
        return choice->current(context);
    }
    return read_setting_field(settings_of(context), choice->field);
}

__attribute__((noinline)) static bool publish_setting(SettingsContext *context, SettingField field,
                                                      int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    write_setting_field(&next, field, index);
    return settings_action_publish(context, &next);
}

static void choice_choose(const SettingChoice *choice, SettingsContext *context, int index)
{
    if (choice->choose != NULL) {
        choice->choose(context, index);
        return;
    }
    publish_setting(context, choice->field, index);
}

static const SettingChoice CHOICES[SETTINGS_CHOICE_COUNT];

static const SettingChoice *choice_of(const void *entry)
{
    return &CHOICES[*(const uint8_t *)entry];
}

static SettingsScreens *owner_of(const void *entry)
{
    uintptr_t first = (uintptr_t)entry - *(const uint8_t *)entry;
    return (SettingsScreens *)(first - offsetof(SettingsScreens, entries));
}

static int entry_current(const void *context)
{
    return choice_current(choice_of(context), &owner_of(context)->context);
}

static void entry_choose(void *context, int index)
{
    choice_choose(choice_of(context), &owner_of(context)->context, index);
}

static int current_preferred_output(const void *context)
{
    const SettingsContext *settings = context;
    return settings->bluetooth != NULL && settings->bluetooth->link->saved.prefer_bluetooth;
}

static void choose_preferred_output(void *context, int index)
{
    SettingsContext *settings = context;
    if (settings->bluetooth == NULL) {
        return;
    }
    BluetoothLink *link = settings->bluetooth->link;
    BluetoothSaved next = link->saved;
    next.prefer_bluetooth = index != 0;
    if (next.prefer_bluetooth == link->saved.prefer_bluetooth) {
        return;
    }
    if (bluetooth_store_save(&next)) {
        link->saved.prefer_bluetooth = next.prefer_bluetooth;
    } else {
        toast_show(settings->toast, i18n_text(STR_SETTINGS_NOT_SAVED), hal_clock_milliseconds());
    }
}

static bool publish_hardware(SettingsContext *context, const Settings *next)
{
    if (!settings_action_publish(context, next)) {
        return false;
    }
    settings_store_apply_hardware(next);
    return true;
}

static void report(SettingsContext *context, AudioSettingsResult result, StringId not_applied)
{
    if (result != AUDIO_SETTINGS_SAVED) {
        toast_show(
            context->toast,
            i18n_text(result == AUDIO_SETTINGS_NOT_SAVED ? STR_SETTINGS_NOT_SAVED : not_applied),
            hal_clock_milliseconds());
    }
}

static void choose_timeout(void *context, int index)
{
    SettingsContext *settings = context;
    if (publish_setting(settings, (SettingField)SETTING_U8(screen_timeout), index)) {
        power_policy_set_timeout(settings->power,
                                 settings_screen_timeout_ms(settings_of(settings)));
    }
}

static void choose_auto_off(void *context, int index)
{
    SettingsContext *settings = context;
    if (publish_setting(settings, (SettingField)SETTING_U8(auto_off), index)) {
        power_policy_set_auto_off(settings->power, settings_auto_off_ms(settings_of(settings)),
                                  hal_clock_milliseconds());
    }
}

static int current_brightness(const void *context)
{
    return settings_of(context)->brightness - SETTINGS_BRIGHTNESS_MIN;
}

static void choose_brightness(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    next.brightness = (uint8_t)(index + SETTINGS_BRIGHTNESS_MIN);
    publish_hardware(context, &next);
}

static const char *describe_brightness(const void *context, int current)
{
    (void)context;
    return SETTINGS_ACTION_BRIGHTNESS_LABELS[current];
}

static void extend_brightness(SettingsScreens *screens, ChoiceConfig *config)
{
    (void)screens;
    config->options = SETTINGS_ACTION_BRIGHTNESS_LABELS;
    config->option_ids = NULL;
}

static int current_orientation(const void *context)
{
    const SettingsContext *settings = context;
    return orientation_row(settings_of(settings)->orientation);
}

static void choose_orientation(void *context, int index)
{
    SettingsContext *settings = context;
    Orientation orientation = orientation_at(index);
    if (publish_setting(settings, (SettingField)SETTING_ENUM(orientation), (int)orientation)) {
        default_theme_set_orientation(settings->theme, orientation);
    }
}

static int current_language(const void *context)
{
    const SettingsContext *settings = context;
    return language_list_find(settings->languages, i18n_code());
}

static void choose_language(void *context, int index)
{
    SettingsContext *settings = context;
    if (settings->languages->from_file[index] &&
        !language_file_sound(settings->languages->codes[index])) {
        toast_show(settings->toast, i18n_text(STR_LANGUAGE_FAILED), hal_clock_milliseconds());
        return;
    }
    Settings next;
    settings_action_candidate(settings, &next);
    StringBuilder code = string_builder_make(next.language, sizeof next.language);
    string_builder_append(&code, settings->languages->codes[index]);
    if (settings_action_publish(settings, &next) && settings->language_requested != NULL) {
        *settings->language_requested = true;
    }
}

static const char *describe_language(const void *context, int current)
{
    (void)context;
    (void)current;
    return i18n_text(STR_LANGUAGE_NAME);
}

static const char *describe_current_language(const void *context)
{
    (void)context;
    return i18n_text(STR_LANGUAGE_NAME);
}

static void list_languages(SettingsScreens *screens);

#ifdef ECHO_DEVICE_OVERLAYS
static LanguageList language_choices;
static bool language_choices_ready;

void settings_screens_restore_languages(SettingsScreens *screens)
{
    if (!language_choices_ready) {
        list_languages(screens);
    }
}
#endif

static void list_languages(SettingsScreens *screens)
{
    language_list_for_picker(screens->context.languages, screens->theme);
#ifdef ECHO_DEVICE_OVERLAYS
    language_choices_ready = true;
#endif
}

static void extend_language(SettingsScreens *screens, ChoiceConfig *config)
{
    list_languages(screens);
    config->options = screens->context.languages->options;
    config->option_ids = NULL;
    config->option_count = screens->context.languages->count;
}

static int current_gain(const void *context)
{
    GainLevel gain = settings_of(context)->gain;
    return gain == GAIN_LOW ? 0 : GAIN_LEVEL_COUNT - (int)gain;
}

static void choose_gain(void *context, int index)
{
    SettingsContext *settings = context;
    GainLevel gain = index == 0 ? GAIN_LOW : (GainLevel)(GAIN_LEVEL_COUNT - index);
    report(settings, audio_settings_set_gain(settings->store, settings->player, gain),
           STR_GAIN_NOT_CHANGED);
}

static void choose_filter(void *context, int index)
{
    SettingsContext *settings = context;
    report(settings, audio_settings_set_filter(settings->store, settings->player, (DacFilter)index),
           STR_FILTER_NOT_CHANGED);
}

static void choose_output(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    SettingsContext *settings = context;
    next.output = (OutputJack)index;
    if (publish_hardware(settings, &next)) {
        toast_show(settings->toast, i18n_text(OUTPUT_MESSAGES[index]), hal_clock_milliseconds());
    }
}

static const char *describe_output(const void *context, int current)
{
    (void)context;
    HalAudioJack jack = hal_audio_jack();
    if (current != OUTPUT_AUTO || jack == HAL_AUDIO_JACK_NONE) {
        return i18n_text(OUTPUT_OPTIONS[current]);
    }
    return i18n_text(jack == HAL_AUDIO_JACK_BALANCED ? STR_OUTPUT_AUTO_44 : STR_OUTPUT_AUTO_35);
}

static void choose_equalizer(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    SettingsContext *settings = context;
    next.equalizer = (EqualizerPreset)index;
    if (publish_hardware(settings, &next)) {
        settings->store->equalizer_slot = -1;
    }
}

static const char *describe_equalizer(const void *context, int current)
{
    static const StringId slots[] = {STR_EQ_SLOT_1, STR_EQ_SLOT_2, STR_EQ_SLOT_3, STR_EQ_SLOT_4,
                                     STR_EQ_SLOT_5, STR_EQ_SLOT_6, STR_EQ_SLOT_7, STR_EQ_SLOT_8};
    const SettingsContext *settings = context;
    int slot = settings->store->equalizer_slot;
    if (current == EQUALIZER_PARAMETRIC && settings->store->parametric.description[0] != '\0') {
        return settings->store->parametric.description;
    }
    return slot >= 0 && slot < EQUALIZER_SLOT_COUNT ? i18n_text(slots[slot])
                                                    : i18n_text(EQUALIZER_PRESET_NAMES[current]);
}

static void plug_settings(Settings *saved, PlugMode mode, bool always)
{
    if (always) {
        plug_mode_save(saved, mode);
    }
    if (mode == PLUG_MODE_COMPUTER || mode == PLUG_MODE_DAC) {
        saved->usb_mode = mode == PLUG_MODE_DAC ? USB_MODE_DAC : USB_MODE_STORAGE;
    }
}

static void announce_always(SettingsContext *settings, PlugMode mode)
{
    StringBuilder text = string_builder_make(settings->message, sizeof settings->message);
    i18n_format_text(&text, STR_PLUG_ALWAYS, i18n_text(plug_mode_name(mode)));
    toast_show(settings->toast, settings->message, hal_clock_milliseconds());
}

static void ask_every_time(SettingsContext *settings)
{
    uint8_t care = hal_power_battery_care();
    if (care == PLUG_CARE_FULL_ONCE) {
        care = PLUG_CARE_FULL;
    }
    Settings next;
    settings_action_candidate(settings, &next);
    plug_mode_save(&next, PLUG_MODE_ASK);
    if (publish_hardware(settings, &next)) {
        hal_power_use_battery_care(care);
        toast_show(settings->toast, i18n_text(STR_PLUG_ASKS), hal_clock_milliseconds());
    }
}

static void charge_full_once(SettingsContext *settings)
{
    hal_power_use_battery_care(PLUG_CARE_FULL_ONCE);
    hal_system_request_usb_mode(HAL_USB_MODE_PLAYER);
    toast_show(settings->toast, i18n_text(STR_PLUG_FULL_ONCE_DONE), hal_clock_milliseconds());
}

static uint8_t charge_care(const SettingsContext *settings, PlugMode mode)
{
    if (mode == PLUG_MODE_USB_POWER) {
        return PLUG_CARE_USB;
    }
    return settings->store->settings.battery_care == PLUG_CARE_80 ? PLUG_CARE_80 : PLUG_CARE_FULL;
}

static void choose_plug_mode(SettingsContext *settings, PlugMode mode, bool always, bool prompt)
{
    if (mode == PLUG_MODE_ASK) {
        ask_every_time(settings);
        return;
    }
    if (mode == PLUG_MODE_FULL_ONCE) {
        charge_full_once(settings);
        return;
    }
    bool connects = mode == PLUG_MODE_COMPUTER || mode == PLUG_MODE_DAC;
    if (connects || always) {
        Settings next;
        settings_action_candidate(settings, &next);
        plug_settings(&next, mode, always);
        bool published = publish_hardware(settings, &next);
        if (!published && (always || !prompt)) {
            return;
        }
        if (published && connects && always) {
            hal_power_use_battery_care(next.battery_care);
        }
    }
    if (connects) {
        hal_system_request_usb_mode(mode == PLUG_MODE_DAC ? HAL_USB_MODE_DAC
                                                          : HAL_USB_MODE_STORAGE);
    } else {
        hal_power_use_battery_care(charge_care(settings, mode));
        hal_system_request_usb_mode(HAL_USB_MODE_PLAYER);
    }
    if (always) {
        announce_always(settings, mode);
    }
}

static void choose_prompt_mode(void *context, PlugMode mode, bool always)
{
    choose_plug_mode(context, mode, always, true);
}

static void choose_switch_mode(void *context, PlugMode mode, bool always)
{
    choose_plug_mode(context, mode, always, false);
}

static void choose_saved_plug_mode(void *context, PlugMode mode, bool always)
{
    Settings next;
    settings_action_candidate(context, &next);
    (void)always;
    plug_mode_save(&next, mode);
    if (publish_hardware(context, &next)) {
        hal_power_use_battery_care(next.battery_care);
    }
}

static int current_usb_mode(const void *context)
{
    (void)context;
    if (!hal_power_battery().usb_power) {
        return -1;
    }
    PlugMode mode =
        hal_power_battery_care() == PLUG_CARE_USB ? PLUG_MODE_USB_POWER : PLUG_MODE_CHARGE;
    return (int)mode - MODE_ROW_FIRST;
}

static void choose_usb_mode(void *context, int index)
{
    choose_switch_mode(context, (PlugMode)(index + MODE_ROW_FIRST), false);
}

static int current_usb_answer(const void *context)
{
    return (int)plug_mode_saved(settings_of(context));
}

static void choose_usb_answer(void *context, int index)
{
    choose_saved_plug_mode(context, (PlugMode)index, false);
}

#if BOARD_POWER_HAS_USB_SUPPLY_CONTROL
static int current_battery_care(const void *context)
{
    return settings_of(context)->battery_care == PLUG_CARE_80;
}

static void choose_battery_care(void *context, int index)
{
    if (index == 0 && settings_of(context)->battery_care != PLUG_CARE_80) {
        return;
    }
    choose_saved_plug_mode(context, index != 0 ? PLUG_MODE_CHARGE_80 : PLUG_MODE_CHARGE, false);
}
#endif

static void choose_prevent_clipping(void *context, int index)
{
    SettingsContext *settings = context;
    if (publish_setting(settings, (SettingField)SETTING_BOOL(replay_gain.prevent_clipping),
                        index)) {
        const Settings *saved = settings_of(settings);
        player_set_replay_gain(settings->player, saved->replay_gain);
    }
}

static int current_preamp(const void *context)
{
    return settings_of(context)->replay_gain.preamp - REPLAY_GAIN_PREAMP_MIN;
}

static void choose_preamp(void *context, int index)
{
    SettingsContext *settings = context;
    Settings next;
    settings_action_candidate(settings, &next);
    next.replay_gain.preamp = (int8_t)(index + REPLAY_GAIN_PREAMP_MIN);
    if (settings_action_publish(settings, &next)) {
        player_set_replay_gain(settings->player, next.replay_gain);
    }
}

static void choose_untagged(void *context, int index)
{
    SettingsContext *settings = context;
    if (publish_setting(settings, (SettingField)SETTING_U8(replay_gain.untagged), index)) {
        player_set_replay_gain(settings->player, settings_of(settings)->replay_gain);
    }
}

static int current_battery_readout(const void *context)
{
    const SettingsContext *settings = context;
    return settings->store->settings.battery_percent ? 1 + settings->store->battery.show_time : 0;
}

static bool save_battery_model(SettingsContext *settings)
{
    if (battery_model_save(&settings->store->battery)) {
        return true;
    }
    toast_show(settings->toast, i18n_text(STR_SETTINGS_NOT_SAVED), hal_clock_milliseconds());
    return false;
}

static void choose_battery_readout(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    SettingsContext *settings = context;
    next.battery_percent = index != 0;
    if (!settings_action_publish(settings, &next)) {
        return;
    }
    BatteryEstimate *estimate = &settings->store->battery;
    estimate->dirty |= estimate->show_time != (index == 2);
    estimate->show_time = index == 2;
    save_battery_model(settings);
}

static const char *battery_time_value(const void *context)
{
    const SettingsScreens *screens = context;
    HalBattery battery = hal_power_battery();
    if (battery.usb_power) {
        return i18n_text(battery.charge_disabled ? STR_CHARGE_DISABLED
                         : battery.charge_idle   ? STR_CHARGING_SLOWLY
                         : battery.charging      ? STR_CHARGING
                                                 : STR_POWER_USB);
    }
    uint16_t minutes = screens->context.store->battery.shown_minutes;
    if (!battery.known || minutes == 0) {
        return i18n_text(STR_BATTERY_LEARNING);
    }
    static char value[SETTINGS_MESSAGE_CAPACITY];
    StringBuilder message = string_builder_make(value, sizeof value);
    if (minutes >= 60) {
        i18n_format_counts(&message, STR_BATTERY_ABOUT_HOURS, minutes / 60, minutes % 60);
    } else {
        i18n_format_counts(&message, STR_BATTERY_ABOUT_MINUTES, minutes, 0);
    }
    return message.buffer;
}

static int keep_battery_estimate(const void *context)
{
    (void)context;
    return 0;
}

static void choose_battery_reset(void *context, int index)
{
    if (index == 0) {
        return;
    }
    SettingsContext *settings = context;
    BatteryEstimate *estimate = &settings->store->battery;
    *estimate = (BatteryEstimate){.show_time = estimate->show_time,
                                  .loaded = estimate->loaded,
                                  .on_usb = estimate->on_usb,
                                  .usb_start_ms = estimate->usb_start_ms,
                                  .dirty = true};
    if (save_battery_model(settings)) {
        toast_show(settings->toast, i18n_text(STR_BATTERY_ESTIMATE_RESET),
                   hal_clock_milliseconds());
    }
}

static ScreenAction choose_battery_time(void *context)
{
    static const StringId OPTIONS[] = {STR_BATTERY_KEEP, STR_BATTERY_RESET_ESTIMATE};
    SettingsScreens *screens = context;
    screens->choice_preview = STRING_COUNT;
    ChoiceConfig config = {.title = i18n_text(STR_BATTERY_TIME),
                           .option_ids = OPTIONS,
                           .option_count = 2,
                           .current = keep_battery_estimate,
                           .choose = choose_battery_reset,
                           .context = &screens->context,
                           .theme = screens->theme};
    return screen_action_push(choice_screen_init(&screens->choice, config));
}

static void choose_rewind(void *context, int index)
{
    SettingsContext *settings = context;
    if (publish_setting(settings, (SettingField)SETTING_BOOL(rewind_on_resume), index)) {
        player_set_rewind(settings->player, index != 0);
    }
}

static int current_safe_volume(const void *context)
{
    const Settings *settings = settings_of(context);
    int option = (settings->safe_start_volume_level + SAFE_VOLUME_STEP / 2) / SAFE_VOLUME_STEP - 1;
    option = option < 1 ? 1 : option;
    option = option < SAFE_VOLUME_OPTION_COUNT ? option : SAFE_VOLUME_OPTION_COUNT - 1;
    return settings->safe_start_volume ? option : 0;
}

static void choose_safe_volume(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    next.safe_start_volume = index != 0;
    if (index != 0) {
        next.safe_start_volume_level = (uint8_t)((index + 1) * SAFE_VOLUME_STEP);
    }
    settings_action_publish(context, &next);
}

static const char *describe_safe_volume(const void *context, int current)
{
    static char text[SAFE_VOLUME_TEXT_CAPACITY];
    if (current == 0) {
        return i18n_text(STR_OFF);
    }
    StringBuilder level = string_builder_make(text, sizeof text);
    string_builder_append_unsigned(&level, settings_of(context)->safe_start_volume_level);
    return text;
}

static void extend_safe_volume(SettingsScreens *screens, ChoiceConfig *config)
{
    screens->safe_volume_options[0] = i18n_text(STR_OFF);
    for (int index = 1; index < SAFE_VOLUME_OPTION_COUNT; index++) {
        screens->safe_volume_options[index] = SAFE_VOLUME_LEVELS[index];
    }
    config->options = screens->safe_volume_options;
    config->option_ids = NULL;
}

static int current_transition_length(const void *context)
{
    uint8_t tenths = settings_of(context)->transition_tenths;
    int chosen = 0;
    for (int index = 1; index < (int)sizeof TRANSITION_TENTHS; index++) {
        chosen = TRANSITION_TENTHS[index] <= tenths ? index : chosen;
    }
    return chosen;
}

static void choose_transition_length(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    SettingsContext *settings = context;
    next.transition_tenths = TRANSITION_TENTHS[index];
    if (settings_action_publish(settings, &next)) {
        player_set_transitions(settings->player, next.track_transition != TRACK_TRANSITION_OFF,
                               next.transition_tenths);
    }
}

static bool replay_gain_on(const void *context)
{
    return settings_of(context)->replay_gain.mode != REPLAY_GAIN_OFF;
}

static bool accent_shown(const void *context)
{
    const SettingsContext *settings = context;
    return settings->theme != NULL ? settings->theme->appearance == APPEARANCE_GRAPHITE
                                   : settings_of(context)->appearance == APPEARANCE_GRAPHITE;
}

static bool cover_direction_shown(const void *context)
{
    return orientation_is_portrait(settings_of(context)->orientation);
}

static bool transition_length_shown(const void *context)
{
    return settings_action_current_transition(context) != 0;
}

static bool standby_timeout_shown(const void *context)
{
    return settings_of(context)->standby_enabled;
}

static int current_volume_steps(const void *context)
{
    const Settings *settings = settings_of(context);
    return settings->large_volume  ? VOLUME_STEPS_LARGE
           : settings->fine_volume ? VOLUME_STEPS_FINE
                                   : VOLUME_STEPS_NORMAL;
}

static void choose_volume_steps(void *context, int index)
{
    SettingsContext *settings = context;
    Settings next;
    settings_action_candidate(settings, &next);
    next.fine_volume = index == VOLUME_STEPS_FINE;
    next.large_volume = index == VOLUME_STEPS_LARGE;
    if (settings_action_publish(settings, &next) && !next.fine_volume) {
        player_set_volume(settings->player, PLAYER_OUTPUT_WIRED, next.volume);
    }
}

static int current_auto_scan(const void *context)
{
    return !settings_of(context)->manual_scan;
}

static void choose_auto_scan(void *context, int index)
{
    SettingsContext *settings = context;
    Settings next;
    settings_action_candidate(settings, &next);
    next.manual_scan = index == 0;
    settings_action_publish(settings, &next);
}

static const SettingChoice CHOICES[SETTINGS_CHOICE_COUNT] = {
    [CHOICE_SHUFFLE] = {.title = STR_SHUFFLE,
                        .option_count = SHUFFLE_MODE_COUNT,
                        .options = SETTINGS_ACTION_SHUFFLE_LABELS,
                        .current = settings_action_current_shuffle,
                        .choose = settings_action_choose_shuffle},
    [CHOICE_REPEAT] = {.title = STR_REPEAT,
                       .option_count = REPEAT_MODE_COUNT,
                       .options = SETTINGS_ACTION_REPEAT_LABELS,
                       .current = settings_action_current_repeat,
                       .choose = settings_action_choose_repeat},
    [CHOICE_SLEEP_TIMER] = {.title = STR_SLEEP_TIMER,
                            .option_count = SLEEP_TIMER_OPTION_COUNT,
                            .options = SETTINGS_ACTION_SLEEP_LABELS,
                            .current = settings_action_current_sleep,
                            .choose = settings_action_choose_sleep},
    [CHOICE_AUTO_OFF] = {.title = STR_AUTO_OFF,
                         .field = SETTING_U8(auto_off),
                         .option_count = AUTO_OFF_OPTION_COUNT,
                         .options = AUTO_OFF_OPTIONS,
                         .choose = choose_auto_off},
    [CHOICE_SCREEN_TIMEOUT] = {.title = STR_SCREEN_TIMEOUT,
                               .field = SETTING_U8(screen_timeout),
                               .option_count = SCREEN_TIMEOUT_OPTION_COUNT,
                               .options = TIMEOUT_OPTIONS,
                               .choose = choose_timeout},
    [CHOICE_CLOCK_FORMAT] = {.title = STR_CLOCK_FORMAT,
                             .field = SETTING_BOOL(clock_24h),
                             .option_count = 2,
                             .options = CLOCK_FORMAT_OPTIONS},
    [CHOICE_BRIGHTNESS] = {.title = STR_BRIGHTNESS,
                           .option_count = SETTINGS_BRIGHTNESS_OPTIONS,
                           .current = current_brightness,
                           .choose = choose_brightness},
    [CHOICE_ACCENT] = {.title = STR_COLOR,
                       .field = SETTING_ENUM(accent),
                       .option_count = ACCENT_COLOR_COUNT,
                       .options = ACCENT_OPTIONS},
    [CHOICE_TEXT_SIZE] = {.title = STR_TEXT_SIZE,
                          .field = SETTING_ENUM(text_size),
                          .option_count = TEXT_SIZE_COUNT,
                          .options = TEXT_SIZE_OPTIONS},
    [CHOICE_ORIENTATION] = {.title = STR_ORIENTATION,
                            .field = SETTING_ENUM(orientation),
                            .option_count = ORIENTATION_COUNT,
                            .options = ORIENTATION_OPTIONS,
                            .current = current_orientation,
                            .choose = choose_orientation},
    [SETTINGS_LANGUAGE_CHOICE] = {.title = STR_LANGUAGE,
                                  .current = current_language,
                                  .choose = choose_language},
    [CHOICE_GAIN] = {.title = STR_GAIN,
                     .option_count = GAIN_LEVEL_COUNT,
                     .options = GAIN_OPTIONS,
                     .current = current_gain,
                     .choose = choose_gain},
    [CHOICE_DAC_FILTER] = {.title = STR_DAC_FILTER,
                           .field = SETTING_U8(dac_filter),
                           .option_count = DAC_FILTER_COUNT,
                           .options = FILTER_OPTIONS,
                           .choose = choose_filter},
    [CHOICE_OUTPUT] = {.title = STR_OUTPUT,
                       .field = SETTING_ENUM(output),
                       .option_count = OUTPUT_CHOICE_COUNT,
                       .options = OUTPUT_OPTIONS,
                       .choose = choose_output},
    [CHOICE_EQUALIZER] = {.title = STR_EQUALIZER,
                          .field = SETTING_ENUM(equalizer),
                          .option_count = EQUALIZER_PRESET_COUNT,
                          .options = EQUALIZER_PRESET_NAMES,
                          .choose = choose_equalizer},
    [CHOICE_REPLAY_GAIN] = {.title = STR_REPLAY_GAIN,
                            .option_count = REPLAY_GAIN_MODE_COUNT,
                            .options = REPLAY_GAIN_OPTIONS,
                            .current = settings_action_current_replay_gain,
                            .choose = settings_action_choose_replay_gain},
    [CHOICE_PREVENT_CLIPPING] = {.title = STR_PREVENT_CLIPPING,
                                 .field = SETTING_BOOL(replay_gain.prevent_clipping),
                                 .option_count = 2,
                                 .options = OFF_ON_OPTIONS,
                                 .choose = choose_prevent_clipping},
    [CHOICE_START_SCREEN] = {.title = STR_START_SCREEN,
                             .field = SETTING_ENUM(start_screen),
                             .option_count = START_SCREEN_COUNT,
                             .options = START_OPTIONS},
    [SETTINGS_USB_MODE_CHOICE] = {.title = STR_USB_MODE,
                                  .option_count = MODE_ROW_COUNT,
                                  .options = USB_MODE_OPTIONS,
                                  .current = current_usb_mode,
                                  .choose = choose_usb_mode},
    [CHOICE_THEME] = {.title = STR_THEME,
                      .field = SETTING_ENUM(appearance),
                      .option_count = APPEARANCE_THEME_COUNT,
                      .options = THEME_OPTIONS},
    [SETTINGS_STATUS_CHOICE] = {.title = STR_BATTERY_READOUT,
                                .option_count = 3,
                                .options = BATTERY_READOUT_OPTIONS,
                                .current = current_battery_readout,
                                .choose = choose_battery_readout},
    [CHOICE_PLAYBACK_SPEED] = {.title = STR_PLAYBACK_SPEED,
                               .option_count = SETTINGS_SPEED_COUNT,
                               .options = SETTINGS_SPEED_LABELS,
                               .current = settings_action_current_speed,
                               .choose = settings_action_choose_speed},
    [CHOICE_REWIND_ON_RESUME] = {.title = STR_REWIND_ON_RESUME,
                                 .field = SETTING_BOOL(rewind_on_resume),
                                 .option_count = 2,
                                 .options = OFF_ON_OPTIONS,
                                 .choose = choose_rewind},
    [CHOICE_SAFE_START_VOLUME] = {.title = STR_SAFE_START_VOLUME,
                                  .option_count = SAFE_VOLUME_OPTION_COUNT,
                                  .current = current_safe_volume,
                                  .choose = choose_safe_volume},
    [CHOICE_TRANSITIONS] = {.title = STR_TRANSITIONS,
                            .option_count = 2,
                            .options = TRANSITION_OPTIONS,
                            .current = settings_action_current_transition,
                            .choose = settings_action_choose_transition},
    [CHOICE_TRANSITION_LENGTH] = {.title = STR_TRANSITION_LENGTH,
                                  .option_count = (uint8_t)sizeof TRANSITION_TENTHS,
                                  .options = TRANSITION_LENGTH_OPTIONS,
                                  .current = current_transition_length,
                                  .choose = choose_transition_length},
    [CHOICE_USB_ANSWER] = {.title = STR_USB_ANSWER,
                           .option_count = PLUG_SAVED_MODE_COUNT,
                           .options = USB_ANSWER_OPTIONS,
                           .current = current_usb_answer,
                           .choose = choose_usb_answer},
    [CHOICE_POWER_ON] = {.title = STR_POWER_ON,
                         .field = SETTING_BIT(power_on_flags, 0x10u),
                         .option_count = 2,
                         .options = POWER_ON_OPTIONS},
    [CHOICE_SKIP_SILENCE] = {.title = STR_SKIP_SILENCE,
                             .field = SETTING_BOOL(skip_silence),
                             .option_count = 2,
                             .options = OFF_ON_OPTIONS},
    [CHOICE_SPEECH_BOOST] = {.title = STR_SPEECH_BOOST,
                             .field = SETTING_BOOL(speech_boost),
                             .option_count = 2,
                             .options = OFF_ON_OPTIONS},
    [CHOICE_CROSSFEED] = {.title = STR_CROSSFEED,
                          .field = SETTING_U8(crossfeed),
                          .option_count = HAL_AUDIO_CROSSFEED_LEVELS,
                          .options = INTENSITY_OPTIONS},
    [SETTINGS_STEREO_WIDTH_CHOICE] = {.title = STR_STEREO_WIDTH,
                                      .field = SETTING_U8(stereo_width),
                                      .option_count =
                                          sizeof INTENSITY_OPTIONS / sizeof INTENSITY_OPTIONS[0],
                                      .options = INTENSITY_OPTIONS},
    [SETTINGS_REVERSE_STEREO_CHOICE] = {.title = STR_REVERSE_STEREO,
                                        .field = SETTING_BOOL(reverse_stereo),
                                        .option_count = 2,
                                        .options = OFF_ON_OPTIONS},
#if BOARD_POWER_HAS_USB_SUPPLY_CONTROL
    [SETTINGS_BATTERY_CARE_CHOICE] = {.title = STR_PLUG_CARE_80,
                                      .option_count = 2,
                                      .options = OFF_ON_OPTIONS,
                                      .current = current_battery_care,
                                      .choose = choose_battery_care},
#endif
    [CHOICE_STATUS_VOLUME] = {.title = STR_STATUS_VOLUME,
                              .field = SETTING_BIT(status_items, SETTINGS_STATUS_VOLUME),
                              .option_count = 2,
                              .options = OFF_ON_OPTIONS},
    [CHOICE_STATUS_REPEAT] = {.title = STR_STATUS_REPEAT,
                              .field = SETTING_BIT(status_items, SETTINGS_STATUS_REPEAT),
                              .option_count = 2,
                              .options = OFF_ON_OPTIONS},
    [CHOICE_STATUS_POSITION] = {.title = STR_STATUS_POSITION,
                                .field = SETTING_BIT(status_items, SETTINGS_STATUS_POSITION),
                                .option_count = 2,
                                .options = OFF_ON_OPTIONS},
    [CHOICE_BATTERY_STYLE] = {.title = STR_BATTERY_STYLE,
                              .field = SETTING_BIT(status_items, SETTINGS_STATUS_SEGMENTED),
                              .option_count = 2,
                              .options = BATTERY_STYLE_OPTIONS},
    [CHOICE_STATUS_LAYOUT] = {.title = STR_STATUS_LAYOUT,
                              .field = SETTING_BOOL(status_bar_compact),
                              .option_count = 2,
                              .options = STATUS_LAYOUT_OPTIONS},
    [CHOICE_STANDBY_ENABLED] = {.title = STR_STANDBY_ENABLED,
                                .field = SETTING_BOOL(standby_enabled),
                                .option_count = 2,
                                .options = OFF_ON_OPTIONS},
    [CHOICE_STANDBY_TIMEOUT] = {.title = STR_STANDBY_TIMEOUT,
                                .field = SETTING_U8(standby_power_off_option),
                                .option_count = 3,
                                .options = STANDBY_OPTIONS},
    [CHOICE_STARTUP_ANIMATION] = {.title = STR_STARTUP_ANIMATION,
                                  .field = SETTING_BOOL(startup_animation),
                                  .option_count = 2,
                                  .options = OFF_ON_OPTIONS},
    [SETTINGS_NOW_PLAYING_CHOICE] = {.title = STR_NOW_PLAYING_STYLE,
                                     .option_count = NOW_PLAYING_STYLE_COUNT,
                                     .options = SETTINGS_ACTION_NOW_PLAYING_LABELS,
                                     .current = settings_action_current_now_playing,
                                     .choose = settings_action_choose_now_playing},
    [SETTINGS_OUTPUT_PREFERENCE_CHOICE] = {.title = STR_PREFERRED_OUTPUT,
                                           .option_count = 2,
                                           .options = PREFERRED_OUTPUT_OPTIONS,
                                           .current = current_preferred_output,
                                           .choose = choose_preferred_output},
#if !BOARD_INPUT_HAS_WHEEL
    [SETTINGS_HOLD_BACK_CHOICE] = {.title = STR_CHIP_HOLD_BACK,
                                   .field = SETTING_BOOL(hold_back_opens_start),
                                   .option_count = 2,
                                   .options = HOLD_BACK_OPTIONS},
#endif
    [SETTINGS_SCREEN_TRANSITION_CHOICE] = {.title = STR_SCREEN_TRANSITION,
                                           .field = SETTING_U8(screen_transition),
                                           .option_count = SCREEN_TRANSITION_COUNT,
                                           .options = SCREEN_TRANSITION_OPTIONS},
    [SETTINGS_GENRE_VIEW_CHOICE] = {.title = STR_GENRE_VIEW,
                                    .field = SETTING_BOOL(genre_view_artists),
                                    .option_count = 2,
                                    .options = GENRE_VIEW_OPTIONS},
    [SETTINGS_COVER_DIRECTION_CHOICE] = {.title = STR_COVER_FLOW_DIRECTION,
                                         .field = SETTING_BOOL(covers_across),
                                         .option_count = 2,
                                         .options = COVER_DIRECTION_OPTIONS},
    [SETTINGS_PREAMP_CHOICE] = {.title = STR_REPLAY_GAIN_PREAMP,
                                .option_count = REPLAY_GAIN_PREAMP_COUNT,
                                .options = PREAMP_OPTIONS,
                                .current = current_preamp,
                                .choose = choose_preamp},
    [SETTINGS_UNTAGGED_CHOICE] = {.title = STR_REPLAY_GAIN_UNTAGGED,
                                  .field = SETTING_U8(replay_gain.untagged),
                                  .option_count = REPLAY_GAIN_UNTAGGED_COUNT,
                                  .options = UNTAGGED_OPTIONS,
                                  .choose = choose_untagged},
    [SETTINGS_VOLUME_STEPS_CHOICE] = {.title = STR_VOLUME_STEPS,
                                      .option_count = VOLUME_STEPS_COUNT,
                                      .options = VOLUME_STEPS_OPTIONS,
                                      .current = current_volume_steps,
                                      .choose = choose_volume_steps},
    [SETTINGS_AUTO_SCAN_CHOICE] = {.title = STR_AUTO_SCAN,
                                   .option_count = 2,
                                   .options = OFF_ON_OPTIONS,
                                   .current = current_auto_scan,
                                   .choose = choose_auto_scan},
    [SETTINGS_EVERSCROLL_CHOICE] = {.title = STR_EVERSCROLL,
                                    .field = SETTING_BOOL(everscroll),
                                    .option_count = 2,
                                    .options = OFF_ON_OPTIONS},
    [SETTINGS_BUTTON_HINTS_CHOICE] = {.title = STR_BUTTON_HINTS,
                                      .field = SETTING_BOOL(button_hints),
                                      .option_count = 2,
                                      .options = OFF_ON_OPTIONS},
};

static PlugState plug_state(const SettingsScreens *screens, PlugPlace place)
{
    return (PlugState){.place = place,
                       .saved = plug_mode_saved(&screens->context.store->settings),
                       .care = hal_power_battery_care(),
                       .battery = hal_power_battery()};
}

static Screen *saved_plug_view(SettingsScreens *screens)
{
    PlugChooserConfig config = {.state = plug_state(screens, PLUG_PLACE_SETTINGS),
                                .title = i18n_text(STR_USB_ANSWER),
                                .choose = choose_saved_plug_mode,
                                .context = &screens->context,
                                .theme = screens->theme};
    return plug_chooser_init(&screens->plug, config);
}

static Screen *choice_view(SettingsScreens *screens, const SettingChoice *choice,
                           ChoiceConfig config)
{
    if (choice->title == STR_USB_MODE) {
        return settings_screens_usb_modes(screens, false);
    }
    if (choice->title == STR_USB_ANSWER) {
        return saved_plug_view(screens);
    }
    return choice_screen_init(&screens->choice, config);
}

static void extend_choice(SettingsScreens *screens, const SettingChoice *choice,
                          ChoiceConfig *config)
{
    if (choice->title == STR_BRIGHTNESS) {
        extend_brightness(screens, config);
    } else if (choice->title == STR_LANGUAGE) {
        extend_language(screens, config);
    } else if (choice->title == STR_SAFE_START_VOLUME) {
        extend_safe_volume(screens, config);
    }
}

static bool inline_choice(const SettingChoice *choice)
{
    return choice->options == OFF_ON_OPTIONS || choice->title == STR_TRANSITIONS ||
           choice->title == STR_CLOCK_FORMAT || choice->title == STR_POWER_ON;
}

static ScreenAction open_choice(void *context)
{
    SettingsScreens *screens = owner_of(context);
    const SettingChoice *choice = choice_of(context);
    if (inline_choice(choice)) {
        choice_choose(choice, &screens->context, 1 - choice_current(choice, &screens->context));
        return screen_action_none();
    }
    if (choice->title == STR_EQUALIZER) {
        return screen_action_push(screens->context.equalizer);
    }
    screens->choice_preview = (StringId)choice->title;
    ChoiceConfig config = {
        .title = i18n_text((StringId)choice->title),
        .option_ids = choice->options,
        .option_count = choice->option_count,
        .current = entry_current,
        .choose = entry_choose,
        .context = context,
        .theme = screens->theme,
    };
    extend_choice(screens, choice, &config);
    return screen_action_push(choice_view(screens, choice, config));
}

Screen *settings_screens_usb_modes(SettingsScreens *screens, bool prompt)
{
    PlugPlace place = prompt ? PLUG_PLACE_PROMPT : PLUG_PLACE_SWITCH;
    PlugChooserConfig config = {.state = plug_state(screens, place),
                                .title = i18n_text(prompt ? STR_PLUG_TITLE : STR_USB_MODE),
                                .choose = prompt ? choose_prompt_mode : choose_switch_mode,
                                .context = &screens->context,
                                .theme = screens->theme};
    return plug_chooser_init(&screens->usb, config);
}

static const char *describe_special(const SettingsContext *context, uint16_t title, int current)
{
    switch (title) {
    case STR_BRIGHTNESS:
        return describe_brightness(context, current);
    case STR_LANGUAGE:
        return describe_language(context, current);
    case STR_OUTPUT:
        return describe_output(context, current);
    case STR_EQUALIZER:
        return describe_equalizer(context, current);
    case STR_SAFE_START_VOLUME:
        return describe_safe_volume(context, current);
    default:
        return NULL;
    }
}

static const char *choice_value(const void *context)
{
    const SettingChoice *choice = choice_of(context);
    const SettingsContext *settings = &owner_of(context)->context;
    int current = choice_current(choice, settings);
    if (current < 0) {
        return "";
    }
    const char *special = describe_special(settings, choice->title, current);
    if (special != NULL) {
        return special;
    }
    if (current >= choice->option_count) {
        return "";
    }
    return i18n_text(choice->options[current]);
}

#ifdef ECHO_DEBUG_LOOP
const SettingsChooseTables SETTINGS_CHOOSE_TABLES = {CHOICES, &BUTTON_CHOICES, extend_choice,
                                                     choice_current, choice_choose};
#endif

static ScreenAction request_rescan(void *context)
{
    SettingsContext *settings = context;
    if (settings->rescan_requested != NULL) {
        *settings->rescan_requested = true;
    }
    return screen_action_none();
}

static ScreenAction request_covers(void *context)
{
    SettingsContext *settings = context;
    if (settings->covers_requested != NULL) {
        *settings->covers_requested = true;
    }
    return screen_action_none();
}

static ScreenAction open_clock(void *context)
{
    SettingsScreens *screens = context;
    screens->choice_preview = STRING_COUNT;
    return screen_action_push(screens->context.set_clock);
}

static const char *clock_summary(const void *context)
{
    const SettingsScreens *screens = context;
    return set_clock_screen_summary(&screens->context.store->settings);
}

static const char *format_status(const void *context)
{
    const SettingsScreens *screens = context;
    return screens->card_needs_format ? i18n_text(STR_CARD_FORMAT_NEEDED) : NULL;
}

static ScreenAction open_format(void *context)
{
    SettingsScreens *screens = context;
    return screen_action_push(screens->context.card_format);
}

static bool card_mounted(const void *context)
{
    (void)context;
    HalCardInfo card = hal_card_info();
    return card.mounted && !card.usb_busy;
}

static bool card_ejected(const void *context)
{
    (void)context;
    HalCardInfo card = hal_card_info();
    return card.ejected && card.present && !card.usb_busy;
}

static ScreenAction change_card(void *context)
{
    SettingsScreens *screens = context;
    bool eject = hal_card_info().mounted;
    if (screens->context.player->state == PLAYER_PLAYING) {
        player_toggle_pause(screens->context.player);
    }
    if (screens->context.format_prepare != NULL) {
        screens->context.format_prepare();
    }
    hal_audio_release();
    hal_card_eject(eject);
    return screen_action_none();
}

static void buttons_changed(void *context, Settings *next, bool defaults_restored)
{
    SettingsContext *settings = context;
    SettingsStore *store = settings->store;
    settings_capture(next, settings->player);
    if (!settings_store_save_buttons(store, next)) {
        toast_show(settings->toast, i18n_text(STR_SETTINGS_NOT_SAVED), hal_clock_milliseconds());
        return;
    }
    if (!settings_action_publish(settings, next)) {
        settings_store_save_buttons(store, &store->settings);
        return;
    }
    hal_input_set_headset_hold_volume(next->headset_hold_volume);
    if (defaults_restored) {
        toast_show(settings->toast, i18n_text(STR_DONE), hal_clock_milliseconds());
    }
}

static bool headphones_shown(const void *context)
{
    const SettingsScreens *screens = context;
    return screens->context.headphones != NULL;
}

static ScreenAction open_headphones(void *context)
{
    SettingsScreens *screens = context;
    SettingsContext *settings = &screens->context;
    if (settings->headphones == NULL) {
        return screen_action_none();
    }
    HeadphoneEditorConfig config = {settings->headphones, settings->player, settings->store,
                                    screens->theme, settings->toast};
    return screen_action_push(headphone_editor_init(&screens->headphones, config));
}

static ScreenAction open_buttons(void *context)
{
    SettingsScreens *screens = context;
    ButtonSettingsConfig buttons = {.settings = &screens->context.store->settings,
                                    .theme = screens->theme,
                                    .changed = buttons_changed,
                                    .context = &screens->context};
    return screen_action_push(button_settings_init(&screens->buttons, buttons));
}

static void bind_headphones(SettingsScreens *screens)
{
    screens->items[SETTINGS_HEADPHONES_ITEM] = (MenuItem){.label = i18n_text(STR_HEADPHONES),
                                                          .select = open_headphones,
                                                          .context = screens,
                                                          .opens = true,
                                                          .shown = headphones_shown,
                                                          .shown_context = screens};
}

static ScreenAction open_status_bar(void *context);

static const uint8_t STATUS_CHOICES[SETTINGS_STATUS_COUNT] = {
    CHOICE_STATUS_VOLUME,   CHOICE_STATUS_REPEAT, CHOICE_STATUS_POSITION,
    SETTINGS_STATUS_CHOICE, CHOICE_BATTERY_STYLE, CHOICE_STATUS_LAYOUT};

static void bind_status_bar(SettingsScreens *screens)
{
    for (int index = 0; index < SETTINGS_STATUS_COUNT; index++) {
        int choice = STATUS_CHOICES[index];
        screens->status_items[index] =
            (MenuItem){.label = i18n_text((StringId)CHOICES[choice].title),
                       .select = open_choice,
                       .context = &screens->entries[choice],
                       .value = choice_value,
                       .opens = !inline_choice(&CHOICES[choice])};
    }
    MenuConfig config = {.title = i18n_text(STR_STATUS_BAR),
                         .items = screens->status_items,
                         .item_count = SETTINGS_STATUS_COUNT,
                         .theme = screens->theme,
                         .small_detail = true};
    menu_screen_init(&screens->status_menu, config);
    screens->items[SETTINGS_STATUS_BAR_ITEM] = (MenuItem){.label = i18n_text(STR_STATUS_BAR),
                                                          .select = open_status_bar,
                                                          .context = screens,
                                                          .opens = true};
}

static ScreenAction open_status_bar(void *context)
{
    SettingsScreens *screens = context;
    bind_status_bar(screens);
    return screen_action_push(&screens->status_menu.screen);
}

enum {
    ROW_SPECIAL = 0xFFu,
    LIST_GROUPS = SETTINGS_GROUP_LIBRARY + 1
};

static const uint8_t ROW_CHOICES[SETTINGS_ITEM_COUNT] = {
    CHOICE_EQUALIZER,
    [SETTINGS_HEADPHONES_ITEM] = ROW_SPECIAL,
    CHOICE_GAIN,
    CHOICE_OUTPUT,
    [SETTINGS_CUSTOM_EQ_ITEM] = ROW_SPECIAL,
    [SETTINGS_PARAMETRIC_ITEM] = ROW_SPECIAL,
    CHOICE_REPLAY_GAIN,
    [SETTINGS_CLIPPING_ITEM] = CHOICE_PREVENT_CLIPPING,
    [SETTINGS_PREAMP_ITEM] = SETTINGS_PREAMP_CHOICE,
    [SETTINGS_UNTAGGED_ITEM] = SETTINGS_UNTAGGED_CHOICE,
    CHOICE_DAC_FILTER,
    CHOICE_CROSSFEED,
    [SETTINGS_VOLUME_STEPS_ITEM] = SETTINGS_VOLUME_STEPS_CHOICE,
    [SETTINGS_STEREO_WIDTH_ITEM] = SETTINGS_STEREO_WIDTH_CHOICE,
    [SETTINGS_REVERSE_STEREO_ITEM] = SETTINGS_REVERSE_STEREO_CHOICE,
    [SETTINGS_PLAYBACK_FIRST] = CHOICE_SHUFFLE,
    CHOICE_REPEAT,
    CHOICE_SLEEP_TIMER,
    CHOICE_SAFE_START_VOLUME,
    CHOICE_TRANSITIONS,
    [SETTINGS_TRANSITION_LENGTH_ITEM] = CHOICE_TRANSITION_LENGTH,
    CHOICE_PLAYBACK_SPEED,
    CHOICE_REWIND_ON_RESUME,
    CHOICE_SKIP_SILENCE,
    CHOICE_SPEECH_BOOST,
    [SETTINGS_DISPLAY_FIRST] = CHOICE_BRIGHTNESS,
    CHOICE_SCREEN_TIMEOUT,
    CHOICE_THEME,
    [SETTINGS_ACCENT_ITEM] = CHOICE_ACCENT,
    CHOICE_TEXT_SIZE,
    CHOICE_ORIENTATION,
    [SETTINGS_COVER_DIRECTION_ITEM] = SETTINGS_COVER_DIRECTION_CHOICE,
    SETTINGS_NOW_PLAYING_CHOICE,
    [SETTINGS_STATUS_BAR_ITEM] = ROW_SPECIAL,
    [SETTINGS_HOME_ITEM] = ROW_SPECIAL,
    CHOICE_START_SCREEN,
    CHOICE_CLOCK_FORMAT,
    [SETTINGS_DATE_TIME_ITEM] = ROW_SPECIAL,
    CHOICE_STARTUP_ANIMATION,
#if !BOARD_INPUT_HAS_WHEEL
    SETTINGS_HOLD_BACK_CHOICE,
#endif
    SETTINGS_SCREEN_TRANSITION_CHOICE,
    SETTINGS_EVERSCROLL_CHOICE,
    SETTINGS_BUTTON_HINTS_CHOICE,
    [SETTINGS_POWER_FIRST] = CHOICE_AUTO_OFF,
    CHOICE_STANDBY_ENABLED,
    [SETTINGS_STANDBY_TIMEOUT_ITEM] = CHOICE_STANDBY_TIMEOUT,
    CHOICE_POWER_ON,
    [SETTINGS_BATTERY_TIME_ITEM] = ROW_SPECIAL,
#if BOARD_POWER_HAS_USB_SUPPLY_CONTROL
    [SETTINGS_BATTERY_CARE_ITEM] = SETTINGS_BATTERY_CARE_CHOICE,
#endif
    [SETTINGS_BLUETOOTH_ITEM] = ROW_SPECIAL,
    SETTINGS_USB_MODE_CHOICE,
    CHOICE_USB_ANSWER,
    SETTINGS_OUTPUT_PREFERENCE_CHOICE,
    [SETTINGS_RESCAN_ITEM] = ROW_SPECIAL,
    [SETTINGS_BUILD_COVERS_ITEM] = ROW_SPECIAL,
    [SETTINGS_HIDDEN_ITEM] = ROW_SPECIAL,
    [SETTINGS_EJECT_ITEM] = ROW_SPECIAL,
    [SETTINGS_MOUNT_ITEM] = ROW_SPECIAL,
    [SETTINGS_RESTORE_ITEM] = ROW_SPECIAL,
    [SETTINGS_GENRE_VIEW_ITEM] = SETTINGS_GENRE_VIEW_CHOICE,
    [SETTINGS_AUTO_SCAN_ITEM] = SETTINGS_AUTO_SCAN_CHOICE,
    [SETTINGS_MUSIC_ITEM] = ROW_SPECIAL,
    [SETTINGS_FORMAT_ITEM] = ROW_SPECIAL,
};

static const uint8_t GROUP_FIRST[LIST_GROUPS + 1] = {
    SETTINGS_SOUND_FIRST,   SETTINGS_PLAYBACK_FIRST, SETTINGS_DISPLAY_FIRST,
    SETTINGS_POWER_FIRST,   SETTINGS_POWER_FIRST,    SETTINGS_CONNECTIONS_FIRST,
    SETTINGS_LIBRARY_FIRST, SETTINGS_LIBRARY_FIRST,  SETTINGS_ITEM_COUNT};

static const StringId GROUP_TITLES[SETTINGS_GROUP_COUNT] = {
    STR_SETTINGS_SOUND,   STR_SETTINGS_PLAYBACK,      STR_SETTINGS_DISPLAY_TEXT,
    STR_LANGUAGE,         STR_SETTINGS_POWER_BATTERY, STR_SETTINGS_CONNECTIONS,
    STR_SETTINGS_BUTTONS, STR_SETTINGS_LIBRARY,       STR_ABOUT};

static const IconId GROUP_ICONS[SETTINGS_GROUP_COUNT] = {
    ICON_AUDIO, ICON_NOW_PLAYING, ICON_COMPUTER, ICON_GLOBE, ICON_POWER,
    ICON_USB,   ICON_CONTROLS,    ICON_ALBUM,    ICON_INFO};

static int group_of(const MenuItem *row)
{
    int group = 0;
    while (group + 1 < SETTINGS_GROUP_COUNT && GROUP_ICONS[group] != row->icon) {
        group++;
    }
    return group;
}

static SettingsScreens *group_owner(MenuItem *row)
{
    return (SettingsScreens *)(void *)((char *)(row - group_of(row)) -
                                       offsetof(SettingsScreens, groups));
}

static ScreenAction open_group(void *context)
{
    MenuItem *row = context;
    SettingsScreens *screens = group_owner(row);
    int group = group_of(row);
    int first = GROUP_FIRST[group];
    MenuConfig config = {.title = i18n_text(GROUP_TITLES[group]),
                         .items = screens->items + first,
                         .item_count = GROUP_FIRST[group + 1] - first,
                         .theme = screens->theme,
                         .small_detail = true};
    Screen *menu = menu_screen_init(&screens->group_menu, config);
    menu->rests = true;
    return screen_action_push(menu);
}

static ScreenAction open_language(void *context)
{
    SettingsScreens *screens = context;
    screens->choice_preview = STRING_COUNT;
    list_languages(screens);
    LanguagePickerConfig config = {.languages = screens->context.languages,
                                   .choose = choose_language,
                                   .context = &screens->context,
                                   .theme = screens->theme};
    return screen_action_push(language_picker_init(&screens->language, config));
}

static ScreenAction open_about(void *context)
{
    SettingsScreens *screens = context;
    screens->missing_names = missing_fonts_names(screens->theme->fonts.body);
    return screens->about != NULL ? screen_action_push(screens->about) : screen_action_none();
}

static void bind_choice_rows(SettingsScreens *screens)
{
    for (int index = 0; index < SETTINGS_CHOICE_COUNT; index++) {
        screens->entries[index] = (uint8_t)index;
    }
    for (int item = 0; item < SETTINGS_ITEM_COUNT; item++) {
        uint8_t choice = ROW_CHOICES[item];
        if (choice != ROW_SPECIAL) {
            screens->items[item] = (MenuItem){.label = i18n_text((StringId)CHOICES[choice].title),
                                              .select = open_choice,
                                              .context = &screens->entries[choice],
                                              .value = choice_value,
                                              .shown_context = &screens->context,
                                              .opens = !inline_choice(&CHOICES[choice])};
        }
    }
    screens->items[SETTINGS_ACCENT_ITEM].shown = accent_shown;
    screens->items[SETTINGS_COVER_DIRECTION_ITEM].shown = cover_direction_shown;
    screens->items[SETTINGS_CLIPPING_ITEM].shown = replay_gain_on;
    screens->items[SETTINGS_PREAMP_ITEM].shown = replay_gain_on;
    screens->items[SETTINGS_UNTAGGED_ITEM].shown = replay_gain_on;
    screens->items[SETTINGS_TRANSITION_LENGTH_ITEM].shown = transition_length_shown;
    screens->items[SETTINGS_STANDBY_TIMEOUT_ITEM].shown = standby_timeout_shown;
}

static void bind_groups(SettingsScreens *screens)
{
    for (int group = 0; group < SETTINGS_GROUP_COUNT; group++) {
        screens->groups[group] = (MenuItem){.label = i18n_text(GROUP_TITLES[group]),
                                            .select = open_group,
                                            .context = &screens->groups[group],
                                            .opens = true,
                                            .icon = (uint8_t)GROUP_ICONS[group]};
    }
    screens->groups[SETTINGS_GROUP_LANGUAGE].select = open_language;
    screens->groups[SETTINGS_GROUP_LANGUAGE].context = screens;
    screens->groups[SETTINGS_GROUP_LANGUAGE].value = describe_current_language;
    screens->groups[SETTINGS_GROUP_BUTTONS].select = open_buttons;
    screens->groups[SETTINGS_GROUP_BUTTONS].context = screens;
    screens->groups[SETTINGS_GROUP_ABOUT].select = open_about;
    screens->groups[SETTINGS_GROUP_ABOUT].context = screens;
}

static void bind_card_rows(SettingsScreens *screens)
{
    screens->items[SETTINGS_EJECT_ITEM] = (MenuItem){.label = i18n_text(STR_CARD_EJECT),
                                                     .select = change_card,
                                                     .context = screens,
                                                     .shown = card_mounted};
    screens->items[SETTINGS_MOUNT_ITEM] = (MenuItem){.label = i18n_text(STR_CARD_MOUNT),
                                                     .select = change_card,
                                                     .context = screens,
                                                     .shown = card_ejected};
    screens->card_needs_format = hal_card_needs_format();
    screens->items[SETTINGS_FORMAT_ITEM] = (MenuItem){.label = i18n_text(STR_CARD_FORMAT),
                                                      .select = open_format,
                                                      .value = format_status,
                                                      .role = LIST_ROW_DANGER_DIVIDED,
                                                      .context = screens,
                                                      .opens = true};
    screens->items[SETTINGS_RESCAN_ITEM] = (MenuItem){.label = i18n_text(STR_RESCAN_LIBRARY),
                                                      .select = request_rescan,
                                                      .context = &screens->context};
    screens->items[SETTINGS_BUILD_COVERS_ITEM] = (MenuItem){.label = i18n_text(STR_BUILD_COVERS),
                                                            .select = request_covers,
                                                            .context = &screens->context};
    screens->items[SETTINGS_HIDDEN_ITEM] = hidden_choice_item(screens);
    screens->items[SETTINGS_RESTORE_ITEM] = settings_backup_item(screens);
}

static MenuItem opening(StringId label, ScreenAction (*select)(void *), void *context)
{
    return (MenuItem){
        .label = i18n_text(label), .select = select, .context = context, .opens = true};
}

static void bind_special_rows(SettingsScreens *screens)
{
    screens->items[SETTINGS_BATTERY_TIME_ITEM] = (MenuItem){.label = i18n_text(STR_BATTERY_TIME),
                                                            .select = choose_battery_time,
                                                            .value = battery_time_value,
                                                            .context = screens,
                                                            .opens = true};
    SettingsContext *context = &screens->context;
    bind_card_rows(screens);
    bind_headphones(screens);
    screens->items[SETTINGS_DATE_TIME_ITEM] = opening(STR_SET_CLOCK, open_clock, screens);
    screens->items[SETTINGS_DATE_TIME_ITEM].value = clock_summary;
    screens->items[SETTINGS_BLUETOOTH_ITEM] =
        opening(STR_BLUETOOTH, bluetooth_screen_open, context->bluetooth);
    screens->items[SETTINGS_BLUETOOTH_ITEM].value = bluetooth_screen_summary;
    screens->items[SETTINGS_CUSTOM_EQ_ITEM] =
        opening(STR_CUSTOM_EQ, menu_open_screen, context->graphic);
    screens->items[SETTINGS_PARAMETRIC_ITEM] =
        opening(STR_PEQ, menu_open_screen, context->parametric);
    screens->items[SETTINGS_HOME_ITEM] = opening(STR_HOME_SCREEN, NULL, NULL);
    screens->items[SETTINGS_MUSIC_ITEM] = opening(STR_MUSIC, NULL, NULL);
    bind_status_bar(screens);
}

static void bind_sleep_choice(SettingsScreens *screens)
{
    const SettingChoice *choice = &CHOICES[CHOICE_SLEEP_TIMER];
    ChoiceConfig config = {
        .title = i18n_text((StringId)choice->title),
        .option_ids = choice->options,
        .option_count = choice->option_count,
        .current = choice->current,
        .choose = choice->choose,
        .context = &screens->context,
        .theme = screens->theme,
    };
    choice_screen_init(&screens->sleep_choice, config);
}

static void prepare_sleep_choice(SettingsScreens *screens)
{
    if (screens->sleep_choice.screen.context != &screens->sleep_choice) {
        bind_sleep_choice(screens);
        return;
    }
    const char *title = i18n_text(STR_SLEEP_TIMER);
    screens->sleep_choice.config.title = title;
    screens->sleep_choice.screen.title = title;
}

#ifdef ECHO_DEVICE_OVERLAYS
void settings_screens_restore_sleep(SettingsScreens *screens)
{
    prepare_sleep_choice(screens);
}
#endif

Screen *settings_screens_init(SettingsScreens *screens, SettingsContext context, const Theme *theme)
{
    screens->context = context;
#ifdef ECHO_DEVICE_OVERLAYS
    screens->context.languages = &language_choices;
    language_choices_ready = false;
#else
    screens->context.languages = &screens->languages;
#endif
    screens->theme = theme;
    screens->choice_preview = STRING_COUNT;
    screens->preview = (SettingsPreview){.choice = STRING_COUNT};
    screens->preview_settings = settings_preview_shown;
    bind_choice_rows(screens);
    bind_special_rows(screens);
    bind_sleep_choice(screens);
    (void)open_buttons(screens);
    bind_groups(screens);
    MenuConfig menu = {.title = i18n_text(STR_SETTINGS),
                       .items = screens->groups,
                       .item_count = SETTINGS_GROUP_COUNT,
                       .theme = theme};
    Screen *screen = menu_screen_init(&screens->menu, menu);
    screen->rests = true;
    return screen;
}

ScreenAction settings_screens_sleep(SettingsScreens *screens)
{
    prepare_sleep_choice(screens);
    return screen_action_push(&screens->sleep_choice.screen);
}
