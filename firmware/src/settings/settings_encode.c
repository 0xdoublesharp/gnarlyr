#include "settings/settings.h"

#include <stddef.h>

#include "core/record.h"
#include "core/seam.h"
#include "settings_format.h"

static void encode_menu(uint8_t *packed, const uint8_t *order, int count, uint16_t hidden)
{
    for (int index = 0; index < count; index += 2) {
        *packed++ = (uint8_t)(order[index] | order[index + 1] << NIBBLE_BITS);
    }
    packed[0] = (uint8_t)hidden;
    packed[1] = (uint8_t)(hidden >> 8);
}

static int home_books_hidden(const Settings *settings)
{
    return (settings->home_hidden & (1u << SETTINGS_HOME_BOOKS_ITEM)) != 0 ? HOME_BOOKS_HIDDEN_BIT
                                                                           : 0;
}

static uint8_t encode_home(const Settings *settings, uint8_t *extension)
{
    uint8_t order[SETTINGS_HOME_ORDER_SLOTS];
    uint8_t shuffle = SETTINGS_HOME_SHUFFLE_ITEM;
    int books = 0;
    int count = 0;
    for (int index = 0; index < SETTINGS_HOME_ITEM_COUNT; index++) {
        uint8_t item = settings->home_order[index];
        if (item == SETTINGS_HOME_SHUFFLE_ITEM) {
            shuffle = (uint8_t)count;
        } else if (item == SETTINGS_HOME_BOOKS_ITEM) {
            books = index + 1;
        } else if (count < SETTINGS_HOME_ORDER_SLOTS) {
            books = item == SETTINGS_HOME_SETTINGS_ITEM && books == index ? 0 : books;
            order[count++] = item;
        }
    }
    extension[HOME_BOOKS_BYTE] = (uint8_t)(books | home_books_hidden(settings));
    encode_menu(extension + HOME_ORDER_BYTE, order, SETTINGS_HOME_ORDER_SLOTS,
                settings->home_hidden & ((1u << SETTINGS_HOME_ORDER_SLOTS) - 1));
    return shuffle;
}

static uint8_t encode_extension(const Settings *settings, uint8_t *extension)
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
    extension[DAC_FILTER_BYTE] |= (uint8_t)(settings->dac_filter & DAC_FILTER_MASK);
    extension[SPOKEN_BYTE] |= (uint8_t)((settings->skip_silence ? SKIP_SILENCE_BIT : 0) |
                                        (settings->speech_boost ? SPEECH_BOOST_BIT : 0));
    extension[CROSSFEED_BYTE] |=
        (uint8_t)((settings->crossfeed & CROSSFEED_MASK) << CROSSFEED_SHIFT);
    extension[STYLE_FLAGS_BYTE] |= (uint8_t)(settings->style_flags & STYLE_HIGH_BIT);
    extension[BATTERY_CARE_BYTE] |=
        (uint8_t)((settings->battery_care << BATTERY_CARE_SHIFT) & BATTERY_CARE_MASK);
    return encode_home(settings, extension);
}

