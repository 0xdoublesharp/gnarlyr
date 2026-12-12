#include "settings_screens.h"
#include "app/app.h"
#include "audio_settings.h"
#include "battery_model.h"
#include "missing_fonts.h"
#include "settings_actions.h"

#include <stddef.h>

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
    BRIGHTNESS_LEVEL_COUNT = SETTINGS_BRIGHTNESS_MAX - SETTINGS_BRIGHTNESS_MIN + 1,
    MILLISECONDS_PER_MINUTE = 60000,
    SAFE_VOLUME_OPTION_COUNT = SETTINGS_SAFE_VOLUME_OPTIONS,
    SAFE_VOLUME_STEP = 6,
    SAFE_VOLUME_TEXT_CAPACITY = 4,
    MODE_ROW_FIRST = PLUG_MODE_COMPUTER,
    MODE_ROW_COUNT = PLUG_MODE_CHARGE_80 - MODE_ROW_FIRST,
    ALWAYS_CAPACITY = 64
};

static const StringId SHUFFLE_OPTIONS[SHUFFLE_MODE_COUNT] = {STR_OFF, STR_SHUFFLE_SONGS,
                                                             STR_SHUFFLE_ALBUMS};
static const StringId REPEAT_OPTIONS[REPEAT_MODE_COUNT] = {STR_OFF, STR_REPEAT_MODE_ONE,
                                                           STR_REPEAT_MODE_ALL};
static const StringId AUTO_OFF_OPTIONS[AUTO_OFF_OPTION_COUNT] = {STR_OFF, STR_MINUTES_1,
                                                                 STR_MINUTES_5, STR_MINUTES_10};
static const StringId TIMEOUT_OPTIONS[SCREEN_TIMEOUT_OPTION_COUNT] = {
    STR_SECONDS_10, STR_SECONDS_20, STR_SECONDS_30, STR_MINUTES_1,
    STR_MINUTES_2,  STR_MINUTES_5,  STR_NEVER};
static const StringId CLOCK_FORMAT_OPTIONS[] = {STR_CLOCK_12H, STR_CLOCK_24H};
static const StringId POWER_ON_OPTIONS[] = {STR_POWER_ON_HOLD, STR_POWER_ON_PRESS};
static const char *const BRIGHTNESS_OPTIONS[BRIGHTNESS_LEVEL_COUNT] = {"1", "2", "3", "4", "5",
                                                                       "6", "7", "8", "9", "10"};
static const StringId ACCENT_OPTIONS[ACCENT_COLOR_COUNT] = {
    STR_COLOR_BLUE, STR_COLOR_RED,    STR_COLOR_ORANGE, STR_COLOR_GREEN,
    STR_COLOR_TEAL, STR_COLOR_PURPLE, STR_COLOR_PINK,   STR_COLOR_GRAPHITE};
static const StringId NOW_PLAYING_OPTIONS[] = {STR_NOW_PLAYING_COVER, STR_NOW_PLAYING_EDGE_TO_EDGE,
                                               BOARD_OPEN_REEL ? STR_NOW_PLAYING_REELS
                                                               : STR_NOW_PLAYING_CASSETTE,
                                               STR_NOW_PLAYING_VU, STR_NOW_PLAYING_SPECTRUM};
static const StringId THEME_OPTIONS[APPEARANCE_THEME_COUNT] = {
    STR_THEME_GRAPHITE,  STR_THEME_NEON_NOIR, STR_THEME_SUNSET,
    STR_THEME_SEA_GLASS, STR_THEME_CLASSIC,
};
static const StringId TEXT_SIZE_OPTIONS[TEXT_SIZE_COUNT] = {STR_SIZE_SMALL, STR_SIZE_MEDIUM,
                                                            STR_SIZE_LARGE};
static const StringId ORIENTATION_OPTIONS[ORIENTATION_COUNT] = {STR_LANDSCAPE, STR_PORTRAIT,
                                                                STR_PORTRAIT_FLIPPED};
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
static const StringId HOLD_BACK_OPTIONS[] = {STR_START_MAIN_MENU, STR_START_SCREEN};
static const StringId SCREEN_TRANSITION_OPTIONS[SCREEN_TRANSITION_COUNT] = {
    STR_SCREEN_SLIDE_HORIZONTAL, STR_SCREEN_SLIDE_VERTICAL, STR_SCREEN_WIPE, STR_SCREEN_FADE,
    STR_OFF};
