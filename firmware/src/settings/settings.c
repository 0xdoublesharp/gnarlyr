#include "settings/settings.h"

#include "settings_format.h"

#include "core/hash.h"
#include "equalizer_peak.h"

static const uint16_t TIMEOUT_SECONDS[SCREEN_TIMEOUT_OPTION_COUNT] = {10, 20, 30, 60, 120, 300, 0};
static const uint8_t SLEEP_MINUTES[SLEEP_TIMER_OPTION_COUNT] = {0, 15, 30, 45, 60, 90, 120};
static const uint8_t AUTO_OFF_MINUTES[AUTO_OFF_OPTION_COUNT] = {0, 1, 5, 10};
const uint16_t SETTINGS_EQUALIZER_BAND_HZ[SETTINGS_EQUALIZER_BANDS] = {
    31, 62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};
static const uint16_t CURVE_HZ[CURVE_FREQUENCIES] = {63, 100, 125, 315, 1000, 3150, 10000};
static const int8_t PRESET_GAINS[EQUALIZER_PRESET_COUNT][CURVE_FREQUENCIES] = {
    [EQUALIZER_RETRO] = {0, 1, 0, 1, 1, 0, -6}, [EQUALIZER_BASS] = {5, 0, 3, 0, 0, 0, 0},
    [EQUALIZER_HEAVY] = {0, 0, 0, 3, 3, -3, 0}, [EQUALIZER_POP] = {0, 4, 0, 0, 0, -3, 3},
    [EQUALIZER_JAZZ] = {0, 4, 0, -6, 4, 1, 6},  [EQUALIZER_UNIQUE] = {0, 3, 0, 0, -3, 3, 0}};
static const uint16_t PRESET_PRE_GAINS[EQUALIZER_PRESET_COUNT] = {
    SETTINGS_UNITY_PRE_GAIN, 21504, 14336, 20480, 20480, 14336, 14336, 12288};

static const Settings DEFAULTS = {
    .brightness = DEFAULT_BRIGHTNESS,
    .screen_timeout = DEFAULT_TIMEOUT_OPTION,
    .gain = GAIN_LOW,
    .output = OUTPUT_AUTO,
    .start_screen = START_MAIN_MENU,
    .shuffle = SHUFFLE_OFF,
    .repeat = REPEAT_OFF,
    .status_items = (NOW_PLAYING_STYLE_DEFAULT & 1) << 5,
    .style_flags = (NOW_PLAYING_STYLE_DEFAULT & 2) << 6 | (NOW_PLAYING_STYLE_DEFAULT & 4) << 4,
    .volume = DEFAULT_VOLUME,
    .auto_off = DEFAULT_AUTO_OFF_OPTION,
    .usb_mode = USB_MODE_STORAGE,
    .dac_volume = SETTINGS_DEFAULT_DAC_VOLUME,
    .bluetooth_volume = SETTINGS_DEFAULT_BLUETOOTH_VOLUME,
    .accent = ACCENT_BLUE,
    .appearance = APPEARANCE_DEFAULT,
    .equalizer = EQUALIZER_OFF,
    .text_size = TEXT_SIZE_MEDIUM,
    .orientation = ORIENTATION_DEFAULT,
    .replay_gain = {.prevent_clipping = true},
    .standby_power_off_option = 1,
    .startup_animation = true,
    .rewind_on_resume = true,
    .safe_start_volume = true,
    .clock_24h = true,
    .status_clock = true,
    .track_transition = TRACK_TRANSITION_OFF,
    .safe_start_volume_level = SETTINGS_DEFAULT_SAFE_START_VOLUME,
    .transition_tenths = SETTINGS_DEFAULT_TRANSITION_TENTHS,
    .playback_speed = SETTINGS_SPEED_NORMAL,
    .home_order = {0, 6, 5, 7, 8, 9, 1, 2, SETTINGS_HOME_BOOKS_ITEM, 3, 4,
                   SETTINGS_HOME_SHUFFLE_ITEM},
    .home_hidden = (1u << 1) | (1u << 2) | (1u << SETTINGS_HOME_SHUFFLE_ITEM),
    .music_order = {5, 0, 1, 7, 3, 2, 11, 9, 6, 4, 12, 13, 8, 10},
    .button_hints = true,
    .buttons_wake = BOARD_INPUT_HAS_WHEEL,
    .everscroll = true,
    .folder_titles = true,
    .song_list_artists = true,
};

Settings settings_defaults(void)
{
    return DEFAULTS;
}

uint32_t settings_timeout_option_seconds(int option)
{
    return option >= 0 && option < SCREEN_TIMEOUT_OPTION_COUNT ? TIMEOUT_SECONDS[option] : 0;
}

uint32_t settings_sleep_option_minutes(int option)
{
    return option >= 0 && option < SLEEP_TIMER_OPTION_COUNT ? SLEEP_MINUTES[option] : 0;
}

