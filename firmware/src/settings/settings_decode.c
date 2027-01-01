#include "settings/settings.h"

#include "core/format_chain.h"
#include "core/record.h"
#include "settings_format.h"

static const FormatChain CHAIN = {.current = VERSION, .steps = NULL};

static uint8_t menu_item(const uint8_t *packed, int index)
{
    return (packed[index / 2] >> (NIBBLE_BITS * (index & 1))) & NIBBLE_MASK;
}

static int home_stored_count(const uint8_t *packed)
{
    unsigned seen = 0;
    int count = 0;
    for (int index = 0; index < SETTINGS_HOME_ORDER_SLOTS; index++) {
        seen |= 1u << menu_item(packed, index);
        count = seen == (2u << index) - 1 ? index + 1 : count;
    }
    for (int index = count; index < SETTINGS_HOME_ORDER_SLOTS; index++) {
        if (menu_item(packed, index) != 0) {
            return 0;
        }
    }
    return count;
}

bool settings_home_unpack(const uint8_t *packed, int item_count, uint8_t *order, uint16_t *hidden)
{
    int stored = home_stored_count(packed);
    unsigned mask = packed[HOME_HIDDEN_PACKED] | (unsigned)packed[HOME_HIDDEN_PACKED + 1] << 8;
    unsigned hideable = ((1u << stored) - 1) & ~(1u << SETTINGS_HOME_SETTINGS_ITEM);
    if (stored < SETTINGS_HOME_FIRST_ITEM_COUNT || (mask & ~hideable) != 0) {
        return false;
    }
    int count = 0;
    for (int index = 0; index < stored; index++) {
        uint8_t item = menu_item(packed, index);
        if (item < item_count) {
            order[count++] = item;
        }
    }
    for (; count < item_count; count++) {
        order[count] = (uint8_t)count;
    }
    *hidden = (uint16_t)(mask & ((1u << item_count) - 1));
    return true;
}

static uint8_t pick_bounded(unsigned value, unsigned limit, unsigned fallback)
{
    return (uint8_t)(value < limit ? value : fallback);
}

static uint8_t pick_range(unsigned value, unsigned low, unsigned high, unsigned fallback)
{
    return (uint8_t)(value >= low && value <= high ? value : fallback);
}

static bool magic_valid(const uint8_t *bytes)
{
    for (int index = 0; index < MAGIC_SIZE; index++) {
        if (bytes[index] != SETTINGS_MAGIC[index]) {
            return false;
        }
    }
    return true;
}

static bool header_valid(const uint8_t *bytes)
{
    return magic_valid(bytes) && bytes[VERSION_FIELD] == VERSION &&
           record_sealed(bytes, EXTENSION_CHECKSUM_FIELD) &&
           record_sealed(bytes + SECOND_FIELD, EXTENSION_SIZE);
}