static const StringId USB_ANSWER_OPTIONS[PLUG_SAVED_MODE_COUNT] = {
    STR_PLUG_ASK,     STR_PLUG_COMPUTER, STR_PLUG_CHARGE_PLAY,
    STR_PLUG_RUN_USB, STR_PLUG_DAC,      STR_PLUG_CARE_80};
static const StringId *const USB_MODE_OPTIONS = USB_ANSWER_OPTIONS + MODE_ROW_FIRST;

static const StringId REPLAY_GAIN_OPTIONS[REPLAY_GAIN_MODE_COUNT] = {
    STR_OFF, STR_REPLAY_GAIN_TRACK, STR_REPLAY_GAIN_ALBUM, STR_REPLAY_GAIN_AUTO};
static const StringId OFF_ON_OPTIONS[] = {STR_OFF, STR_ON};
static const StringId BATTERY_READOUT_OPTIONS[] = {STR_OFF, STR_BATTERY_READOUT_PERCENT,
                                                   STR_BATTERY_READOUT_TIME};
static const StringId STATUS_LAYOUT_OPTIONS[] = {STR_STATUS_STANDARD, STR_STATUS_COMPACT};

static const StringId BATTERY_STYLE_OPTIONS[] = {STR_BATTERY_SOLID, STR_BATTERY_SEGMENTED};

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

