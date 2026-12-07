#include "settings/settings.h"

#include "settings_format.h"

#include "core/hash.h"
#include "core/record.h"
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

Settings settings_defaults(void)
{
    Settings settings = {
        .brightness = DEFAULT_BRIGHTNESS,
        .screen_timeout = DEFAULT_TIMEOUT_OPTION,
        .gain = GAIN_LOW,
        .output = OUTPUT_AUTO,
        .start_screen = START_MAIN_MENU,
        .shuffle = SHUFFLE_OFF,
        .repeat = REPEAT_OFF,
        .volume = DEFAULT_VOLUME,
        .auto_off = DEFAULT_AUTO_OFF_OPTION,
        .usb_mode = USB_MODE_STORAGE,
        .dac_volume = SETTINGS_DEFAULT_DAC_VOLUME,
        .bluetooth_volume = SETTINGS_DEFAULT_BLUETOOTH_VOLUME,
        .accent = ACCENT_BLUE,
        .appearance = APPEARANCE_NEON_NOIR,
        .equalizer = EQUALIZER_OFF,
        .text_size = TEXT_SIZE_MEDIUM,
        .orientation = ORIENTATION_LANDSCAPE,
        .replay_gain_mode = REPLAY_GAIN_OFF,
        .prevent_clipping = true,
        .standby_power_off_option = 1,
        .startup_animation = true,
        .rewind_on_resume = true,
        .safe_start_volume = true,
        .clock_24h = true,
        .track_transition = TRACK_TRANSITION_OFF,
        .safe_start_volume_level = SETTINGS_DEFAULT_SAFE_START_VOLUME,
        .transition_tenths = SETTINGS_DEFAULT_TRANSITION_TENTHS,
        .playback_speed = SETTINGS_SPEED_NORMAL,
        .home_order = {0, 6, 5, 7, 8, 9, 1, 2, 3, 4},
        .home_hidden = (1u << 1) | (1u << 2),
    };
    return settings;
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

static void add_band(SettingsEqualizerCurve *curve, uint16_t hz, int gain)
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

static void custom_curve(const Settings *settings, SettingsEqualizerCurve *curve)
{
    for (int band = 0; band < SETTINGS_EQUALIZER_BANDS; band++) {
        add_band(curve, SETTINGS_EQUALIZER_BAND_HZ[band], settings->equalizer_gains[band]);
    }
    curve->pre_gain = flat(settings->equalizer_gains)
                          ? SETTINGS_UNITY_PRE_GAIN
                          : equalizer_peak_pre_gain(settings->equalizer_gains);
}

SettingsEqualizerCurve settings_equalizer_curve(const Settings *settings)
{
    SettingsEqualizerCurve curve = {0};
    if (settings->equalizer == EQUALIZER_PARAMETRIC) {
        curve.is_parametric = true;
        curve.parametric = settings->parametric;
        curve.pre_gain = SETTINGS_UNITY_PRE_GAIN;
        return curve;
    }
    if (settings->equalizer == EQUALIZER_CUSTOM) {
        custom_curve(settings, &curve);
        return curve;
    }
    for (int index = 0; index < CURVE_FREQUENCIES; index++) {
        add_band(&curve, CURVE_HZ[index], 2 * PRESET_GAINS[settings->equalizer][index]);
    }
    curve.pre_gain = PRESET_PRE_GAINS[settings->equalizer];
    return curve;
}

static void encode_extension(const Settings *settings, uint8_t *extension)
{
    extension[COMFORT_BYTE] = (uint8_t)((settings->rewind_on_resume ? REWIND_BIT : 0) |
                                        (settings->safe_start_volume ? SAFE_START_BIT : 0) |
                                        (settings->clock_24h ? CLOCK_24H_BIT : 0) |
                                        ((unsigned)settings->track_transition << TRANSITION_SHIFT));
    extension[STATUS_ITEMS_BYTE] = (uint8_t)((settings->status_items & STATUS_ITEMS_BITS) |
                                             (settings->power_on_flags & POWER_ON_BITS));
    extension[SAFE_LEVEL_BYTE] = settings->safe_start_volume_level;
    extension[TRANSITION_BYTE] = settings->transition_tenths;
    extension[SPEED_BYTE] = (uint8_t)(settings->playback_speed - SETTINGS_SPEED_NORMAL);
    extension[CLOCK_OFFSET_BYTE] = (uint8_t)settings->clock_offset_minutes;
    extension[CLOCK_OFFSET_BYTE + 1] = (uint8_t)((uint16_t)settings->clock_offset_minutes >> 8);
    for (int index = 0; index < SETTINGS_HOME_ITEM_COUNT; index++) {
        extension[HOME_ORDER_BYTE + index / 2] |=
            (uint8_t)(settings->home_order[index] << (NIBBLE_BITS * (index & 1)));
    }
    extension[HOME_HIDDEN_BYTE] = (uint8_t)settings->home_hidden;
    extension[HOME_HIDDEN_BYTE + 1] = (uint8_t)(settings->home_hidden >> 8);
    extension[DAC_FILTER_BYTE] |= (uint8_t)(settings->dac_filter & DAC_FILTER_MASK);
    extension[SPOKEN_BYTE] |= (uint8_t)((settings->skip_silence ? SKIP_SILENCE_BIT : 0) |
                                        (settings->speech_boost ? SPEECH_BOOST_BIT : 0));
    extension[CROSSFEED_BYTE] |=
        (uint8_t)((settings->crossfeed & CROSSFEED_MASK) << CROSSFEED_SHIFT);
    extension[STYLE_FLAGS_BYTE] |= (uint8_t)(settings->style_flags & STYLE_HIGH_BIT);
    extension[BATTERY_CARE_BYTE] |=
        (uint8_t)((settings->battery_care << BATTERY_CARE_SHIFT) & BATTERY_CARE_MASK);
}

static void encode_second(const Settings *settings, uint8_t *second)
{
    second[PANEL_BYTE] = (uint8_t)(settings->status_bar_compact | settings->standby_enabled << 1 |
                                   settings->standby_power_off_option << 2 |
                                   (settings->startup_animation ? 0 : PANEL_PLAIN_START) |
                                   (settings->style_flags & PANEL_STYLE_BIT));
    second[LONG_PRESS_BYTE] = settings->long_press_action & LONG_PRESS_MASK;
    second[BLUETOOTH_VOLUME_BYTE] = settings->bluetooth_volume < SETTINGS_VOLUME_MAX
                                        ? settings->bluetooth_volume
                                        : (uint8_t)SETTINGS_VOLUME_MAX;
}

static void encode_values(const Settings *settings, uint8_t *bytes)
{
    bytes[VERSION_FIELD] = VERSION;
    bytes[VERSION_FIELD + 1] = settings->replay_gain_mode | (settings->prevent_clipping ? 4u : 0u) |
                               (settings->battery_percent ? 8u : 0u) |
                               (uint8_t)(settings->usb_connect << 4u);
    bytes[BRIGHTNESS_FIELD] = settings->brightness;
    bytes[TIMEOUT_FIELD] = settings->screen_timeout;
    bytes[GAIN_FIELD] = (uint8_t)settings->gain;
    bytes[OUTPUT_FIELD] = (uint8_t)settings->output;
    bytes[START_FIELD] = (uint8_t)settings->start_screen;
    bytes[SHUFFLE_FIELD] = (uint8_t)settings->shuffle;
    bytes[REPEAT_FIELD] = (uint8_t)settings->repeat;
    bytes[VOLUME_FIELD] = settings->volume;
    bytes[AUTO_OFF_FIELD] = settings->auto_off;
    bytes[USB_MODE_FIELD] = (uint8_t)settings->usb_mode;
    bytes[DAC_VOLUME_FIELD] = settings->dac_volume;
    bytes[ACCENT_FIELD] = (uint8_t)settings->accent;
    bytes[EQUALIZER_FIELD] = (uint8_t)settings->equalizer;
    bytes[TEXT_SIZE_FIELD] = (uint8_t)settings->text_size;
    bytes[ORIENTATION_FIELD] = (uint8_t)settings->orientation;
    bytes[APPEARANCE_FIELD] = (uint8_t)settings->appearance;
}

void settings_encode(const Settings *settings, uint8_t *bytes)
{
    for (int index = 0; index < SETTINGS_FILE_SIZE; index++) {
        bytes[index] = index < MAGIC_SIZE ? SETTINGS_MAGIC[index] : 0;
    }
    encode_values(settings, bytes);
    for (int band = 0; band < SETTINGS_EQUALIZER_BANDS; band++) {
        bytes[HALF_DB_GAINS_FIELD + band] =
            (uint8_t)(settings->equalizer_gains[band] + SETTINGS_EQUALIZER_GAIN_MAX);
    }
    for (int index = 0; index < SETTINGS_LANGUAGE_LENGTH && settings->language[index] != '\0';
         index++) {
        bytes[LANGUAGE_FIELD + index] = (uint8_t)settings->language[index];
    }
    encode_extension(settings, bytes + EXTENSION_FIELD);
    record_seal(bytes, EXTENSION_CHECKSUM_FIELD);
    encode_second(settings, bytes + SECOND_FIELD);
    record_seal(bytes + SECOND_FIELD, EXTENSION_SIZE);
}

static const uint8_t PRESERVE_FIELDS[][4] = {
    {BRIGHTNESS_FIELD, SETTINGS_BRIGHTNESS_MIN, SETTINGS_BRIGHTNESS_MAX, DEFAULT_BRIGHTNESS},
    {TIMEOUT_FIELD, 0, SCREEN_TIMEOUT_OPTION_COUNT - 1, DEFAULT_TIMEOUT_OPTION},
    {GAIN_FIELD, 0, GAIN_LEVEL_COUNT - 1, GAIN_LOW},
    {OUTPUT_FIELD, 0, OUTPUT_JACK_COUNT - 1, OUTPUT_AUTO},
    {START_FIELD, 0, START_SCREEN_COUNT - 1, START_MAIN_MENU},
    {SHUFFLE_FIELD, 0, SHUFFLE_MODE_COUNT - 1, SHUFFLE_OFF},
    {REPEAT_FIELD, 0, REPEAT_MODE_COUNT - 1, REPEAT_OFF},
    {VOLUME_FIELD, 0, SETTINGS_VOLUME_MAX, DEFAULT_VOLUME},
    {AUTO_OFF_FIELD, 0, AUTO_OFF_OPTION_COUNT - 1, DEFAULT_AUTO_OFF_OPTION},
    {USB_MODE_FIELD, 0, USB_MODE_COUNT - 1, USB_MODE_STORAGE},
    {DAC_VOLUME_FIELD, 0, SETTINGS_VOLUME_MAX, SETTINGS_DEFAULT_DAC_VOLUME},
    {ACCENT_FIELD, 0, ACCENT_COLOR_COUNT - 1, ACCENT_BLUE},
    {EQUALIZER_FIELD, 0, EQUALIZER_PRESET_COUNT - 1, EQUALIZER_OFF},
    {TEXT_SIZE_FIELD, 0, TEXT_SIZE_COUNT - 1, TEXT_SIZE_MEDIUM},
    {ORIENTATION_FIELD, 0, ORIENTATION_COUNT - 1, ORIENTATION_LANDSCAPE},
    {APPEARANCE_FIELD, 0, APPEARANCE_THEME_COUNT - 1, APPEARANCE_NEON_NOIR},
    {EXTENSION_FIELD + SAFE_LEVEL_BYTE, 0, SETTINGS_VOLUME_MAX, SETTINGS_DEFAULT_SAFE_START_VOLUME},
    {EXTENSION_FIELD + TRANSITION_BYTE, SETTINGS_TRANSITION_TENTHS_MIN,
     SETTINGS_TRANSITION_TENTHS_MAX, SETTINGS_DEFAULT_TRANSITION_TENTHS},
    {SECOND_FIELD + BLUETOOTH_VOLUME_BYTE, 0, SETTINGS_VOLUME_MAX,
     SETTINGS_DEFAULT_BLUETOOTH_VOLUME},
};

static void preserve_bits(uint8_t *out, uint8_t saved, uint8_t shift, uint8_t mask, uint8_t count,
                          uint8_t fallback)
{
    uint8_t raw = (uint8_t)((saved >> shift) & mask);
    uint8_t current = (uint8_t)((*out >> shift) & mask);
    if (raw >= count && current == fallback) {
        *out = (uint8_t)((*out & (uint8_t)~(mask << shift)) | (raw << shift));
    }
}

void settings_encode_preserving(const Settings *settings, const uint8_t *base, uint8_t *bytes)
{
    settings_encode(settings, bytes);
    if (base == NULL) {
        return;
    }
    for (unsigned index = 0; index < sizeof PRESERVE_FIELDS / sizeof PRESERVE_FIELDS[0]; index++) {
        uint8_t offset = PRESERVE_FIELDS[index][0];
        uint8_t saved = base[offset];
        if ((saved < PRESERVE_FIELDS[index][1] || saved > PRESERVE_FIELDS[index][2]) &&
            bytes[offset] == PRESERVE_FIELDS[index][3]) {
            bytes[offset] = saved;
        }
    }
    if ((uint8_t)(SETTINGS_SPEED_NORMAL + (int8_t)base[EXTENSION_FIELD + SPEED_BYTE]) >=
            SETTINGS_SPEED_COUNT &&
        bytes[EXTENSION_FIELD + SPEED_BYTE] == 0) {
        bytes[EXTENSION_FIELD + SPEED_BYTE] = base[EXTENSION_FIELD + SPEED_BYTE];
    }
    preserve_bits(bytes + EXTENSION_FIELD + COMFORT_BYTE, base[EXTENSION_FIELD + COMFORT_BYTE],
                  TRANSITION_SHIFT, TRANSITION_MASK, TRACK_TRANSITION_COUNT, TRACK_TRANSITION_OFF);
    preserve_bits(bytes + EXTENSION_FIELD + DAC_FILTER_BYTE,
                  base[EXTENSION_FIELD + DAC_FILTER_BYTE], 0, DAC_FILTER_MASK, DAC_FILTER_COUNT,
                  DAC_FILTER_FAST_LOW_LATENCY);
    preserve_bits(bytes + SECOND_FIELD + PANEL_BYTE, base[SECOND_FIELD + PANEL_BYTE], 2,
                  PANEL_STANDBY_OPTION_MASK, 3, 1);
    bytes[VERSION_FIELD + 1] |= (uint8_t)(base[VERSION_FIELD + 1] & RESERVED_FLAGS_MASK);
    bytes[RETIRED_SKIP_FIELD] = base[RETIRED_SKIP_FIELD];
    bytes[EXTENSION_FIELD + COMFORT_BYTE] |=
        (uint8_t)(base[EXTENSION_FIELD + COMFORT_BYTE] & COMFORT_RESERVED);
    bytes[EXTENSION_FIELD + EXTENSION_RESERVED_BYTE] =
        base[EXTENSION_FIELD + EXTENSION_RESERVED_BYTE];
    record_seal(bytes, EXTENSION_CHECKSUM_FIELD);
    bytes[SECOND_FIELD + PANEL_BYTE] |= (uint8_t)(base[SECOND_FIELD + PANEL_BYTE] & PANEL_RESERVED);
    bytes[SECOND_FIELD + LONG_PRESS_BYTE] |=
        (uint8_t)(base[SECOND_FIELD + LONG_PRESS_BYTE] & (uint8_t)~LONG_PRESS_MASK);
    for (int index = SECOND_RESERVED_BYTE; index < EXTENSION_SIZE; index++) {
        bytes[SECOND_FIELD + index] = base[SECOND_FIELD + index];
    }
    record_seal(bytes + SECOND_FIELD, EXTENSION_SIZE);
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

void settings_buttons_encode(const Settings *settings, uint8_t *bytes)
{
    static const uint8_t magic[] = {'D', 'S', 'B', 'T'};
    for (int index = 0; index < SETTINGS_BUTTONS_FILE_SIZE; index++) {
        bytes[index] = index < 4 ? magic[index] : 0;
    }
    bytes[4] = 1;
    bytes[5] = PLAYBACK_BUTTON_COUNT;
    bytes[BUTTONS_FLAGS_FIELD] = settings->headset_hold_volume ? HEADSET_HOLD_VOLUME_BIT : 0;
    for (int index = 0; index < PLAYBACK_BUTTON_COUNT; index++) {
        bytes[8 + index] = (uint8_t)settings_button_action(settings, (PlaybackButton)index);
    }
    record_seal(bytes, 28);
}

void settings_buttons_encode_preserving(const Settings *settings, const uint8_t *base,
                                        uint8_t *bytes)
{
    settings_buttons_encode(settings, bytes);
    if (base == NULL) {
        return;
    }
    bytes[BUTTONS_FLAGS_FIELD] |=
        (uint8_t)(base[BUTTONS_FLAGS_FIELD] & (uint8_t)~HEADSET_HOLD_VOLUME_BIT);
    bytes[7] = base[7];
    for (int index = 0; index < PLAYBACK_BUTTON_COUNT; index++) {
        if (base[8 + index] >= BUTTON_ACTION_COUNT && bytes[8 + index] == BUTTON_ACTION_DEFAULT) {
            bytes[8 + index] = base[8 + index];
        }
    }
    for (int index = 8 + PLAYBACK_BUTTON_COUNT; index < 28; index++) {
        bytes[index] = base[index];
    }
    record_seal(bytes, 28);
}

uint16_t settings_speed_percent(int option)
{
    static const uint16_t PERCENT[SETTINGS_SPEED_COUNT] = {50,  75,  100, 125, 150,
                                                           175, 200, 250, 300};
    return option >= 0 && option < SETTINGS_SPEED_COUNT ? PERCENT[option]
                                                        : PERCENT[SETTINGS_SPEED_NORMAL];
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

void settings_set_now_playing_style(Settings *settings, NowPlayingStyle style)
{
    unsigned value = (unsigned)style < NOW_PLAYING_STYLE_COUNT ? (unsigned)style : 0;
    settings->status_items =
        (uint8_t)((settings->status_items & (uint8_t)~CASSETTE_BIT) | ((value & 1) << 5));
    settings->style_flags = (uint8_t)((((value >> 1) & 1) << 7) | (((value >> 2) & 1) << 6));
}