uint32_t settings_screen_timeout_ms(const Settings *settings)
{
    return settings_timeout_option_seconds(settings->screen_timeout) * MILLISECONDS_PER_SECOND;
}

uint32_t settings_auto_off_option_minutes(int option)
{
    return option >= 0 && option < AUTO_OFF_OPTION_COUNT ? AUTO_OFF_MINUTES[option] : 0;
}

uint32_t settings_auto_off_ms(const Settings *settings)
{
    return settings_auto_off_option_minutes(settings->auto_off) * MILLISECONDS_PER_MINUTE;
}

uint8_t settings_safe_start_volume(const Settings *settings, uint8_t volume)
{
    bool capped = settings->safe_start_volume && volume > settings->safe_start_volume_level;
    return capped ? settings->safe_start_volume_level : volume;
}

uint8_t settings_safe_start_bluetooth_volume(const Settings *settings, uint8_t volume)
{
    bool capped = settings->safe_start_volume && volume > SETTINGS_BLUETOOTH_SAFE_START_VOLUME;
    return capped ? (uint8_t)SETTINGS_BLUETOOTH_SAFE_START_VOLUME : volume;
}

__attribute__((noinline)) static void add_band(SettingsEqualizerCurve *curve, uint16_t hz, int gain)
{
    if (gain != 0) {
        curve->band_hz[curve->band_count] = hz;
        curve->gain_half_db[curve->band_count++] = (int8_t)gain;
    }
}

static bool flat(const int8_t *gains)
{
    for (int band = 0; band < SETTINGS_EQUALIZER_BANDS; band++) {
        if (gains[band] != 0) {
            return false;
        }
    }
    return true;
}

static void custom_curve(const Settings *settings, SettingsEqualizerCurve *curve,
                         void (*service)(void))
{
    for (int band = 0; band < SETTINGS_EQUALIZER_BANDS; band++) {
        add_band(curve, SETTINGS_EQUALIZER_BAND_HZ[band], settings->equalizer_gains[band]);
    }
    curve->pre_gain = flat(settings->equalizer_gains)
                          ? SETTINGS_UNITY_PRE_GAIN
                          : equalizer_peak_pre_gain(settings->equalizer_gains, service);
}

SettingsEqualizerCurve settings_equalizer_curve(const Settings *settings)
{
    return settings_equalizer_curve_serviced(settings, NULL);
}

SettingsEqualizerCurve settings_equalizer_curve_serviced(const Settings *settings,
                                                         void (*service)(void))
{
    SettingsEqualizerCurve curve = {0};
    if (settings->equalizer == EQUALIZER_PARAMETRIC) {
        curve.is_parametric = true;
        curve.parametric = settings->parametric;
        curve.pre_gain = SETTINGS_UNITY_PRE_GAIN;
        return curve;
    }
    if (settings->equalizer == EQUALIZER_CUSTOM) {
        custom_curve(settings, &curve, service);
        return curve;
    }
    for (int index = 0; index < CURVE_FREQUENCIES; index++) {
        add_band(&curve, CURVE_HZ[index], 2 * PRESET_GAINS[settings->equalizer][index]);
    }
    curve.pre_gain = PRESET_PRE_GAINS[settings->equalizer];
    return curve;
}

bool settings_file_newer(const uint8_t *bytes, uint32_t length)
{
    return length > VERSION_FIELD && hash_load(bytes) == MAGIC_WORD &&
           bytes[VERSION_FIELD] > VERSION;
}

ButtonAction settings_default_button_action(PlaybackButton button)
{
    (void)button;
    return BUTTON_ACTION_DEFAULT;
}

ButtonAction settings_button_action(const Settings *settings, PlaybackButton button)
{
    if ((unsigned)button >= PLAYBACK_BUTTON_COUNT ||
        settings->button_actions[button] >= BUTTON_ACTION_COUNT) {
        return BUTTON_ACTION_DEFAULT;
    }
    return (ButtonAction)settings->button_actions[button];
}

const StringId SETTINGS_SPEED_LABELS[SETTINGS_SPEED_COUNT] = {
    STR_SPEED_050, STR_SPEED_075, STR_SPEED_100, STR_SPEED_125, STR_SPEED_150,
    STR_SPEED_175, STR_SPEED_200, STR_SPEED_250, STR_SPEED_300};

NowPlayingStyle settings_now_playing_style(const Settings *settings)
{
    unsigned value = ((settings->status_items & CASSETTE_BIT) >> 5) |
                     ((settings->style_flags & STYLE_HIGH_BIT) >> 6) |
                     ((settings->style_flags & PANEL_STYLE_BIT) >> 4);
    return value < NOW_PLAYING_STYLE_COUNT ? (NowPlayingStyle)value : NOW_PLAYING_COVER;
}