static void encode_second(const Settings *settings, uint8_t *second, uint8_t shuffle_pos)
{
    second[PANEL_BYTE] = (uint8_t)(settings->status_bar_compact | settings->standby_enabled << 1 |
                                   settings->standby_power_off_option << 2 |
                                   (settings->startup_animation ? 0 : PANEL_PLAIN_START) |
                                   (settings->hold_back_opens_start ? PANEL_HOLD_BACK_START : 0) |
                                   (settings->style_flags & PANEL_STYLE_BIT) |
                                   (settings->status_clock ? 0 : PANEL_HIDE_CLOCK));
    second[OPTIONS_BYTE] =
        (settings->reverse_stereo ? REVERSE_STEREO_BIT : 0) |
        (settings->hide_back_hint ? HIDE_BACK_HINT_BIT : 0) |
        (settings->hide_wheel_feedback ? HIDE_WHEEL_FEEDBACK_BIT : 0) |
        (settings->slow_wheel ? SLOW_WHEEL_BIT : 0) |
        (settings->manual_scan ? MANUAL_SCAN_BIT : 0) |
        (settings->fine_volume ? FINE_VOLUME_BIT : 0) |
        (uint8_t)((settings->stereo_width & STEREO_WIDTH_MASK) << STEREO_WIDTH_SHIFT);
    if (settings->music_custom) {
        encode_menu(second + MUSIC_ORDER_BYTE, settings->music_order, SETTINGS_MUSIC_ITEM_COUNT,
                    settings->music_hidden | MUSIC_CUSTOM_BIT);
    }
    second[HOME_SHUFFLE_BYTE] =
        (uint8_t)((SETTINGS_HOME_SHUFFLE_ITEM - shuffle_pos) |
                  ((settings->home_hidden & (1u << SETTINGS_HOME_SHUFFLE_ITEM)) == 0
                       ? HOME_SHUFFLE_SHOWN_BIT
                       : 0));
    second[LONG_PRESS_BYTE] = (settings->long_press_action & LONG_PRESS_MASK) |
                              (settings->large_volume ? LARGE_VOLUME_BIT : 0) |
                              (settings->folder_titles ? 0 : FOLDER_FILE_NAMES_BIT) |
                              (settings->song_list_artists ? 0 : HIDE_SONG_ARTISTS_BIT);
    second[BLUETOOTH_VOLUME_BYTE] = settings->bluetooth_volume < SETTINGS_VOLUME_MAX
                                        ? settings->bluetooth_volume
                                        : (uint8_t)SETTINGS_VOLUME_MAX;
    second[SCREEN_TRANSITION_BYTE] = (settings->screen_transition & SCREEN_TRANSITION_MASK) |
                                     (settings->dac_screen_timeout ? DAC_SCREEN_TIMEOUT_BIT : 0) |
                                     (settings->genre_view_artists ? GENRE_VIEW_ARTISTS_BIT : 0) |
                                     (settings->everscroll ? 0 : NO_EVERSCROLL_BIT) |
                                     (settings->button_hints ? 0 : HIDE_HINTS_BIT) |
                                     (settings->covers_across ? COVERS_ACROSS_BIT : 0);
    second[USB_AUDIO_BYTE] = settings->usb_audio;
}

static uint8_t encode_loudness(ReplayGainChoice choice)
{
    if (choice.preamp == 0 && choice.untagged == 0) {
        return 0;
    }
    return (uint8_t)(LOUDNESS_CHOSEN | (choice.preamp - REPLAY_GAIN_PREAMP_MIN) |
                     choice.untagged << LOUDNESS_UNTAGGED_SHIFT);
}

static void encode_values(const Settings *settings, uint8_t *bytes)
{
    bytes[VERSION_FIELD] = VERSION;
    bytes[VERSION_FIELD + 1] =
        settings->replay_gain.mode | (settings->replay_gain.prevent_clipping ? 4u : 0u) |
        (settings->battery_percent ? 8u : 0u) | (uint8_t)(settings->usb_connect << 4u);
    bytes[LOUDNESS_FIELD] = encode_loudness(settings->replay_gain);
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

static void seal_blocks(uint8_t *bytes)
{
    record_seal(bytes, EXTENSION_CHECKSUM_FIELD);
    record_seal(bytes + SECOND_FIELD, EXTENSION_SIZE);
}

static void encode_body(const Settings *settings, uint8_t *bytes)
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
    uint8_t shuffle_pos = encode_extension(settings, bytes + EXTENSION_FIELD);
    encode_second(settings, bytes + SECOND_FIELD, shuffle_pos);
}

CORE_COLD void settings_encode(const Settings *settings, uint8_t *bytes)
{
    encode_body(settings, bytes);
    seal_blocks(bytes);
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
    {ORIENTATION_FIELD, 0, ORIENTATION_COUNT - 1, ORIENTATION_DEFAULT},
    {APPEARANCE_FIELD, 0, APPEARANCE_THEME_COUNT - 1, APPEARANCE_DEFAULT},
    {LOUDNESS_FIELD, LOUDNESS_CHOSEN, LOUDNESS_LAST, 0},
    {EXTENSION_FIELD + SAFE_LEVEL_BYTE, 0, SETTINGS_VOLUME_MAX, SETTINGS_DEFAULT_SAFE_START_VOLUME},
    {EXTENSION_FIELD + TRANSITION_BYTE, SETTINGS_TRANSITION_TENTHS_MIN,
     SETTINGS_TRANSITION_TENTHS_MAX, SETTINGS_DEFAULT_TRANSITION_TENTHS},
    {SECOND_FIELD + BLUETOOTH_VOLUME_BYTE, 0, SETTINGS_VOLUME_MAX,
     SETTINGS_DEFAULT_BLUETOOTH_VOLUME},
};