static bool is_code_character(uint8_t byte)
{
    return (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') ||
           (byte >= '0' && byte <= '9') || byte == '-';
}

static bool language_valid(const uint8_t *bytes)
{
    bool ended = false;
    for (int index = 0; index < SETTINGS_LANGUAGE_LENGTH; index++) {
        uint8_t byte = bytes[LANGUAGE_FIELD + index];
        if (byte != 0 && (ended || !is_code_character(byte))) {
            return false;
        }
        ended = byte == 0;
    }
    return true;
}

static void decode_loudness(uint8_t saved, ReplayGainChoice *choice)
{
    int preamp = saved & NIBBLE_MASK;
    int untagged = saved >> LOUDNESS_UNTAGGED_SHIFT & LOUDNESS_UNTAGGED_MASK;
    if (saved >= LOUDNESS_CHOSEN && preamp < REPLAY_GAIN_PREAMP_COUNT &&
        untagged < REPLAY_GAIN_UNTAGGED_COUNT) {
        choice->preamp = (int8_t)(preamp + REPLAY_GAIN_PREAMP_MIN);
        choice->untagged = (uint8_t)untagged;
    }
}

static void decode_values(const uint8_t *bytes, Settings *settings)
{
    uint8_t flags = bytes[VERSION_FIELD + 1];
    settings->brightness = pick_range(bytes[BRIGHTNESS_FIELD], SETTINGS_BRIGHTNESS_MIN,
                                      SETTINGS_BRIGHTNESS_MAX, settings->brightness);
    settings->screen_timeout =
        pick_bounded(bytes[TIMEOUT_FIELD], SCREEN_TIMEOUT_OPTION_COUNT, settings->screen_timeout);
    settings->gain = (GainLevel)pick_bounded(bytes[GAIN_FIELD], GAIN_LEVEL_COUNT, settings->gain);
    uint8_t output = pick_bounded(bytes[OUTPUT_FIELD], OUTPUT_JACK_COUNT, settings->output);
    settings->output = (OutputJack)(output < OUTPUT_CHOICE_COUNT ? output : OUTPUT_SINGLE_ENDED);
    settings->start_screen =
        (StartScreen)pick_bounded(bytes[START_FIELD], START_SCREEN_COUNT, settings->start_screen);
    settings->shuffle =
        (ShuffleMode)pick_bounded(bytes[SHUFFLE_FIELD], SHUFFLE_MODE_COUNT, settings->shuffle);
    settings->repeat =
        (RepeatMode)pick_bounded(bytes[REPEAT_FIELD], REPEAT_MODE_COUNT, settings->repeat);
    settings->volume = pick_range(bytes[VOLUME_FIELD], 0, SETTINGS_VOLUME_MAX, settings->volume);
    settings->auto_off =
        pick_bounded(bytes[AUTO_OFF_FIELD], AUTO_OFF_OPTION_COUNT, settings->auto_off);
    settings->usb_mode =
        (UsbMode)pick_bounded(bytes[USB_MODE_FIELD], USB_MODE_COUNT, settings->usb_mode);
    settings->dac_volume =
        pick_range(bytes[DAC_VOLUME_FIELD], 0, SETTINGS_VOLUME_MAX, settings->dac_volume);
    settings->accent =
        (AccentColor)pick_bounded(bytes[ACCENT_FIELD], ACCENT_COLOR_COUNT, settings->accent);
    settings->equalizer = (EqualizerPreset)pick_bounded(
        bytes[EQUALIZER_FIELD], EQUALIZER_PRESET_COUNT, settings->equalizer);
    settings->text_size =
        (TextSize)pick_bounded(bytes[TEXT_SIZE_FIELD], TEXT_SIZE_COUNT, settings->text_size);
    settings->orientation = (Orientation)pick_bounded(bytes[ORIENTATION_FIELD], ORIENTATION_COUNT,
                                                      settings->orientation);
    settings->appearance = (AppearanceTheme)pick_bounded(
        bytes[APPEARANCE_FIELD], APPEARANCE_THEME_COUNT, settings->appearance);
    settings->replay_gain.mode = flags & 3u;
    settings->replay_gain.prevent_clipping = (flags & 4u) != 0;
    decode_loudness(bytes[LOUDNESS_FIELD], &settings->replay_gain);
    settings->battery_percent = (flags & 8u) != 0;
    settings->usb_connect =
        (UsbConnect)pick_bounded(flags >> 4u & 3u, USB_CONNECT_COUNT, settings->usb_connect);
}

static void decode_gains_and_language(const uint8_t *bytes, Settings *settings)
{
    for (int band = 0; band < SETTINGS_EQUALIZER_BANDS; band++) {
        uint8_t stored = bytes[HALF_DB_GAINS_FIELD + band];
        if (stored <= 2 * SETTINGS_EQUALIZER_GAIN_MAX) {
            settings->equalizer_gains[band] = (int8_t)(stored - SETTINGS_EQUALIZER_GAIN_MAX);
        }
    }
    if (language_valid(bytes)) {
        for (int index = 0; index < SETTINGS_LANGUAGE_LENGTH; index++) {
            settings->language[index] = (char)bytes[LANGUAGE_FIELD + index];
        }
    }
}

static bool decode_extension(const uint8_t *extension, Settings *settings)
{
    uint8_t comfort = extension[COMFORT_BYTE];
    int16_t offset = settings_clock_offset(extension);
    uint8_t speed = (uint8_t)(SETTINGS_SPEED_NORMAL + (int8_t)extension[SPEED_BYTE]);
    uint8_t order[SETTINGS_HOME_ORDER_SLOTS];
    uint16_t hidden = 0;
    settings->status_items = extension[STATUS_ITEMS_BYTE] & STATUS_ITEMS_BITS;
    settings->battery_care =
        (uint8_t)((extension[BATTERY_CARE_BYTE] & BATTERY_CARE_MASK) >> BATTERY_CARE_SHIFT);
    settings->rewind_on_resume = (comfort & REWIND_BIT) != 0;
    settings->safe_start_volume = (comfort & SAFE_START_BIT) != 0;
    settings->clock_24h = (comfort & CLOCK_24H_BIT) != 0;
    settings->track_transition =
        (TrackTransition)pick_bounded((comfort >> TRANSITION_SHIFT) & TRANSITION_MASK,
                                      TRACK_TRANSITION_COUNT, settings->track_transition);
    if (offset >= -720 && offset <= 840) {
        settings->clock_offset_minutes = offset;
    }
    settings->power_on_flags = extension[POWER_ON_BYTE] & POWER_ON_BITS;
    settings->safe_start_volume_level = pick_range(
        extension[SAFE_LEVEL_BYTE], 0, SETTINGS_VOLUME_MAX, settings->safe_start_volume_level);
    settings->transition_tenths =
        pick_range(extension[TRANSITION_BYTE], SETTINGS_TRANSITION_TENTHS_MIN,
                   SETTINGS_TRANSITION_TENTHS_MAX, settings->transition_tenths);
    settings->playback_speed = pick_bounded(speed, SETTINGS_SPEED_COUNT, settings->playback_speed);
    settings->style_flags = extension[STYLE_FLAGS_BYTE] & STYLE_HIGH_BIT;
    bool home_valid = settings_home_unpack(extension + HOME_ORDER_BYTE, SETTINGS_HOME_ORDER_SLOTS,
                                           order, &hidden);
    if (home_valid) {
        for (int index = 0; index < SETTINGS_HOME_ORDER_SLOTS; index++) {
            settings->home_order[index] = order[index];
        }
        settings->home_order[SETTINGS_HOME_SHUFFLE_ITEM] = SETTINGS_HOME_SHUFFLE_ITEM;
        settings->home_hidden = (uint16_t)(hidden | (1u << SETTINGS_HOME_SHUFFLE_ITEM));
    }
    settings->dac_filter = pick_bounded(extension[DAC_FILTER_BYTE] & DAC_FILTER_MASK,
                                        DAC_FILTER_COUNT, settings->dac_filter);
    settings->skip_silence = (extension[SPOKEN_BYTE] & SKIP_SILENCE_BIT) != 0;
    settings->speech_boost = (extension[SPOKEN_BYTE] & SPEECH_BOOST_BIT) != 0;
    settings->crossfeed = (extension[CROSSFEED_BYTE] >> CROSSFEED_SHIFT) & CROSSFEED_MASK;
    return home_valid;
}

static void read_options(uint8_t options, Settings *settings)
{
    settings->reverse_stereo = (options & REVERSE_STEREO_BIT) != 0;
    settings->hide_back_hint = (options & HIDE_BACK_HINT_BIT) != 0;
    settings->hide_wheel_feedback = (options & HIDE_WHEEL_FEEDBACK_BIT) != 0;
    settings->slow_wheel = (options & SLOW_WHEEL_BIT) != 0;
    settings->manual_scan = (options & MANUAL_SCAN_BIT) != 0;
    settings->fine_volume = (options & FINE_VOLUME_BIT) != 0;
    settings->stereo_width = (options >> STEREO_WIDTH_SHIFT) & STEREO_WIDTH_MASK;
}

static void read_home_shuffle(uint8_t byte, Settings *settings)
{
    uint8_t raw = byte & HOME_SHUFFLE_POS_MASK;
    int position = raw <= SETTINGS_HOME_SHUFFLE_ITEM ? SETTINGS_HOME_SHUFFLE_ITEM - raw
                                                     : SETTINGS_HOME_SHUFFLE_ITEM;
    for (int index = SETTINGS_HOME_SHUFFLE_ITEM; index > position; index--) {
        settings->home_order[index] = settings->home_order[index - 1];
    }
    settings->home_order[position] = SETTINGS_HOME_SHUFFLE_ITEM;
    if ((byte & HOME_SHUFFLE_SHOWN_BIT) != 0) {
        settings->home_hidden &= (uint16_t)~(1u << SETTINGS_HOME_SHUFFLE_ITEM);
    } else {
        settings->home_hidden |= (uint16_t)(1u << SETTINGS_HOME_SHUFFLE_ITEM);
    }
}

static int home_place(const Settings *settings, uint8_t item)
{
    int place = 0;
    while (place < SETTINGS_HOME_BOOKS_ITEM && settings->home_order[place] != item) {
        place++;
    }
    return place;
}

static void read_home_books(uint8_t byte, Settings *settings)
{
    int place = (byte & HOME_BOOKS_PLACE_MASK) - 1;
    if (place < 0 || place >= SETTINGS_HOME_ITEM_COUNT) {
        place = home_place(settings, SETTINGS_HOME_SETTINGS_ITEM);
    }
    for (int index = SETTINGS_HOME_BOOKS_ITEM; index > place; index--) {
        settings->home_order[index] = settings->home_order[index - 1];
    }
    settings->home_order[place] = SETTINGS_HOME_BOOKS_ITEM;
    if ((byte & HOME_BOOKS_HIDDEN_BIT) != 0) {
        settings->home_hidden |= (uint16_t)(1u << SETTINGS_HOME_BOOKS_ITEM);
    }
}

static void read_music(const uint8_t *second, Settings *settings)
{
    unsigned mask = second[MUSIC_HIDDEN_BYTE] | (unsigned)second[MUSIC_HIDDEN_BYTE + 1] << 8;
    if ((mask & ~(unsigned)MUSIC_ITEM_MASK) != MUSIC_CUSTOM_BIT ||
        (mask & SETTINGS_MUSIC_CORE_MASK) == SETTINGS_MUSIC_CORE_MASK) {
        return;
    }
    const uint8_t *order = second + MUSIC_ORDER_BYTE;
    unsigned seen = 0;
    for (int index = 0; index < SETTINGS_MUSIC_ITEM_COUNT; index++) {
        seen |= 1u << menu_item(order, index);
    }
    if (seen == MUSIC_ITEM_MASK) {
        settings->music_custom = true;
        settings->music_hidden = (uint16_t)(mask & MUSIC_ITEM_MASK);
        for (int index = 0; index < SETTINGS_MUSIC_ITEM_COUNT; index++) {
            settings->music_order[index] = menu_item(order, index);
        }
    }
}

static void read_second(const uint8_t *second, Settings *settings, bool home_valid)
{
    settings->status_bar_compact = (second[PANEL_BYTE] & 1u) != 0;
    settings->standby_enabled = (second[PANEL_BYTE] & 2u) != 0;
    settings->standby_power_off_option = pick_bounded(
        second[PANEL_BYTE] >> 2 & PANEL_STANDBY_OPTION_MASK, 3, settings->standby_power_off_option);
    settings->startup_animation = (second[PANEL_BYTE] & PANEL_PLAIN_START) == 0;
    settings->hold_back_opens_start = (second[PANEL_BYTE] & PANEL_HOLD_BACK_START) != 0;
    settings->style_flags |= second[PANEL_BYTE] & PANEL_STYLE_BIT;
    settings->status_clock = (second[PANEL_BYTE] & PANEL_HIDE_CLOCK) == 0;
    read_options(second[OPTIONS_BYTE], settings);
    read_music(second, settings);
    if (home_valid) {
        read_home_shuffle(second[HOME_SHUFFLE_BYTE], settings);
    }
    settings->long_press_action = second[LONG_PRESS_BYTE] & LONG_PRESS_MASK;
    settings->guide_revision = (uint8_t)((second[LONG_PRESS_BYTE] >> GUIDE_REVISION_SHIFT) |
                                         ((second[HOME_SHUFFLE_BYTE] >> GUIDE_HIGH_SHIFT) << 2));
    settings->large_volume =
        !settings->fine_volume && (second[LONG_PRESS_BYTE] & LARGE_VOLUME_BIT) != 0;
    settings->folder_titles = (second[LONG_PRESS_BYTE] & FOLDER_FILE_NAMES_BIT) == 0;
    settings->song_list_artists = (second[LONG_PRESS_BYTE] & HIDE_SONG_ARTISTS_BIT) == 0;
    settings->bluetooth_volume = pick_range(second[BLUETOOTH_VOLUME_BYTE], 0, SETTINGS_VOLUME_MAX,
                                            settings->bluetooth_volume);
    settings->dac_screen_timeout = (second[SCREEN_TRANSITION_BYTE] & DAC_SCREEN_TIMEOUT_BIT) != 0;
    settings->usb_audio = second[USB_AUDIO_BYTE];
    settings->genre_view_artists = (second[SCREEN_TRANSITION_BYTE] & GENRE_VIEW_ARTISTS_BIT) != 0;
    settings->everscroll = (second[SCREEN_TRANSITION_BYTE] & NO_EVERSCROLL_BIT) == 0;
    settings->button_hints = (second[SCREEN_TRANSITION_BYTE] & HIDE_HINTS_BIT) == 0;
    settings->covers_across = (second[SCREEN_TRANSITION_BYTE] & COVERS_ACROSS_BIT) != 0;
    settings->screen_transition =
        pick_bounded(second[SCREEN_TRANSITION_BYTE] & SCREEN_TRANSITION_MASK,
                     SCREEN_TRANSITION_COUNT, SCREEN_TRANSITION_HORIZONTAL);
}

static bool decode_current(const uint8_t *bytes, uint32_t length, Settings *settings);

static bool decode_older(const uint8_t *bytes, uint32_t length, Settings *settings)
{
    uint8_t upgraded[SETTINGS_FILE_CAPACITY];
    if (length > sizeof upgraded) {
        return false;
    }
    for (uint32_t index = 0; index < length; index++) {
        upgraded[index] = bytes[index];
    }
    FormatBytes file = {.bytes = upgraded, .length = length, .capacity = sizeof upgraded};
    return format_upgrade(&CHAIN, bytes[VERSION_FIELD], &file) &&
           decode_current(upgraded, file.length, settings);
}

bool settings_decode(const uint8_t *bytes, uint32_t length, Settings *settings)
{
    if (VERSION > 1 && length > VERSION_FIELD && magic_valid(bytes) && bytes[VERSION_FIELD] != 0 &&
        bytes[VERSION_FIELD] < VERSION) {
        return decode_older(bytes, length, settings);
    }
    return decode_current(bytes, length, settings);
}

static bool decode_current(const uint8_t *bytes, uint32_t length, Settings *settings)
{
    if (length < SETTINGS_FILE_SIZE || !header_valid(bytes)) {
        return false;
    }
    *settings = settings_defaults();
    decode_values(bytes, settings);
    decode_gains_and_language(bytes, settings);
    bool home_valid = decode_extension(bytes + EXTENSION_FIELD, settings);
    read_second(bytes + SECOND_FIELD, settings, home_valid);
    if (home_valid) {
        read_home_books(bytes[EXTENSION_FIELD + HOME_BOOKS_BYTE], settings);
    }
    return true;
}

bool settings_buttons_decode(const uint8_t *bytes, uint32_t length, Settings *settings)
{
    if (length != SETTINGS_BUTTONS_FILE_SIZE || bytes[0] != 'D' || bytes[1] != 'S' ||
        bytes[2] != 'B' || bytes[3] != 'T' || bytes[4] != SETTINGS_BUTTONS_FORMAT_VERSION ||
        bytes[5] != PLAYBACK_BUTTON_COUNT || !record_sealed(bytes, 28)) {
        return false;
    }
    for (int index = 0; index < PLAYBACK_BUTTON_COUNT; index++) {
        settings->button_actions[index] =
            pick_bounded(bytes[8 + index], BUTTON_ACTION_COUNT, BUTTON_ACTION_DEFAULT);
    }
    settings->volume_chords[0] = pick_bounded(bytes[16], BUTTON_CHORD_COUNT, BUTTON_CHORD_DEFAULT);
    settings->volume_chords[1] = pick_bounded(bytes[17], BUTTON_CHORD_COUNT, BUTTON_CHORD_DEFAULT);
    settings->headset_hold_volume = (bytes[BUTTONS_FLAGS_FIELD] & HEADSET_HOLD_VOLUME_BIT) != 0;
    settings->buttons_wake =
        ((bytes[BUTTONS_FLAGS_FIELD] & BUTTONS_WAKE_CHANGED_BIT) != 0) != BOARD_INPUT_HAS_WHEEL;
#if BOARD_INPUT_HAS_WHEEL
    for (int index = 0; index < WHEEL_BUTTON_COUNT; index++) {
        settings->wheel_buttons[index] =
            pick_bounded(bytes[BUTTONS_WHEEL_FIELD + index],
                         settings_wheel_choices((WheelButton)index), BUTTON_ACTION_DEFAULT);
    }
#endif
    return true;
}