static const Settings *settings_of(const void *context)
{
    const SettingsContext *settings = context;
    return &settings->store->settings;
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

static int current_power_on(const void *context)
{
    return (settings_of(context)->power_on_flags >> 4) & 1;
}

static void choose_power_on(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    next.power_on_flags = (uint8_t)((next.power_on_flags & ~0x10u) | (index ? 0x10u : 0));
    settings_action_publish(context, &next);
}

static int current_timeout(const void *context)
{
    return settings_of(context)->screen_timeout;
}

static void choose_timeout(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    SettingsContext *settings = context;
    next.screen_timeout = (uint8_t)index;
    if (settings_action_publish(settings, &next)) {
        power_policy_set_timeout(settings->power, settings_screen_timeout_ms(&next));
    }
}

static int current_auto_off(const void *context)
{
    return settings_of(context)->auto_off;
}

static int current_clock_format(const void *context)
{
    return settings_of(context)->clock_24h ? 1 : 0;
}

static void choose_clock_format(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    next.clock_24h = index != 0;
    settings_action_publish(context, &next);
}

static void choose_auto_off(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    SettingsContext *settings = context;
    next.auto_off = (uint8_t)index;
    if (settings_action_publish(settings, &next)) {
        power_policy_set_auto_off(settings->power, settings_auto_off_ms(&next),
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
    return BRIGHTNESS_OPTIONS[current];
}

static void extend_brightness(SettingsScreens *screens, ChoiceConfig *config)
{
    (void)screens;
    config->options = BRIGHTNESS_OPTIONS;
    config->option_ids = NULL;
}

static int current_accent(const void *context)
{
    return (int)settings_of(context)->accent;
}

static void choose_accent(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    next.accent = (AccentColor)index;
    settings_action_publish(context, &next);
}

static int current_appearance(const void *context)
{
    return (int)settings_of(context)->appearance;
}

static void choose_appearance(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    SettingsContext *settings = context;
    next.appearance = (AppearanceTheme)index;
    if (settings_action_publish(settings, &next)) {
        default_theme_set_appearance(settings->theme, next.appearance);
        default_theme_set_accent(settings->theme, next.accent);
    }
}

static int current_text_size(const void *context)
{
    return (int)settings_of(context)->text_size;
}

static void choose_text_size(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    SettingsContext *settings = context;
    next.text_size = (TextSize)index;
    if (settings_action_publish(settings, &next)) {
        default_theme_set_text_size(settings->theme, next.text_size);
    }
}

static int current_orientation(const void *context)
{
    return (int)settings_of(context)->orientation;
}

static void choose_orientation(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    SettingsContext *settings = context;
    next.orientation = (Orientation)index;
    if (settings_action_publish(settings, &next)) {
        default_theme_set_orientation(settings->theme, next.orientation);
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

static int current_filter(const void *context)
{
    return (int)settings_of(context)->dac_filter;
}

static void choose_filter(void *context, int index)
{
    SettingsContext *settings = context;
    report(settings, audio_settings_set_filter(settings->store, settings->player, (DacFilter)index),
           STR_FILTER_NOT_CHANGED);
}

static int current_output(const void *context)
{
    return (int)settings_of(context)->output;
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

static int current_equalizer(const void *context)
{
    return (int)settings_of(context)->equalizer;
}

static int current_start(const void *context)
{
    return (int)settings_of(context)->start_screen;
}

static int current_hold_back(const void *context)
{
    return settings_of(context)->hold_back_opens_start;
}

static void choose_hold_back(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    next.hold_back_opens_start = index != 0;
    settings_action_publish(context, &next);
}

static int current_screen_transition(const void *context)
{
    return settings_of(context)->screen_transition;
}

static void choose_screen_transition(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    next.screen_transition = (uint8_t)index;
    settings_action_publish(context, &next);
}

static void choose_start(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    next.start_screen = (StartScreen)index;
    settings_action_publish(context, &next);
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
        if (published && connects) {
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

static int current_prevent_clipping(const void *context)
{
    return settings_of(context)->prevent_clipping ? 1 : 0;
}

static void choose_prevent_clipping(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    SettingsContext *settings = context;
    next.prevent_clipping = index != 0;
    if (settings_action_publish(settings, &next)) {
        player_set_replay_gain(settings->player, (ReplayGainMode)next.replay_gain_mode,
                               next.prevent_clipping);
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

static int current_rewind(const void *context)
{
    return settings_of(context)->rewind_on_resume ? 1 : 0;
}

static void choose_rewind(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    SettingsContext *settings = context;
    next.rewind_on_resume = index != 0;
    if (settings_action_publish(settings, &next)) {
        player_set_rewind(settings->player, next.rewind_on_resume);
    }
}

static const char *const SAFE_VOLUME_LEVELS[SAFE_VOLUME_OPTION_COUNT] = {"",   "12", "18",
                                                                         "24", "30", "36"};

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

static const StringId TRANSITION_OPTIONS[] = {STR_OFF, STR_TRANSITION_FADE};
static const StringId TRANSITION_LENGTH_OPTIONS[] = {
    STR_SECONDS_0_5, STR_SECONDS_1, STR_SECONDS_1_5, STR_SECONDS_2,
    STR_SECONDS_3,   STR_SECONDS_4, STR_SECONDS_6};
static const uint8_t TRANSITION_TENTHS[] = {5, 10, 15, 20, 30, 40, 60};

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

static bool clipping_shown(const void *context)
{
    return settings_of(context)->replay_gain_mode != REPLAY_GAIN_OFF;
}

static bool accent_shown(const void *context)
{
    const SettingsContext *settings = context;
    return settings->theme != NULL ? settings->theme->appearance == APPEARANCE_GRAPHITE
                                   : current_appearance(context) == APPEARANCE_GRAPHITE;
}

static bool transition_length_shown(const void *context)
{
    return settings_action_current_transition(context) != 0;
}

static int current_status_layout(const void *context)
{
    return settings_of(context)->status_bar_compact;
}

static void choose_status_layout(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    next.status_bar_compact = index != 0;
    settings_action_publish(context, &next);
}

static int current_status_item(const void *context, uint8_t item)
{
    return (settings_of(context)->status_items & item) != 0;
}

static void choose_status_item(void *context, int index, uint8_t item)
{
    Settings next;
    settings_action_candidate(context, &next);
    next.status_items = (uint8_t)((next.status_items & ~item) | (index != 0 ? item : 0));
    settings_action_publish(context, &next);
}

static int current_status_volume(const void *context)
{
    return current_status_item(context, SETTINGS_STATUS_VOLUME);
}

static void choose_status_volume(void *context, int index)
{
    choose_status_item(context, index, SETTINGS_STATUS_VOLUME);
}

static int current_status_repeat(const void *context)
{
    return current_status_item(context, SETTINGS_STATUS_REPEAT);
}

static void choose_status_repeat(void *context, int index)
{
    choose_status_item(context, index, SETTINGS_STATUS_REPEAT);
}

static int current_status_position(const void *context)
{
    return current_status_item(context, SETTINGS_STATUS_POSITION);
}

static void choose_status_position(void *context, int index)
{
    choose_status_item(context, index, SETTINGS_STATUS_POSITION);
}

static int current_status_style(const void *context)
{
    return current_status_item(context, SETTINGS_STATUS_SEGMENTED);
}

static void choose_status_style(void *context, int index)
{
    choose_status_item(context, index, SETTINGS_STATUS_SEGMENTED);
}

static const StringId CROSSFEED_OPTIONS[] = {STR_OFF, STR_CROSSFEED_LOW, STR_CROSSFEED_MEDIUM,
                                             STR_CROSSFEED_HIGH};

static int current_skip_silence(const void *context)
{
    return settings_of(context)->skip_silence ? 1 : 0;
}

static void choose_skip_silence(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    next.skip_silence = index != 0;
    settings_action_publish(context, &next);
}

static int current_speech_boost(const void *context)
{
    return settings_of(context)->speech_boost ? 1 : 0;
}

static void choose_speech_boost(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    next.speech_boost = index != 0;
    settings_action_publish(context, &next);
}

static int current_crossfeed(const void *context)
{
    return settings_of(context)->crossfeed;
}

static void choose_crossfeed(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    next.crossfeed = (uint8_t)index;
    settings_action_publish(context, &next);
}

static int current_standby(const void *context)
{
    return settings_of(context)->standby_enabled;
}

static bool standby_timeout_shown(const void *context)
{
    return current_standby(context) != 0;
}

static void choose_standby(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    next.standby_enabled = index != 0;
    settings_action_publish(context, &next);
}

static int current_startup_animation(const void *context)
{
    return settings_of(context)->startup_animation;
}

static void choose_startup_animation(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    next.startup_animation = index != 0;
    settings_action_publish(context, &next);
}

static int current_standby_timeout(const void *context)
{
    return settings_of(context)->standby_power_off_option;
}

static void choose_standby_timeout(void *context, int index)
{
    Settings next;
    settings_action_candidate(context, &next);
    next.standby_power_off_option = (uint8_t)index;
    settings_action_publish(context, &next);
}

static const StringId STANDBY_OPTIONS[] = {STR_MINUTES_30, STR_STANDBY_HOURS_2,
                                           STR_STANDBY_HOURS_8};

static int current_genre_view(const void *context)
{
    const SettingsContext *settings = context;
    return settings->store->settings.genre_view_artists;
}

static void choose_genre_view(void *context, int index)
{
    SettingsContext *settings = context;
    Settings next;
    settings_action_candidate(settings, &next);
    next.genre_view_artists = index != 0;
    settings_action_publish(settings, &next);
}

static int current_fine_volume(const void *context)
{
    return settings_of(context)->fine_volume;
}

static void choose_fine_volume(void *context, int index)
{
    SettingsContext *settings = context;
    Settings next;
    settings_action_candidate(settings, &next);
    next.fine_volume = index != 0;
    if (settings_action_publish(settings, &next) && index == 0) {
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

static int current_everscroll(const void *context)
{
    return settings_of(context)->everscroll;
}

static void choose_everscroll(void *context, int index)
{
    SettingsContext *settings = context;
    Settings next;
    settings_action_candidate(context, &next);
    next.everscroll = index != 0;
    settings_action_publish(context, &next);
    if (settings->theme != NULL) {
        settings->theme->marquee.once = !settings->store->settings.everscroll;
    }
}

static const StringId GENRE_VIEW_OPTIONS[] = {STR_ALBUMS, STR_ARTISTS};

static const SettingChoice CHOICES[SETTINGS_CHOICE_COUNT] = {
    {STR_SHUFFLE, SHUFFLE_OPTIONS, SHUFFLE_MODE_COUNT, settings_action_current_shuffle,
     settings_action_choose_shuffle, NULL, NULL},
    {STR_REPEAT, REPEAT_OPTIONS, REPEAT_MODE_COUNT, settings_action_current_repeat,
     settings_action_choose_repeat, NULL, NULL},
    {STR_SLEEP_TIMER, SETTINGS_ACTION_SLEEP_LABELS, SLEEP_TIMER_OPTION_COUNT,
     settings_action_current_sleep, settings_action_choose_sleep, NULL, NULL},
    {STR_AUTO_OFF, AUTO_OFF_OPTIONS, AUTO_OFF_OPTION_COUNT, current_auto_off, choose_auto_off, NULL,
     NULL},
    {STR_SCREEN_TIMEOUT, TIMEOUT_OPTIONS, SCREEN_TIMEOUT_OPTION_COUNT, current_timeout,
     choose_timeout, NULL, NULL},
    {STR_CLOCK_FORMAT, CLOCK_FORMAT_OPTIONS, 2, current_clock_format, choose_clock_format, NULL,
     NULL},
    {STR_BRIGHTNESS, NULL, BRIGHTNESS_LEVEL_COUNT, current_brightness, choose_brightness,
     describe_brightness, extend_brightness},
    {STR_COLOR, ACCENT_OPTIONS, ACCENT_COLOR_COUNT, current_accent, choose_accent, NULL, NULL},
    {STR_TEXT_SIZE, TEXT_SIZE_OPTIONS, TEXT_SIZE_COUNT, current_text_size, choose_text_size, NULL,
     NULL},
    {STR_ORIENTATION, ORIENTATION_OPTIONS, ORIENTATION_COUNT, current_orientation,
     choose_orientation, NULL, NULL},
    [SETTINGS_LANGUAGE_CHOICE] = {STR_LANGUAGE, NULL, 0, current_language, choose_language,
                                  describe_language, extend_language},
    {STR_GAIN, GAIN_OPTIONS, GAIN_LEVEL_COUNT, current_gain, choose_gain, NULL, NULL},
    {STR_DAC_FILTER, FILTER_OPTIONS, DAC_FILTER_COUNT, current_filter, choose_filter, NULL, NULL},
    {STR_OUTPUT, OUTPUT_OPTIONS, OUTPUT_CHOICE_COUNT, current_output, choose_output,
     describe_output, NULL},
    {STR_EQUALIZER, EQUALIZER_PRESET_NAMES, EQUALIZER_PRESET_COUNT, current_equalizer,
     choose_equalizer, describe_equalizer, NULL},
    {STR_REPLAY_GAIN, REPLAY_GAIN_OPTIONS, REPLAY_GAIN_MODE_COUNT,
     settings_action_current_replay_gain, settings_action_choose_replay_gain, NULL, NULL},
    {STR_PREVENT_CLIPPING, OFF_ON_OPTIONS, 2, current_prevent_clipping, choose_prevent_clipping,
     NULL, NULL},
    {STR_START_SCREEN, START_OPTIONS, START_SCREEN_COUNT, current_start, choose_start, NULL, NULL},
    {STR_USB_MODE, USB_MODE_OPTIONS, MODE_ROW_COUNT, current_usb_mode, choose_usb_mode, NULL, NULL},
    {STR_THEME, THEME_OPTIONS, APPEARANCE_THEME_COUNT, current_appearance, choose_appearance, NULL,
     NULL},
    {STR_BATTERY_READOUT, BATTERY_READOUT_OPTIONS, 3, current_battery_readout,
     choose_battery_readout, NULL, NULL},
    {STR_PLAYBACK_SPEED, SETTINGS_SPEED_LABELS, SETTINGS_SPEED_COUNT, settings_action_current_speed,
     settings_action_choose_speed, NULL, NULL},
    {STR_REWIND_ON_RESUME, OFF_ON_OPTIONS, 2, current_rewind, choose_rewind, NULL, NULL},
    {STR_SAFE_START_VOLUME, NULL, SAFE_VOLUME_OPTION_COUNT, current_safe_volume, choose_safe_volume,
     describe_safe_volume, extend_safe_volume},
    {STR_TRANSITIONS, TRANSITION_OPTIONS, 2, settings_action_current_transition,
     settings_action_choose_transition, NULL, NULL},
    {STR_TRANSITION_LENGTH, TRANSITION_LENGTH_OPTIONS, (int)sizeof TRANSITION_TENTHS,
     current_transition_length, choose_transition_length, NULL, NULL},
    {STR_USB_ANSWER, USB_ANSWER_OPTIONS, PLUG_SAVED_MODE_COUNT, current_usb_answer,
     choose_usb_answer, NULL, NULL},
    {STR_POWER_ON, POWER_ON_OPTIONS, 2, current_power_on, choose_power_on, NULL, NULL},
    {STR_SKIP_SILENCE, OFF_ON_OPTIONS, 2, current_skip_silence, choose_skip_silence, NULL, NULL},
    {STR_SPEECH_BOOST, OFF_ON_OPTIONS, 2, current_speech_boost, choose_speech_boost, NULL, NULL},
    {STR_CROSSFEED, CROSSFEED_OPTIONS, HAL_AUDIO_CROSSFEED_LEVELS, current_crossfeed,
     choose_crossfeed, NULL, NULL},
    {STR_STATUS_VOLUME, OFF_ON_OPTIONS, 2, current_status_volume, choose_status_volume, NULL, NULL},
    {STR_STATUS_REPEAT, OFF_ON_OPTIONS, 2, current_status_repeat, choose_status_repeat, NULL, NULL},
    {STR_STATUS_POSITION, OFF_ON_OPTIONS, 2, current_status_position, choose_status_position, NULL,
     NULL},
    {STR_BATTERY_STYLE, BATTERY_STYLE_OPTIONS, 2, current_status_style, choose_status_style, NULL,
     NULL},
    {STR_STATUS_LAYOUT, STATUS_LAYOUT_OPTIONS, 2, current_status_layout, choose_status_layout, NULL,
     NULL},
    {STR_STANDBY_ENABLED, OFF_ON_OPTIONS, 2, current_standby, choose_standby, NULL, NULL},
    {STR_STANDBY_TIMEOUT, STANDBY_OPTIONS, 3, current_standby_timeout, choose_standby_timeout, NULL,
     NULL},
    {STR_STARTUP_ANIMATION, OFF_ON_OPTIONS, 2, current_startup_animation, choose_startup_animation,
     NULL, NULL},
    [SETTINGS_NOW_PLAYING_CHOICE] = {STR_NOW_PLAYING_STYLE, NOW_PLAYING_OPTIONS,
                                     NOW_PLAYING_STYLE_COUNT, settings_action_current_now_playing,
                                     settings_action_choose_now_playing, NULL, NULL},
    [SETTINGS_OUTPUT_PREFERENCE_CHOICE] = {STR_PREFERRED_OUTPUT, PREFERRED_OUTPUT_OPTIONS, 2,
                                           current_preferred_output, choose_preferred_output, NULL,
                                           NULL},
    [SETTINGS_HOLD_BACK_CHOICE] = {STR_CHIP_HOLD_BACK, HOLD_BACK_OPTIONS, 2, current_hold_back,
                                   choose_hold_back, NULL, NULL},
    [SETTINGS_SCREEN_TRANSITION_CHOICE] = {STR_SCREEN_TRANSITION, SCREEN_TRANSITION_OPTIONS,
                                           SCREEN_TRANSITION_COUNT, current_screen_transition,
                                           choose_screen_transition, NULL, NULL},
    [SETTINGS_GENRE_VIEW_CHOICE] = {STR_GENRE_VIEW, GENRE_VIEW_OPTIONS, 2, current_genre_view,
                                    choose_genre_view, NULL, NULL},
    [SETTINGS_FINE_VOLUME_CHOICE] = {STR_FINE_VOLUME, OFF_ON_OPTIONS, 2, current_fine_volume,
                                     choose_fine_volume, NULL, NULL},
    [SETTINGS_AUTO_SCAN_CHOICE] = {STR_AUTO_SCAN, OFF_ON_OPTIONS, 2, current_auto_scan,
                                   choose_auto_scan, NULL, NULL},
    [SETTINGS_EVERSCROLL_CHOICE] = {STR_EVERSCROLL, OFF_ON_OPTIONS, 2, current_everscroll,
                                    choose_everscroll, NULL, NULL},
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

static bool inline_choice(const SettingChoice *choice)
{
    return choice->options == OFF_ON_OPTIONS || choice->title == STR_TRANSITIONS ||
           choice->title == STR_CLOCK_FORMAT || choice->title == STR_POWER_ON;
}

static ScreenAction open_choice(void *context)
{
    SettingsEntry *entry = context;
    SettingsScreens *screens = entry->owner;
    const SettingChoice *choice = entry->choice;
    if (inline_choice(choice)) {
        choice->choose(&screens->context, 1 - choice->current(&screens->context));
        return screen_action_none();
    }
    if (choice->title == STR_EQUALIZER) {
        return screen_action_push(screens->context.equalizer);
    }
    screens->choice_preview = choice->title;
    ChoiceConfig config = {
        .title = i18n_text(choice->title),
        .option_ids = choice->options,
        .option_count = choice->option_count,
        .current = choice->current,
        .choose = choice->choose,
        .context = &screens->context,
        .theme = screens->theme,
    };
    if (choice->extend != NULL) {
        choice->extend(screens, &config);
    }
    return screen_action_push(choice_view(screens, choice, config));
}

static const char *choice_value(const void *context);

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

static const char *choice_value(const void *context)
{
    const SettingsEntry *entry = context;
    int current = entry->choice->current(&entry->owner->context);
    if (current < 0) {
        return "";
    }
    if (entry->choice->describe != NULL) {
        return entry->choice->describe(&entry->owner->context, current);
    }
    if (current >= entry->choice->option_count) {
        return "";
    }
    return i18n_text(entry->choice->options[current]);
}

#ifdef ECHO_DEBUG_LOOP
const SettingsChooseTables SETTINGS_CHOOSE_TABLES = {CHOICES, &BUTTON_CHOICES};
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
    SetClockConfig config = {screens->theme, &screens->context.store->settings,
                             screens->context.toast};
    return screen_action_push(set_clock_screen_init(&screens->clock, config));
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

static void bind_status_bar(SettingsScreens *screens)
{
    for (int index = 0; index < SETTINGS_STATUS_COUNT; index++) {
        int choice = index == 3   ? SETTINGS_STATUS_CHOICE
                     : index >= 4 ? SETTINGS_MAIN_CHOICE_COUNT + 3 + index - 4
                                  : SETTINGS_MAIN_CHOICE_COUNT + index;
        screens->status_items[index] = (MenuItem){.label = i18n_text(CHOICES[choice].title),
                                                  .select = open_choice,
                                                  .context = &screens->entries[choice],
                                                  .value = choice_value,
                                                  .opens = !inline_choice(&CHOICES[choice])};
    }
    MenuConfig config = {.title = i18n_text(STR_STATUS_BAR),
                         .items = screens->status_items,
                         .item_count = SETTINGS_STATUS_COUNT,
                         .theme = screens->theme,
                         .detail_below = true};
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
    14,
    ROW_SPECIAL,
    11,
    13,
    ROW_SPECIAL,
    ROW_SPECIAL,
    15,
    16,
    12,
    30,
    [SETTINGS_FINE_VOLUME_ITEM] = SETTINGS_FINE_VOLUME_CHOICE,
    0,
    1,
    2,
    23,
    24,
    25,
    21,
    22,
    28,
    29,
    6,
    4,
    19,
    7,
    8,
    9,
    SETTINGS_NOW_PLAYING_CHOICE,
    ROW_SPECIAL,
    ROW_SPECIAL,
    17,
    5,
    ROW_SPECIAL,
    SETTINGS_STANDBY_CHOICE + 2,
    SETTINGS_HOLD_BACK_CHOICE,
    SETTINGS_SCREEN_TRANSITION_CHOICE,
    SETTINGS_EVERSCROLL_CHOICE,
    3,
    SETTINGS_STANDBY_CHOICE,
    SETTINGS_STANDBY_CHOICE + 1,
    27,
    ROW_SPECIAL,
    ROW_SPECIAL,
    18,
    26,
    SETTINGS_OUTPUT_PREFERENCE_CHOICE,
    ROW_SPECIAL,
    ROW_SPECIAL,
    ROW_SPECIAL,
    ROW_SPECIAL,
    ROW_SPECIAL,
    ROW_SPECIAL,
    [SETTINGS_GENRE_VIEW_ITEM] = SETTINGS_GENRE_VIEW_CHOICE,
    [SETTINGS_AUTO_SCAN_ITEM] = SETTINGS_AUTO_SCAN_CHOICE,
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
    ICON_USB,   ICON_CONTROLS,    ICON_ALBUM,    ICON_LOGO};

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
                         .detail_below = true};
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
        screens->entries[index] = (SettingsEntry){.choice = &CHOICES[index], .owner = screens};
    }
    for (int item = 0; item < SETTINGS_ITEM_COUNT; item++) {
        uint8_t choice = ROW_CHOICES[item];
        if (choice != ROW_SPECIAL) {
            screens->items[item] = (MenuItem){.label = i18n_text(CHOICES[choice].title),
                                              .select = open_choice,
                                              .context = &screens->entries[choice],
                                              .value = choice_value,
                                              .shown_context = &screens->context,
                                              .opens = !inline_choice(&CHOICES[choice])};
        }
    }
    screens->items[SETTINGS_ACCENT_ITEM].shown = accent_shown;
    screens->items[SETTINGS_CLIPPING_ITEM].shown = clipping_shown;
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
    screens->card_needs_format = hal_card_info().needs_format;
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
    bind_status_bar(screens);
}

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
    return open_choice(&screens->entries[2]);
}