static const uint8_t PRESERVE_BITFIELDS[][5] = {
    {EXTENSION_FIELD + COMFORT_BYTE, TRANSITION_SHIFT, TRANSITION_MASK, TRACK_TRANSITION_COUNT,
     TRACK_TRANSITION_OFF},
    {EXTENSION_FIELD + DAC_FILTER_BYTE, 0, DAC_FILTER_MASK, DAC_FILTER_COUNT,
     DAC_FILTER_FAST_LOW_LATENCY},
    {SECOND_FIELD + PANEL_BYTE, 2, PANEL_STANDBY_OPTION_MASK, 3, 1},
    {SECOND_FIELD + SCREEN_TRANSITION_BYTE, 0, SCREEN_TRANSITION_MASK, SCREEN_TRANSITION_COUNT,
     SCREEN_TRANSITION_HORIZONTAL},
    {SECOND_FIELD + HOME_SHUFFLE_BYTE, 0, HOME_SHUFFLE_POS_MASK, SETTINGS_HOME_SHUFFLE_ITEM + 1, 0},
};

static const uint8_t PRESERVE_MASKS[][2] = {
    {VERSION_FIELD + 1, RESERVED_FLAGS_MASK},
    {EXTENSION_FIELD + COMFORT_BYTE, COMFORT_RESERVED},
    {EXTENSION_FIELD + HOME_BOOKS_BYTE, (uint8_t)~(HOME_BOOKS_PLACE_MASK | HOME_BOOKS_HIDDEN_BIT)},
    {SECOND_FIELD + LONG_PRESS_BYTE, (uint8_t)~(LONG_PRESS_MASK | LARGE_VOLUME_BIT |
                                                FOLDER_FILE_NAMES_BIT | HIDE_SONG_ARTISTS_BIT)},
    {SECOND_FIELD + HOME_SHUFFLE_BYTE, (uint8_t)~(HOME_SHUFFLE_POS_MASK | HOME_SHUFFLE_SHOWN_BIT)},
};

CORE_COLD void settings_encode_preserving(const Settings *settings, const uint8_t *base,
                                          uint8_t *bytes)
{
    encode_body(settings, bytes);
    if (base != NULL) {
        for (unsigned index = 0; index < sizeof PRESERVE_FIELDS / sizeof PRESERVE_FIELDS[0];
             index++) {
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
        for (unsigned index = 0; index < sizeof PRESERVE_BITFIELDS / sizeof PRESERVE_BITFIELDS[0];
             index++) {
            const uint8_t *field = PRESERVE_BITFIELDS[index];
            uint8_t offset = field[0];
            uint8_t shift = field[1];
            uint8_t mask = field[2];
            uint8_t raw = (uint8_t)((base[offset] >> shift) & mask);
            uint8_t current = (uint8_t)((bytes[offset] >> shift) & mask);
            if (raw >= field[3] && current == field[4]) {
                bytes[offset] =
                    (uint8_t)((bytes[offset] & (uint8_t)~(mask << shift)) | (raw << shift));
            }
        }
        _Static_assert(USB_AUDIO_BYTE + 1 == EXTENSION_SIZE, "the second block is full");
        for (unsigned index = 0; index < sizeof PRESERVE_MASKS / sizeof PRESERVE_MASKS[0];
             index++) {
            uint8_t offset = PRESERVE_MASKS[index][0];
            bytes[offset] |= (uint8_t)(base[offset] & PRESERVE_MASKS[index][1]);
        }
        if (!settings->music_custom) {
            for (int index = MUSIC_ORDER_BYTE; index < HOME_SHUFFLE_BYTE; index++) {
                bytes[SECOND_FIELD + index] = base[SECOND_FIELD + index];
            }
        }
    }
    seal_blocks(bytes);
}
