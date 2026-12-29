#include <string.h>

#include "check.h"
#include "core/hash.h"
#include "settings/settings.h"
#include "settings/usb_audio.h"

enum {
    VERSION_FIELD = 4,
    BUTTONS_FLAGS_FIELD = 6,
    BRIGHTNESS_FIELD = 6,
    USB_MODE_FIELD = 15,
    DAC_VOLUME_FIELD = 16,
    ACCENT_FIELD = 17,
    EQUALIZER_FIELD = 18,
    LANGUAGE_FIELD = 19,
    TEXT_SIZE_FIELD = 24,
    LOUDNESS_FIELD = 25,
    ORIENTATION_FIELD = 26,
    HALF_DB_GAINS_FIELD = 28,
    CURRENT_VERSION = 1,
    EXTENSION_FIELD = 38,
    EXTENSION_CHECKSUM_FIELD = 54,
    SECOND_FIELD = 58,
    LONG_PRESS = 3,
    SECOND_SIZE = 16,
    SECOND_CHECKSUM_FIELD = 74,
    HOME_ORDER_FIELD = EXTENSION_FIELD + 4,
    HOME_BOOKS_FIELD = EXTENSION_FIELD + 15,
    HOME_SHUFFLE_FIELD = SECOND_FIELD + 14,
    HOME_ALL_ITEMS = (1 << SETTINGS_HOME_ITEM_COUNT) - 1,
    VOLUME_FIELD = 13,
    NEVER_OPTION = 6
};

static Settings custom_settings(void)
{
    Settings settings = settings_defaults();
    settings.brightness = 3;
    settings.screen_timeout = 4;
    settings.gain = GAIN_HIGH;
    settings.output = (OutputJack)(OUTPUT_CHOICE_COUNT - 1);
    settings.start_screen = START_FAVORITES;
    settings.shuffle = SHUFFLE_ALBUMS;
    settings.repeat = REPEAT_ONE;
    settings.volume = 42;
    settings.auto_off = 3;
    settings.usb_mode = USB_MODE_DAC;
    settings.dac_volume = 37;
    settings.accent = ACCENT_TEAL;
    settings.equalizer = EQUALIZER_JAZZ;
    settings.equalizer_gains[0] = -20;
    settings.equalizer_gains[2] = 8;
    settings.equalizer_gains[4] = 20;
    settings.equalizer_gains[9] = -3;
    settings.text_size = TEXT_SIZE_LARGE;
    settings.orientation = ORIENTATION_PORTRAIT_FLIPPED;
    return settings;
}

static void rewrite_checksum(uint8_t *bytes)
{
    hash_store(bytes + EXTENSION_CHECKSUM_FIELD,
               hash_update(HASH_START, bytes, EXTENSION_CHECKSUM_FIELD));
    hash_store(bytes + SECOND_CHECKSUM_FIELD,
               hash_update(HASH_START, bytes + SECOND_FIELD, SECOND_SIZE));
}

static void defaults_are_comfortable(void)
{
    Settings settings = settings_defaults();
    CHECK_EQUAL(7, settings.brightness);
    CHECK_EQUAL(30000, settings_screen_timeout_ms(&settings));
    CHECK_EQUAL(GAIN_LOW, settings.gain);
    CHECK_EQUAL(OUTPUT_AUTO, settings.output);
    CHECK_EQUAL(START_MAIN_MENU, settings.start_screen);
    CHECK_EQUAL(SHUFFLE_OFF, settings.shuffle);
    CHECK_EQUAL(REPEAT_OFF, settings.repeat);
    CHECK_EQUAL(13, settings.volume);
    CHECK_EQUAL(5u * 60000u, settings_auto_off_ms(&settings));
    CHECK_EQUAL(USB_MODE_STORAGE, settings.usb_mode);
    CHECK_EQUAL(35, settings.dac_volume);
    CHECK_EQUAL(ACCENT_BLUE, settings.accent);
    CHECK_EQUAL(EQUALIZER_OFF, settings.equalizer);
    for (int band = 0; band < SETTINGS_EQUALIZER_BANDS; band++) {
        CHECK_EQUAL(0, settings.equalizer_gains[band]);
    }
    CHECK_EQUAL(TEXT_SIZE_MEDIUM, settings.text_size);
    CHECK_EQUAL(ORIENTATION_DEFAULT, settings.orientation);
    CHECK(!settings.headset_hold_volume);
}

static void auto_off_options_are_stocks(void)
{
    CHECK_EQUAL(0, settings_auto_off_option_minutes(0));
    CHECK_EQUAL(1, settings_auto_off_option_minutes(1));
    CHECK_EQUAL(5, settings_auto_off_option_minutes(2));
    CHECK_EQUAL(10, settings_auto_off_option_minutes(AUTO_OFF_OPTION_COUNT - 1));
}

static void the_usb_mode_and_dac_volume_are_saved_at_bytes_fifteen_and_sixteen(void)
{
    Settings settings = custom_settings();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    CHECK_EQUAL(CURRENT_VERSION, bytes[VERSION_FIELD]);
    CHECK_EQUAL(USB_MODE_DAC, bytes[USB_MODE_FIELD]);
    CHECK_EQUAL(37, bytes[DAC_VOLUME_FIELD]);
}

static void the_accent_color_is_saved_at_byte_seventeen(void)
{
    Settings settings = custom_settings();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    CHECK_EQUAL(ACCENT_TEAL, bytes[ACCENT_FIELD]);
}

static void an_unknown_accent_color_falls_back_to_default(void)
{
    Settings settings = custom_settings();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    bytes[ACCENT_FIELD] = ACCENT_COLOR_COUNT;
    rewrite_checksum(bytes);
    Settings decoded;
    CHECK(settings_decode(bytes, sizeof bytes, &decoded));
    CHECK_EQUAL(ACCENT_BLUE, decoded.accent);
    CHECK_EQUAL(42, decoded.volume);
}

static void a_saved_balanced_output_needs_a_balanced_jack(void)
{
    Settings settings = custom_settings();
    settings.output = OUTPUT_BALANCED;
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    Settings decoded;
    CHECK(settings_decode(bytes, sizeof bytes, &decoded));
    CHECK_EQUAL(BOARD_AUDIO_HAS_BALANCED ? OUTPUT_BALANCED : OUTPUT_SINGLE_ENDED, decoded.output);
    CHECK_EQUAL(42, decoded.volume);
}

static void a_dac_volume_above_the_top_falls_back_to_default(void)
{
    Settings settings = custom_settings();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    bytes[DAC_VOLUME_FIELD] = SETTINGS_VOLUME_MAX + 1;
    rewrite_checksum(bytes);
    Settings decoded;
    CHECK(settings_decode(bytes, sizeof bytes, &decoded));
    CHECK_EQUAL(SETTINGS_DEFAULT_DAC_VOLUME, decoded.dac_volume);
    CHECK_EQUAL(42, decoded.volume);
}

static void an_unknown_usb_mode_falls_back_to_default(void)
{
    Settings settings = custom_settings();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    bytes[USB_MODE_FIELD] = USB_MODE_COUNT;
    rewrite_checksum(bytes);
    Settings decoded;
    CHECK(settings_decode(bytes, sizeof bytes, &decoded));
    CHECK_EQUAL(USB_MODE_STORAGE, decoded.usb_mode);
    CHECK_EQUAL(42, decoded.volume);
}

static void plugging_in_asks_by_default(void)
{
    CHECK_EQUAL(USB_CONNECT_ASK, settings_defaults().usb_connect);
}

static void every_plug_in_answer_round_trips_in_bits_four_and_five_of_the_flags_byte(void)
{
    static const UsbConnect ANSWERS[] = {USB_CONNECT_ASK, USB_CONNECT_STORAGE, USB_CONNECT_CHARGE};
    static const uint8_t BITS[] = {0x00, 0x10, 0x20};
    for (uint32_t at = 0; at < sizeof ANSWERS / sizeof ANSWERS[0]; at++) {
        Settings chosen = custom_settings();
        chosen.usb_connect = ANSWERS[at];
        chosen.replay_gain.mode = REPLAY_GAIN_ALBUM;
        uint8_t bytes[SETTINGS_FILE_SIZE];
        settings_encode(&chosen, bytes);
        CHECK_EQUAL(CURRENT_VERSION, bytes[VERSION_FIELD]);
        CHECK_EQUAL(BITS[at], bytes[VERSION_FIELD + 1] & 0x30);
        CHECK_EQUAL(0, bytes[VERSION_FIELD + 1] & 0xC8);
        CHECK_EQUAL(USB_MODE_DAC, bytes[USB_MODE_FIELD]);
        Settings restored;
        CHECK(settings_decode(bytes, sizeof bytes, &restored));
        CHECK_EQUAL(ANSWERS[at], restored.usb_connect);
        CHECK_EQUAL(REPLAY_GAIN_ALBUM, restored.replay_gain.mode);
        CHECK(restored.replay_gain.prevent_clipping);
        CHECK_EQUAL(USB_MODE_DAC, restored.usb_mode);
    }
}

static void the_usb_dac_plug_in_answer_is_kept(void)
{
    Settings settings = custom_settings();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    bytes[VERSION_FIELD + 1] = 0x34;
    rewrite_checksum(bytes);
    CHECK(settings_decode(bytes, sizeof bytes, &settings));
    CHECK_EQUAL(USB_CONNECT_DAC, settings.usb_connect);
}

static void the_reserved_plug_in_bits_are_ignored_and_preserved(void)
{
    static const uint8_t FLAGS[] = {0x44, 0x84, 0xC4};
    for (uint32_t at = 0; at < sizeof FLAGS; at++) {
        Settings settings = custom_settings();
        uint8_t bytes[SETTINGS_FILE_SIZE];
        settings_encode(&settings, bytes);
        bytes[VERSION_FIELD + 1] = FLAGS[at];
        rewrite_checksum(bytes);
        Settings decoded;
        CHECK(settings_decode(bytes, sizeof bytes, &decoded));
        CHECK_EQUAL(42, decoded.volume);
        CHECK(decoded.replay_gain.prevent_clipping);
        uint8_t reencoded[SETTINGS_FILE_SIZE];
        settings_encode_preserving(&decoded, bytes, reencoded);
        CHECK_EQUAL(FLAGS[at], reencoded[VERSION_FIELD + 1]);
    }
}

static void every_version_but_one_is_rejected(void)
{
    Settings settings = custom_settings();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    CHECK_EQUAL(CURRENT_VERSION, bytes[VERSION_FIELD]);
    for (int version = 0; version < 256; version++) {
        bytes[VERSION_FIELD] = (uint8_t)version;
        rewrite_checksum(bytes);
        Settings decoded;
        CHECK_EQUAL(version == CURRENT_VERSION, settings_decode(bytes, sizeof bytes, &decoded));
    }
}

static void only_a_later_version_with_the_settings_magic_is_newer(void)
{
    Settings settings = custom_settings();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    CHECK_EQUAL(SETTINGS_FORMAT_VERSION, bytes[VERSION_FIELD]);
    CHECK(!settings_file_newer(bytes, sizeof bytes));
    for (int version = 0; version < 256; version++) {
        bytes[VERSION_FIELD] = (uint8_t)version;
        CHECK_EQUAL(version > SETTINGS_FORMAT_VERSION, settings_file_newer(bytes, sizeof bytes));
    }
    bytes[VERSION_FIELD] = SETTINGS_FORMAT_VERSION + 1;
    CHECK(!settings_file_newer(bytes, VERSION_FIELD));
    bytes[0] = 'X';
    CHECK(!settings_file_newer(bytes, sizeof bytes));
}

static void the_equalizer_is_saved_after_the_dac_volume(void)
{
    Settings settings = custom_settings();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    CHECK_EQUAL(EQUALIZER_JAZZ, bytes[EQUALIZER_FIELD]);
    CHECK_EQUAL(0, bytes[HALF_DB_GAINS_FIELD]);
    CHECK_EQUAL(20, bytes[HALF_DB_GAINS_FIELD + 1]);
    CHECK_EQUAL(28, bytes[HALF_DB_GAINS_FIELD + 2]);
    CHECK_EQUAL(40, bytes[HALF_DB_GAINS_FIELD + 4]);
    CHECK_EQUAL(17, bytes[HALF_DB_GAINS_FIELD + 9]);
    CHECK_EQUAL(0, bytes[LANGUAGE_FIELD]);
}

static void the_text_size_is_saved_at_byte_twenty_four(void)
{
    Settings settings = custom_settings();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    CHECK_EQUAL(TEXT_SIZE_LARGE, bytes[TEXT_SIZE_FIELD]);
    settings.text_size = TEXT_SIZE_SMALL;
    settings_encode(&settings, bytes);
    CHECK_EQUAL(TEXT_SIZE_SMALL, bytes[TEXT_SIZE_FIELD]);
}

static void an_unknown_text_size_falls_back_to_default(void)
{
    Settings settings = custom_settings();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    bytes[TEXT_SIZE_FIELD] = TEXT_SIZE_COUNT;
    rewrite_checksum(bytes);
    Settings decoded;
    CHECK(settings_decode(bytes, sizeof bytes, &decoded));
    CHECK_EQUAL(TEXT_SIZE_MEDIUM, decoded.text_size);
    CHECK_EQUAL(42, decoded.volume);
}

static void the_retired_skip_byte_is_written_as_zero(void)
{
    Settings settings = custom_settings();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    CHECK_EQUAL(0, bytes[LOUDNESS_FIELD]);
}

static void a_volume_above_the_top_falls_back_to_default(void)
{
    Settings settings = custom_settings();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    bytes[VOLUME_FIELD] = SETTINGS_VOLUME_MAX + 1;
    rewrite_checksum(bytes);
    Settings decoded;
    CHECK(settings_decode(bytes, sizeof bytes, &decoded));
    CHECK_EQUAL(settings_defaults().volume, decoded.volume);
    CHECK_EQUAL(3, decoded.brightness);
}

static void a_current_volume_up_to_sixty_is_kept(void)
{
    Settings settings = custom_settings();
    settings.volume = SETTINGS_VOLUME_MAX;
    settings.dac_volume = 1;
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    Settings decoded;
    CHECK(settings_decode(bytes, sizeof bytes, &decoded));
    CHECK_EQUAL(SETTINGS_VOLUME_MAX, decoded.volume);
    CHECK_EQUAL(1, decoded.dac_volume);
}

static void a_saved_skip_songs_choice_still_loads_the_other_settings(void)
{
    Settings original = custom_settings();
    for (uint8_t saved = 0; saved < 3; saved++) {
        uint8_t bytes[SETTINGS_FILE_SIZE];
        settings_encode(&original, bytes);
        bytes[LOUDNESS_FIELD] = saved;
        rewrite_checksum(bytes);
        Settings decoded;
        CHECK(settings_decode(bytes, sizeof bytes, &decoded));
        CHECK_EQUAL(original.text_size, decoded.text_size);
        CHECK_EQUAL(original.orientation, decoded.orientation);
        CHECK_EQUAL(0, decoded.replay_gain.preamp);
        CHECK_EQUAL(0, decoded.replay_gain.untagged);
        uint8_t again[SETTINGS_FILE_SIZE];
        settings_encode(&decoded, again);
        CHECK_EQUAL(0, again[LOUDNESS_FIELD]);
    }
}

static void every_replay_gain_level_is_saved_and_read_back(void)
{
    for (int preamp = REPLAY_GAIN_PREAMP_MIN; preamp <= REPLAY_GAIN_PREAMP_MAX; preamp++) {
        for (int untagged = 0; untagged < REPLAY_GAIN_UNTAGGED_COUNT; untagged++) {
            Settings settings = custom_settings();
            settings.replay_gain.preamp = (int8_t)preamp;
            settings.replay_gain.untagged = (uint8_t)untagged;
            uint8_t bytes[SETTINGS_FILE_SIZE];
            settings_encode(&settings, bytes);
            CHECK_EQUAL(preamp == 0 && untagged == 0, bytes[LOUDNESS_FIELD] == 0);
            uint8_t kept[SETTINGS_FILE_SIZE];
            settings_encode_preserving(&settings, bytes, kept);
            Settings decoded;
            CHECK(settings_decode(kept, sizeof kept, &decoded));
            CHECK_EQUAL(preamp, decoded.replay_gain.preamp);
            CHECK_EQUAL(untagged, decoded.replay_gain.untagged);
        }
    }
}

static void returning_replay_gain_levels_to_zero_replaces_the_saved_choice(void)
{
    Settings settings = custom_settings();
    settings.replay_gain.preamp = REPLAY_GAIN_PREAMP_MAX;
    settings.replay_gain.untagged = REPLAY_GAIN_UNTAGGED_COUNT - 1;
    uint8_t base[SETTINGS_FILE_SIZE];
    settings_encode(&settings, base);
    settings.replay_gain.preamp = 0;
    settings.replay_gain.untagged = 0;
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode_preserving(&settings, base, bytes);
    CHECK_EQUAL(0, bytes[LOUDNESS_FIELD]);
}

static void the_orientation_is_saved_at_byte_twenty_six(void)
{
    Settings settings = custom_settings();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    CHECK_EQUAL(ORIENTATION_PORTRAIT_FLIPPED, bytes[ORIENTATION_FIELD]);
    settings.orientation = ORIENTATION_PORTRAIT;
    settings_encode(&settings, bytes);
    CHECK_EQUAL(ORIENTATION_PORTRAIT, bytes[ORIENTATION_FIELD]);
}

static void saved_orientation_values_keep_their_meaning(void)
{
    CHECK_EQUAL(0, ORIENTATION_LANDSCAPE);
    CHECK_EQUAL(1, ORIENTATION_PORTRAIT);
    CHECK_EQUAL(2, ORIENTATION_PORTRAIT_FLIPPED);
    CHECK_EQUAL(3, ORIENTATION_LANDSCAPE_FLIPPED);
    CHECK(!orientation_is_portrait(ORIENTATION_LANDSCAPE));
    CHECK(!orientation_is_portrait(ORIENTATION_LANDSCAPE_FLIPPED));
    CHECK(orientation_is_portrait(ORIENTATION_PORTRAIT));
    CHECK(orientation_is_portrait(ORIENTATION_PORTRAIT_FLIPPED));
}

static void only_a_board_with_a_front_wheel_starts_in_portrait(void)
{
    CHECK_EQUAL(BOARD_INPUT_HAS_WHEEL ? ORIENTATION_PORTRAIT : ORIENTATION_LANDSCAPE,
                ORIENTATION_DEFAULT);
}

static void a_saved_orientation_wins_over_the_board_default(void)
{
    for (int saved = 0; saved < ORIENTATION_COUNT; saved++) {
        Settings settings = custom_settings();
        settings.orientation = (Orientation)saved;
        uint8_t bytes[SETTINGS_FILE_SIZE];
        settings_encode(&settings, bytes);
        Settings decoded;
        CHECK(settings_decode(bytes, sizeof bytes, &decoded));
        CHECK_EQUAL(saved, decoded.orientation);
    }
}

static void an_unknown_orientation_falls_back_to_default(void)
{
    Settings settings = custom_settings();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    bytes[ORIENTATION_FIELD] = ORIENTATION_COUNT;
    rewrite_checksum(bytes);
    Settings decoded;
    CHECK(settings_decode(bytes, sizeof bytes, &decoded));
    CHECK_EQUAL(ORIENTATION_DEFAULT, decoded.orientation);
    CHECK_EQUAL(42, decoded.volume);
}

static void the_language_code_is_saved_at_bytes_nineteen_to_twenty_three(void)
{
    Settings settings = custom_settings();
    strcpy(settings.language, "pt-BR");
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    CHECK(memcmp(bytes + LANGUAGE_FIELD, "pt-BR", SETTINGS_LANGUAGE_LENGTH) == 0);
    Settings decoded;
    CHECK(settings_decode(bytes, sizeof bytes, &decoded));
    CHECK(strcmp("pt-BR", decoded.language) == 0);
}

static void a_short_language_code_is_padded_with_zeros(void)
{
    Settings settings = custom_settings();
    strcpy(settings.language, "de");
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    CHECK_EQUAL('e', bytes[LANGUAGE_FIELD + 1]);
    CHECK_EQUAL(0, bytes[LANGUAGE_FIELD + 2]);
    Settings decoded;
    CHECK(settings_decode(bytes, sizeof bytes, &decoded));
    CHECK(strcmp("de", decoded.language) == 0);
}

static void the_default_language_is_the_image_default(void)
{
    CHECK_EQUAL('\0', settings_defaults().language[0]);
}

static Settings decode_with_language_bytes(const char *raw)
{
    Settings settings = custom_settings();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    memcpy(bytes + LANGUAGE_FIELD, raw, SETTINGS_LANGUAGE_LENGTH);
    rewrite_checksum(bytes);
    Settings decoded;
    CHECK(settings_decode(bytes, sizeof bytes, &decoded));
    CHECK_EQUAL(42, decoded.volume);
    return decoded;
}

static void a_language_code_with_other_characters_falls_back_to_default(void)
{
    CHECK(strcmp("zh-TW", decode_with_language_bytes("zh-TW").language) == 0);
    CHECK_EQUAL('\0', decode_with_language_bytes("e/n\0\0").language[0]);
    CHECK_EQUAL('\0', decode_with_language_bytes("e.\0\0\0").language[0]);
    CHECK_EQUAL('\0', decode_with_language_bytes("\xC3\xA9\0\0\0").language[0]);
}

static void a_language_code_with_text_after_its_end_falls_back_to_default(void)
{
    CHECK_EQUAL('\0', decode_with_language_bytes("en\0x\0").language[0]);
    CHECK_EQUAL('\0', decode_with_language_bytes("\0\0\0\0x").language[0]);
}

static void a_file_shorter_than_the_layout_is_rejected(void)
{
    Settings settings = custom_settings();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    CHECK_EQUAL(78, SETTINGS_FILE_SIZE);
    CHECK(!settings_decode(bytes, SETTINGS_FILE_SIZE - 1, &settings));
    CHECK(!settings_decode(bytes, EXTENSION_CHECKSUM_FIELD + 4, &settings));
}

static void an_unknown_equalizer_preset_falls_back_to_default(void)
{
    Settings settings = custom_settings();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    bytes[EQUALIZER_FIELD] = EQUALIZER_PRESET_COUNT;
    rewrite_checksum(bytes);
    Settings decoded;
    CHECK(settings_decode(bytes, sizeof bytes, &decoded));
    CHECK_EQUAL(EQUALIZER_OFF, decoded.equalizer);
    CHECK_EQUAL(42, decoded.volume);
}

static void a_custom_gain_beyond_ten_decibels_falls_back_to_zero(void)
{
    Settings settings = custom_settings();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    bytes[HALF_DB_GAINS_FIELD + 3] = 41;
    rewrite_checksum(bytes);
    Settings decoded;
    CHECK(settings_decode(bytes, sizeof bytes, &decoded));
    CHECK_EQUAL(0, decoded.equalizer_gains[3]);
    CHECK_EQUAL(-20, decoded.equalizer_gains[0]);
    CHECK_EQUAL(42, decoded.volume);
}

static void equalizer_off_is_a_flat_curve(void)
{
    Settings settings = settings_defaults();
    SettingsEqualizerCurve curve = settings_equalizer_curve(&settings);
    CHECK_EQUAL(0, curve.band_count);
    CHECK_EQUAL(SETTINGS_UNITY_PRE_GAIN, curve.pre_gain);
}

static void check_band(SettingsEqualizerCurve curve, int band, int hz, int gain_half_db)
{
    CHECK_EQUAL(hz, curve.band_hz[band]);
    CHECK_EQUAL(gain_half_db, curve.gain_half_db[band]);
}

static void bass_boosts_63_and_125_hz_with_stocks_pre_attenuation(void)
{
    Settings settings = settings_defaults();
    settings.equalizer = EQUALIZER_BASS;
    SettingsEqualizerCurve curve = settings_equalizer_curve(&settings);
    CHECK_EQUAL(2, curve.band_count);
    check_band(curve, 0, 63, 10);
    check_band(curve, 1, 125, 6);
    CHECK_EQUAL(SETTINGS_UNITY_PRE_GAIN * 7 / 16, curve.pre_gain);
}

static void jazz_uses_all_five_stock_bands(void)
{
    Settings settings = settings_defaults();
    settings.equalizer = EQUALIZER_JAZZ;
    SettingsEqualizerCurve curve = settings_equalizer_curve(&settings);
    CHECK_EQUAL(5, curve.band_count);
    check_band(curve, 0, 100, 8);
    check_band(curve, 1, 315, -12);
    check_band(curve, 2, 1000, 8);
    check_band(curve, 3, 3150, 2);
    check_band(curve, 4, 10000, 12);
    CHECK_EQUAL(SETTINGS_UNITY_PRE_GAIN * 7 / 16, curve.pre_gain);
}

static void presets_keep_stocks_pre_attenuation(void)
{
    static const int thirty_seconds[EQUALIZER_CUSTOM] = {32, 21, 14, 20, 20, 14, 14};
    Settings settings = settings_defaults();
    for (int preset = EQUALIZER_OFF; preset < EQUALIZER_CUSTOM; preset++) {
        settings.equalizer = (EqualizerPreset)preset;
        CHECK_EQUAL(thirty_seconds[preset] * 1024, settings_equalizer_curve(&settings).pre_gain);
    }
}

static void custom_skips_flat_bands(void)
{
    Settings settings = custom_settings();
    settings.equalizer = EQUALIZER_CUSTOM;
    SettingsEqualizerCurve curve = settings_equalizer_curve(&settings);
    CHECK_EQUAL(4, curve.band_count);
    check_band(curve, 0, 31, -20);
    check_band(curve, 1, 125, 8);
    check_band(curve, 2, 500, 20);
    check_band(curve, 3, 16000, -3);
}

static uint16_t custom_pre_gain(const int8_t *gains)
{
    Settings settings = settings_defaults();
    settings.equalizer = EQUALIZER_CUSTOM;
    for (int band = 0; band < SETTINGS_EQUALIZER_BANDS; band++) {
        settings.equalizer_gains[band] = gains[band];
    }
    return settings_equalizer_curve(&settings).pre_gain;
}

static bool within_percent(int expected, int actual, int percent)
{
    int difference = expected > actual ? expected - actual : actual - expected;
    return difference * 100 <= expected * percent;
}

static void custom_with_one_boost_attenuates_by_that_boost_and_the_margin(void)
{
    static const int8_t three[SETTINGS_EQUALIZER_BANDS] = {6};
    static const int8_t far_apart[SETTINGS_EQUALIZER_BANDS] = {0, 0, 0, 0, 0, 0, 0, 6};
    CHECK(within_percent(18427, custom_pre_gain(three), 1));
    CHECK(within_percent(18427, custom_pre_gain(far_apart), 1));
}

static void custom_attenuates_more_for_a_bigger_peak(void)
{
    static const int8_t one[SETTINGS_EQUALIZER_BANDS] = {0, 0, 0, 0, 0, 1};
    static const int8_t ten[SETTINGS_EQUALIZER_BANDS] = {0, 0, 0, 0, 0, 20};
    static const int8_t every_band[SETTINGS_EQUALIZER_BANDS] = {20, 20, 20, 20, 20,
                                                                20, 20, 20, 20, 20};
    CHECK(custom_pre_gain(one) < SETTINGS_UNITY_PRE_GAIN);
    CHECK(custom_pre_gain(ten) < custom_pre_gain(one));
    CHECK(custom_pre_gain(every_band) < custom_pre_gain(ten));
    CHECK(within_percent(1803, custom_pre_gain(every_band), 2));
}

static void custom_with_only_cuts_keeps_headroom_that_grows_with_the_cut(void)
{
    static const int8_t shallow[SETTINGS_EQUALIZER_BANDS] = {0, 0, 0, 0, 0, -2};
    static const int8_t deep[SETTINGS_EQUALIZER_BANDS] = {0, 0, 0, 0, 0, -20};
    static const int8_t adjacent[SETTINGS_EQUALIZER_BANDS] = {-20, -20, 0, 0, 0};
    CHECK(within_percent(25001, custom_pre_gain(shallow), 1));
    CHECK(custom_pre_gain(deep) < custom_pre_gain(shallow));
    CHECK(within_percent(17396, custom_pre_gain(deep), 1));
    CHECK(custom_pre_gain(adjacent) < custom_pre_gain(deep));
}

static void flat_custom_is_a_flat_curve(void)
{
    Settings settings = settings_defaults();
    settings.equalizer = EQUALIZER_CUSTOM;
    SettingsEqualizerCurve curve = settings_equalizer_curve(&settings);
    CHECK_EQUAL(0, curve.band_count);
    CHECK_EQUAL(SETTINGS_UNITY_PRE_GAIN, curve.pre_gain);
}

static void timeout_options_end_with_never(void)
{
    CHECK_EQUAL(10, settings_timeout_option_seconds(0));
    CHECK_EQUAL(300, settings_timeout_option_seconds(5));
    CHECK_EQUAL(0, settings_timeout_option_seconds(NEVER_OPTION));
    Settings settings = settings_defaults();
    settings.screen_timeout = NEVER_OPTION;
    CHECK_EQUAL(0, settings_screen_timeout_ms(&settings));
}

static void sleep_options_start_with_off(void)
{
    CHECK_EQUAL(0, settings_sleep_option_minutes(0));
    CHECK_EQUAL(15, settings_sleep_option_minutes(1));
    CHECK_EQUAL(120, settings_sleep_option_minutes(SLEEP_END_TRACK - 1));
}

static void settings_survive_a_round_trip(void)
{
    Settings original = custom_settings();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    Settings decoded;
    settings_encode(&original, bytes);
    CHECK(settings_decode(bytes, sizeof bytes, &decoded));
    CHECK_EQUAL(original.brightness, decoded.brightness);
    CHECK_EQUAL(original.screen_timeout, decoded.screen_timeout);
    CHECK_EQUAL(original.gain, decoded.gain);
    CHECK_EQUAL(original.output, decoded.output);
    CHECK_EQUAL(original.start_screen, decoded.start_screen);
    CHECK_EQUAL(original.shuffle, decoded.shuffle);
    CHECK_EQUAL(original.repeat, decoded.repeat);
    CHECK_EQUAL(original.volume, decoded.volume);
    CHECK_EQUAL(original.auto_off, decoded.auto_off);
    CHECK_EQUAL(original.usb_mode, decoded.usb_mode);
    CHECK_EQUAL(original.usb_connect, decoded.usb_connect);
    CHECK_EQUAL(original.dac_volume, decoded.dac_volume);
    CHECK_EQUAL(original.accent, decoded.accent);
    CHECK_EQUAL(original.equalizer, decoded.equalizer);
    for (int band = 0; band < SETTINGS_EQUALIZER_BANDS; band++) {
        CHECK_EQUAL(original.equalizer_gains[band], decoded.equalizer_gains[band]);
    }
    CHECK_EQUAL(original.text_size, decoded.text_size);
    CHECK_EQUAL(original.orientation, decoded.orientation);
}

static void a_corrupted_file_is_rejected(void)
{
    Settings settings = custom_settings();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    bytes[BRIGHTNESS_FIELD] ^= 0x02;
    CHECK(!settings_decode(bytes, sizeof bytes, &settings));
    CHECK(!settings_decode(bytes, SETTINGS_FILE_SIZE - 1, &settings));
}

static void out_of_range_brightness_falls_back_to_default(void)
{
    Settings settings = custom_settings();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    bytes[BRIGHTNESS_FIELD] = SETTINGS_BRIGHTNESS_MAX + 1;
    rewrite_checksum(bytes);
    Settings decoded;
    CHECK(settings_decode(bytes, sizeof bytes, &decoded));
    CHECK_EQUAL(settings_defaults().brightness, decoded.brightness);
    CHECK_EQUAL(42, decoded.volume);
}

static void a_theme_survives_saving_without_moving_existing_settings(void)
{
    Settings settings = custom_settings();
    settings.appearance = APPEARANCE_SUNSET;
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    CHECK_EQUAL(APPEARANCE_SUNSET, bytes[27]);
    CHECK(settings_decode(bytes, sizeof bytes, &settings));
    CHECK_EQUAL(APPEARANCE_SUNSET, settings.appearance);
    CHECK_EQUAL(42, settings.volume);
    bytes[27] = APPEARANCE_THEME_COUNT;
    rewrite_checksum(bytes);
    CHECK(settings_decode(bytes, sizeof bytes, &settings));
    CHECK_EQUAL(APPEARANCE_DEFAULT, settings.appearance);
    CHECK_EQUAL(42, settings.volume);
}

static void button_maps_survive_a_separate_bounded_record(void)
{
    Settings settings = custom_settings();
    settings.button_actions[PLAYBACK_PLAY_HOLD] = BUTTON_ACTION_UP_NEXT;
    uint8_t bytes[SETTINGS_BUTTONS_FILE_SIZE];
    settings_buttons_encode(&settings, bytes);
    Settings loaded = settings_defaults();
    CHECK(settings_buttons_decode(bytes, sizeof bytes, &loaded));
    CHECK_EQUAL(BUTTON_ACTION_UP_NEXT, settings_button_action(&loaded, PLAYBACK_PLAY_HOLD));
    CHECK_EQUAL(BUTTON_ACTION_DEFAULT, settings_button_action(&loaded, PLAYBACK_PLAY_TAP));
    CHECK(!settings_buttons_decode(bytes, sizeof bytes - 1, &loaded));
    bytes[8] = BUTTON_ACTION_COUNT;
    hash_store(bytes + 28, hash_update(HASH_START, bytes, 28));
    CHECK(settings_buttons_decode(bytes, sizeof bytes, &loaded));
    CHECK_EQUAL(BUTTON_ACTION_DEFAULT, settings_button_action(&loaded, PLAYBACK_VOLUME_UP_TAP));
    CHECK_EQUAL(BUTTON_ACTION_UP_NEXT, settings_button_action(&loaded, PLAYBACK_PLAY_HOLD));
    bytes[8] = BUTTON_ACTION_NONE;
    CHECK(!settings_buttons_decode(bytes, sizeof bytes, &loaded));
    CHECK_EQUAL(BUTTON_ACTION_DEFAULT, settings_button_action(&loaded, PLAYBACK_VOLUME_UP_TAP));
    CHECK_EQUAL(BUTTON_ACTION_UP_NEXT, settings_button_action(&loaded, PLAYBACK_PLAY_HOLD));
}

static void seek_actions_round_trip_in_the_original_button_slots(void)
{
    Settings chosen = settings_defaults();
    chosen.button_actions[PLAYBACK_VOLUME_UP_HOLD] = BUTTON_ACTION_SEEK_FORWARD;
    chosen.button_actions[PLAYBACK_VOLUME_DOWN_HOLD] = BUTTON_ACTION_REWIND;
    uint8_t bytes[SETTINGS_BUTTONS_FILE_SIZE];
    settings_buttons_encode(&chosen, bytes);
    CHECK_EQUAL(10, bytes[9]);
    CHECK_EQUAL(11, bytes[11]);
    Settings restored = settings_defaults();
    CHECK(settings_buttons_decode(bytes, sizeof bytes, &restored));
    CHECK_EQUAL(BUTTON_ACTION_SEEK_FORWARD,
                settings_button_action(&restored, PLAYBACK_VOLUME_UP_HOLD));
    CHECK_EQUAL(BUTTON_ACTION_REWIND, settings_button_action(&restored, PLAYBACK_VOLUME_DOWN_HOLD));
}

static void cycle_gain_round_trips_in_the_original_button_slots(void)
{
    Settings chosen = settings_defaults();
    chosen.button_actions[PLAYBACK_PLAY_TAP] = BUTTON_ACTION_CYCLE_GAIN;
    uint8_t bytes[SETTINGS_BUTTONS_FILE_SIZE];
    settings_buttons_encode(&chosen, bytes);
    CHECK_EQUAL(12, bytes[12]);
    Settings restored = settings_defaults();
    CHECK(settings_buttons_decode(bytes, sizeof bytes, &restored));
    CHECK_EQUAL(BUTTON_ACTION_CYCLE_GAIN, settings_button_action(&restored, PLAYBACK_PLAY_TAP));
}

static void volume_chord_maps_keep_the_v1_record_and_default_to_zero(void)
{
    Settings chosen = settings_defaults();
    Settings loaded = settings_defaults();
    uint8_t bytes[SETTINGS_BUTTONS_FILE_SIZE];
    for (uint8_t action = 0; action < BUTTON_CHORD_COUNT; action++) {
        uint8_t other = BUTTON_CHORD_COUNT - 1 - action;
        chosen.volume_chords[0] = action;
        chosen.volume_chords[1] = other;
        chosen.headset_hold_volume = true;
        chosen.button_actions[PLAYBACK_MENU_TAP] = BUTTON_ACTION_UP_NEXT;
        settings_buttons_encode(&chosen, bytes);
        CHECK_EQUAL(1, bytes[4]);
        CHECK_EQUAL(8, bytes[5]);
        CHECK_EQUAL(1, bytes[6]);
        CHECK_EQUAL(action, bytes[16]);
        CHECK_EQUAL(other, bytes[17]);
        CHECK(settings_buttons_decode(bytes, sizeof bytes, &loaded));
        CHECK_EQUAL(action, loaded.volume_chords[0]);
        CHECK_EQUAL(other, loaded.volume_chords[1]);
        CHECK_EQUAL(BUTTON_ACTION_UP_NEXT, loaded.button_actions[PLAYBACK_MENU_TAP]);
        CHECK(loaded.headset_hold_volume);
    }
    bytes[16] = 0;
    bytes[17] = 0;
    hash_store(bytes + 28, hash_update(HASH_START, bytes, 28));
    CHECK(settings_buttons_decode(bytes, sizeof bytes, &loaded));
    CHECK_EQUAL(BUTTON_CHORD_DEFAULT, loaded.volume_chords[0]);
    CHECK_EQUAL(BUTTON_CHORD_DEFAULT, loaded.volume_chords[1]);

    bytes[16] = BUTTON_CHORD_COUNT;
    hash_store(bytes + 28, hash_update(HASH_START, bytes, 28));
    CHECK(settings_buttons_decode(bytes, sizeof bytes, &loaded));
    CHECK_EQUAL(BUTTON_CHORD_DEFAULT, loaded.volume_chords[0]);
    uint8_t preserved[SETTINGS_BUTTONS_FILE_SIZE];
    settings_buttons_encode_preserving(&loaded, bytes, preserved);
    CHECK_EQUAL(BUTTON_CHORD_COUNT, preserved[16]);
    chosen.volume_chords[0] = UINT8_MAX;
    settings_buttons_encode(&chosen, bytes);
    CHECK_EQUAL(BUTTON_CHORD_DEFAULT, bytes[16]);
}

static void normalization_defaults_off_with_peak_protection(void)
{
    Settings defaults = settings_defaults();
    CHECK_EQUAL(REPLAY_GAIN_OFF, defaults.replay_gain.mode);
    CHECK(defaults.replay_gain.prevent_clipping);
}

static void normalization_modes_and_peak_protection_round_trip_in_the_flags_byte(void)
{
    for (uint8_t mode = REPLAY_GAIN_OFF; mode < REPLAY_GAIN_MODE_COUNT; mode++) {
        for (uint8_t clipping = 0; clipping < 2; clipping++) {
            Settings chosen = custom_settings();
            chosen.replay_gain.mode = mode;
            chosen.replay_gain.prevent_clipping = clipping != 0;
            uint8_t bytes[SETTINGS_FILE_SIZE];
            settings_encode(&chosen, bytes);
            CHECK_EQUAL(mode | (clipping << 2), bytes[5]);
            Settings restored;
            CHECK(settings_decode(bytes, sizeof bytes, &restored));
            CHECK_EQUAL(mode, restored.replay_gain.mode);
            CHECK_EQUAL(clipping, restored.replay_gain.prevent_clipping);
            CHECK_EQUAL(chosen.volume, restored.volume);
        }
    }
}

static void battery_percentage_defaults_off_and_round_trips_in_a_spare_flag_bit(void)
{
    CHECK(!settings_defaults().battery_percent);
    Settings chosen = custom_settings();
    chosen.battery_percent = true;
    chosen.replay_gain.mode = REPLAY_GAIN_TRACK;
    chosen.replay_gain.prevent_clipping = false;
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&chosen, bytes);
    CHECK_EQUAL(CURRENT_VERSION, bytes[4]);
    CHECK_EQUAL(78, sizeof bytes);
    Settings restored;
    CHECK(settings_decode(bytes, sizeof bytes, &restored));
    CHECK(restored.battery_percent);
    CHECK_EQUAL(REPLAY_GAIN_TRACK, restored.replay_gain.mode);
    CHECK(!restored.replay_gain.prevent_clipping);
    chosen.battery_percent = false;
    settings_encode(&chosen, bytes);
    CHECK(settings_decode(bytes, sizeof bytes, &restored));
    CHECK(!restored.battery_percent);
}

static void reserved_and_unknown_normalization_flags_fall_back_per_field(void)
{
    static const uint8_t FLAGS[] = {0x44, 0x84, 0xFF};
    for (uint32_t at = 0; at < sizeof FLAGS / sizeof FLAGS[0]; at++) {
        Settings original = custom_settings();
        uint8_t bytes[SETTINGS_FILE_SIZE];
        settings_encode(&original, bytes);
        bytes[5] = FLAGS[at];
        rewrite_checksum(bytes);
        Settings decoded;
        CHECK(settings_decode(bytes, sizeof bytes, &decoded));
        CHECK_EQUAL(FLAGS[at] & 3u, decoded.replay_gain.mode);
        CHECK(decoded.replay_gain.prevent_clipping);
        CHECK_EQUAL(42, decoded.volume);
        bytes[5] ^= 0x01;
        Settings before = decoded;
        CHECK(!settings_decode(bytes, sizeof bytes, &decoded));
        CHECK(memcmp(&before, &decoded, sizeof decoded) == 0);
    }
}

static Settings extension_settings(void)
{
    Settings settings = custom_settings();
    settings.rewind_on_resume = false;
    settings.safe_start_volume = false;
    settings.safe_start_volume_level = SETTINGS_VOLUME_MAX;
    settings.clock_24h = false;
    settings.track_transition = TRACK_TRANSITION_CROSSFADE;
    settings.transition_tenths = SETTINGS_TRANSITION_TENTHS_MAX;
    for (int index = 0; index < SETTINGS_HOME_ITEM_COUNT; index++) {
        settings.home_order[index] = (uint8_t)(SETTINGS_HOME_ITEM_COUNT - 1 - index);
    }
    settings.home_hidden = 0x3F7;
    settings.dac_filter = DAC_FILTER_SLOW_PHASE_COMPENSATED;
    settings.playback_speed = SETTINGS_SPEED_COUNT - 1;
    return settings;
}

static void check_extension_defaults(const Settings *settings)
{
    CHECK(settings->rewind_on_resume);
    CHECK(settings->safe_start_volume);
    CHECK_EQUAL(24, settings->safe_start_volume_level);
    CHECK(settings->clock_24h);
    CHECK_EQUAL(TRACK_TRANSITION_OFF, settings->track_transition);
    CHECK_EQUAL(15, settings->transition_tenths);
    static const uint8_t ORDER[] = {
        0, 6, 5, 7, 8, 9, 1, 2, SETTINGS_HOME_BOOKS_ITEM, 3, 4, SETTINGS_HOME_SHUFFLE_ITEM};
    CHECK_EQUAL(sizeof ORDER, sizeof settings->home_order);
    CHECK(memcmp(ORDER, settings->home_order, sizeof ORDER) == 0);
    CHECK_EQUAL(1u << 1 | 1u << 2 | 1u << SETTINGS_HOME_SHUFFLE_ITEM, settings->home_hidden);
    CHECK_EQUAL(BOARD_OPEN_REEL ? 0 : 0x20, settings->status_items);
    CHECK_EQUAL(DAC_FILTER_FAST_LOW_LATENCY, settings->dac_filter);
    CHECK_EQUAL(SETTINGS_SPEED_NORMAL, settings->playback_speed);
    CHECK_EQUAL(BOARD_OPEN_REEL ? NOW_PLAYING_EDGE_TO_EDGE : NOW_PLAYING_CASSETTE,
                settings_now_playing_style(settings));
}

static void the_extension_defaults_keep_todays_behaviour(void)
{
    Settings settings = settings_defaults();
    check_extension_defaults(&settings);
    CHECK_EQUAL(SETTINGS_VOLUME_MAX * 2 / 5, settings.safe_start_volume_level);
}

static void the_extension_block_sits_between_the_language_and_the_checksum(void)
{
    static const uint8_t EXPECTED[16] = {0x07, 24,   15, 0, 0x60, 0x75, 0x98, 0x21,
                                         0x43, 0x06, 0,  0, 0,    0,    0,    0};
    Settings settings = settings_defaults();
    settings_set_now_playing_style(&settings, NOW_PLAYING_COVER);
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    CHECK_EQUAL(78, sizeof bytes);
    CHECK_EQUAL(CURRENT_VERSION, bytes[VERSION_FIELD]);
    CHECK(memcmp(bytes + EXTENSION_FIELD, EXPECTED, sizeof EXPECTED) == 0);
    CHECK_EQUAL(hash_update(HASH_START, bytes, EXTENSION_CHECKSUM_FIELD),
                hash_load(bytes + EXTENSION_CHECKSUM_FIELD));
}

static void every_extension_field_survives_a_round_trip(void)
{
    static const uint8_t EXPECTED[16] = {0x10, 60,   60,   6, 0x89, 0x67, 0x45, 0x23,
                                         0x01, 0xF7, 0x03, 0, 0,    0,    0x03, 1};
    Settings original = extension_settings();
    settings_set_now_playing_style(&original, NOW_PLAYING_COVER);
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&original, bytes);
    CHECK(memcmp(bytes + EXTENSION_FIELD, EXPECTED, sizeof EXPECTED) == 0);
    Settings decoded;
    CHECK(settings_decode(bytes, sizeof bytes, &decoded));
    CHECK(!decoded.rewind_on_resume);
    CHECK(!decoded.safe_start_volume);
    CHECK_EQUAL(SETTINGS_VOLUME_MAX, decoded.safe_start_volume_level);
    CHECK(!decoded.clock_24h);
    CHECK_EQUAL(TRACK_TRANSITION_CROSSFADE, decoded.track_transition);
    CHECK_EQUAL(SETTINGS_TRANSITION_TENTHS_MAX, decoded.transition_tenths);
    CHECK(memcmp(original.home_order, decoded.home_order, sizeof decoded.home_order) == 0);
    CHECK_EQUAL(0x3F7, decoded.home_hidden);
    CHECK_EQUAL(DAC_FILTER_SLOW_PHASE_COMPENSATED, decoded.dac_filter);
    CHECK_EQUAL(original.volume, decoded.volume);
}

static void the_gain_default_is_unchanged_and_the_filter_defaults_to_stocks_fast_low_latency(void)
{
    Settings settings = settings_defaults();
    CHECK_EQUAL(GAIN_LOW, settings.gain);
    CHECK_EQUAL(DAC_FILTER_FAST_LOW_LATENCY, settings.dac_filter);
    CHECK_EQUAL(5, DAC_FILTER_COUNT);
}

static void each_dac_filter_round_trips_alone_in_the_low_bits_of_extension_byte_fourteen(void)
{
    for (int filter = 0; filter < DAC_FILTER_COUNT; filter++) {
        Settings original = settings_defaults();
        uint8_t plain[SETTINGS_FILE_SIZE];
        settings_encode(&original, plain);
        original.dac_filter = (uint8_t)filter;
        uint8_t bytes[SETTINGS_FILE_SIZE];
        settings_encode(&original, bytes);
        CHECK_EQUAL(filter, bytes[EXTENSION_FIELD + 14]);
        for (int offset = EXTENSION_FIELD; offset < EXTENSION_CHECKSUM_FIELD; offset++) {
            CHECK(offset == EXTENSION_FIELD + 14 || bytes[offset] == plain[offset]);
        }
        Settings decoded;
        CHECK(settings_decode(bytes, sizeof bytes, &decoded));
        CHECK_EQUAL(filter, decoded.dac_filter);
        CHECK_EQUAL(GAIN_LOW, decoded.gain);
    }
}

static void each_comfort_flag_and_the_fade_round_trip_alone(void)
{
    for (int flag = 0; flag < 4; flag++) {
        Settings original = extension_settings();
        original.rewind_on_resume = flag == 0;
        original.safe_start_volume = flag == 1;
        original.clock_24h = flag == 2;
        original.track_transition = flag == 3 ? TRACK_TRANSITION_FADE : TRACK_TRANSITION_OFF;
        original.transition_tenths = SETTINGS_TRANSITION_TENTHS_MIN;
        original.safe_start_volume_level = 0;
        uint8_t bytes[SETTINGS_FILE_SIZE];
        settings_encode(&original, bytes);
        CHECK_EQUAL(1 << flag, bytes[EXTENSION_FIELD]);
        Settings decoded;
        CHECK(settings_decode(bytes, sizeof bytes, &decoded));
        CHECK_EQUAL(original.rewind_on_resume, decoded.rewind_on_resume);
        CHECK_EQUAL(original.safe_start_volume, decoded.safe_start_volume);
        CHECK_EQUAL(original.clock_24h, decoded.clock_24h);
        CHECK_EQUAL(original.track_transition, decoded.track_transition);
        CHECK_EQUAL(SETTINGS_TRANSITION_TENTHS_MIN, decoded.transition_tenths);
        CHECK_EQUAL(0, decoded.safe_start_volume_level);
    }
}

static void the_utc_offset_uses_two_spare_extension_bytes_and_round_trips(void)
{
    static const int16_t OFFSETS[] = {-720, -480, -7, 0, 1, 345, 840};
    for (unsigned at = 0; at < sizeof OFFSETS / sizeof OFFSETS[0]; at++) {
        Settings original = settings_defaults();
        uint8_t bytes[SETTINGS_FILE_SIZE];
        settings_encode(&original, bytes);
        bytes[EXTENSION_FIELD + 11] = (uint8_t)OFFSETS[at];
        bytes[EXTENSION_FIELD + 12] = (uint8_t)((uint16_t)OFFSETS[at] >> 8);
        rewrite_checksum(bytes);
        Settings restored;
        bool valid = settings_decode(bytes, sizeof bytes, &restored);
        CHECK(valid);
        if (valid) {
            settings_encode(&restored, bytes);
            CHECK_EQUAL((uint8_t)OFFSETS[at], bytes[EXTENSION_FIELD + 11]);
            CHECK_EQUAL((uint8_t)((uint16_t)OFFSETS[at] >> 8), bytes[EXTENSION_FIELD + 12]);
        }
    }
}

static void the_checksum_covers_the_extension_block(void)
{
    for (int offset = EXTENSION_FIELD; offset < EXTENSION_CHECKSUM_FIELD; offset++) {
        Settings settings = settings_defaults();
        uint8_t bytes[SETTINGS_FILE_SIZE];
        settings_encode(&settings, bytes);
        bytes[offset] ^= 0x01;
        CHECK(!settings_decode(bytes, sizeof bytes, &settings));
    }
}

static void each_unknown_extension_value_falls_back_without_dropping_other_fields(void)
{
    static const uint8_t CASES[][2] = {
        {0, 0x20},  {0, 0x40}, {0, 0x80}, {0, 0x18},  {1, 61},    {2, 4},     {2, 61},
        {2, 0},     {3, 7},    {3, 0xFD}, {3, 0x80},  {4, 0x00},  {4, 0x11},  {6, 0x55},
        {8, 0x18},  {8, 0x09}, {9, 0x08}, {9, 0xFF},  {10, 0x04}, {10, 0x80}, {12, 0x04},
        {12, 0xFC}, {14, 5},   {14, 7},   {15, 0x80}, {15, 16}};
    Settings defaults = settings_defaults();
    for (uint32_t at = 0; at < sizeof CASES / sizeof CASES[0]; at++) {
        Settings original = custom_settings();
        uint8_t bytes[SETTINGS_FILE_SIZE];
        settings_encode(&original, bytes);
        bytes[EXTENSION_FIELD + CASES[at][0]] = CASES[at][1];
        rewrite_checksum(bytes);
        Settings decoded;
        CHECK(settings_decode(bytes, sizeof bytes, &decoded));
        CHECK_EQUAL(42, decoded.volume);
        CHECK_EQUAL(defaults.dac_filter, decoded.dac_filter);
        CHECK_EQUAL(defaults.playback_speed, decoded.playback_speed);
        CHECK_EQUAL(defaults.safe_start_volume_level, decoded.safe_start_volume_level);
        CHECK_EQUAL(defaults.transition_tenths, decoded.transition_tenths);
        CHECK_EQUAL(defaults.track_transition, decoded.track_transition);
        CHECK_EQUAL(defaults.clock_offset_minutes, decoded.clock_offset_minutes);
    }
}

static void power_on_preserves_every_other_bit_in_extension_thirteen(void)
{
    for (unsigned flags = 0; flags < 256; flags++) {
        Settings settings = settings_defaults();
        settings_set_now_playing_style(&settings, NOW_PLAYING_COVER);
        uint8_t bytes[SETTINGS_FILE_SIZE];
        settings_encode(&settings, bytes);
        CHECK_EQUAL(0, bytes[EXTENSION_FIELD + 13]);
        bytes[EXTENSION_FIELD + 13] = (uint8_t)flags;
        rewrite_checksum(bytes);
        CHECK(settings_decode(bytes, sizeof bytes, &settings));
        settings_encode(&settings, bytes);
        CHECK_EQUAL(flags, bytes[EXTENSION_FIELD + 13]);
    }
}

static void the_listening_effects_use_their_extension_bits(void)
{
    Settings original = settings_defaults();
    settings_set_now_playing_style(&original, NOW_PLAYING_COVER);
    CHECK(!original.skip_silence);
    CHECK(!original.speech_boost);
    CHECK_EQUAL(0, original.crossfeed);
    for (int choice = 0; choice < 8; choice++) {
        original.skip_silence = (choice & 1) != 0;
        original.speech_boost = (choice & 2) != 0;
        original.crossfeed = (uint8_t)(choice % 4);
        uint8_t bytes[SETTINGS_FILE_SIZE];
        settings_encode(&original, bytes);
        CHECK_EQUAL((choice & 1) << 6 | (choice & 2) << 6, bytes[EXTENSION_FIELD + 13]);
        CHECK_EQUAL((choice % 4) << 5, bytes[EXTENSION_FIELD + 14]);
        Settings decoded;
        CHECK(settings_decode(bytes, sizeof bytes, &decoded));
        CHECK_EQUAL(original.skip_silence, decoded.skip_silence);
        CHECK_EQUAL(original.speech_boost, decoded.speech_boost);
        CHECK_EQUAL(original.crossfeed, decoded.crossfeed);
    }
}

static void turning_the_listening_effects_off_clears_their_bits_after_a_reload(void)
{
    Settings settings = settings_defaults();
    settings.skip_silence = true;
    settings.speech_boost = true;
    settings.status_items = 0x23;
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    CHECK(settings_decode(bytes, sizeof bytes, &settings));
    settings.skip_silence = false;
    settings.speech_boost = false;
    settings_encode(&settings, bytes);
    CHECK_EQUAL(0x23, bytes[EXTENSION_FIELD + 13]);
    CHECK(settings_decode(bytes, sizeof bytes, &settings));
    CHECK(!settings.skip_silence);
    CHECK(!settings.speech_boost);
}

static void playback_speed_is_a_signed_step_from_normal_in_the_fourth_extension_byte(void)
{
    static const uint16_t PERCENT[SETTINGS_SPEED_COUNT] = {50,  75,  100, 125, 150,
                                                           175, 200, 250, 300};
    for (int option = 0; option < SETTINGS_SPEED_COUNT; option++) {
        Settings original = settings_defaults();
        original.playback_speed = (uint8_t)option;
        uint8_t bytes[SETTINGS_FILE_SIZE];
        settings_encode(&original, bytes);
        CHECK_EQUAL((uint8_t)(option - SETTINGS_SPEED_NORMAL), bytes[EXTENSION_FIELD + 3]);
        Settings decoded;
        CHECK(settings_decode(bytes, sizeof bytes, &decoded));
        CHECK_EQUAL(option, decoded.playback_speed);
        CHECK_EQUAL(PERCENT[option], settings_speed_percent(option));
    }
    CHECK_EQUAL(100, settings_speed_percent(SETTINGS_SPEED_NORMAL));
    CHECK_EQUAL(100, settings_speed_percent(SETTINGS_SPEED_COUNT));
}

static void every_item_but_settings_may_be_hidden(void)
{
    Settings defaults = settings_defaults();
    for (int item = 0; item < SETTINGS_HOME_ITEM_COUNT; item++) {
        Settings original = custom_settings();
        original.home_hidden = (uint16_t)(1u << item);
        uint8_t bytes[SETTINGS_FILE_SIZE];
        settings_encode(&original, bytes);
        Settings decoded;
        CHECK(settings_decode(bytes, sizeof bytes, &decoded));
        CHECK_EQUAL(42, decoded.volume);
        if (item == SETTINGS_HOME_SETTINGS_ITEM) {
            CHECK_EQUAL(defaults.home_hidden, decoded.home_hidden);
        } else {
            CHECK_EQUAL(original.home_hidden, decoded.home_hidden);
        }
    }
}

static void pack_home(uint8_t *packed, const uint8_t *order, int count, uint16_t hidden)
{
    memset(packed, 0, SETTINGS_HOME_PACKED_SIZE);
    for (int index = 0; index < count; index++) {
        packed[index / 2] |= (uint8_t)(order[index] << (4 * (index & 1)));
    }
    packed[5] = (uint8_t)hidden;
    packed[6] = (uint8_t)(hidden >> 8);
}

static void music_order_keeps_old_settings_and_rejects_missing_duplicate_or_empty_menus(void)
{
    Settings saved = settings_defaults();
    uint8_t base[SETTINGS_FILE_SIZE];
    settings_encode(&saved, base);
    Settings loaded;
    CHECK(settings_decode(base, sizeof base, &loaded));
    CHECK(!loaded.music_custom);
    CHECK_EQUAL(0, loaded.music_hidden);
    static const uint8_t ORDER[] = {5, 0, 1, 7, 3, 2, 11, 9, 6, 4, 12, 13, 8, 10};
    CHECK_EQUAL(sizeof ORDER, sizeof loaded.music_order);
    CHECK(memcmp(ORDER, loaded.music_order, sizeof ORDER) == 0);
    for (int index = 0; index < SETTINGS_MUSIC_ITEM_COUNT; index++) {
        saved.music_order[index] = (uint8_t)(SETTINGS_MUSIC_ITEM_COUNT - 1 - index);
    }
    saved.music_hidden = (1u << 13) | 1u;
    saved.music_custom = true;
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode_preserving(&saved, base, bytes);
    CHECK(settings_decode(bytes, sizeof bytes, &loaded));
    CHECK(loaded.music_custom);
    CHECK_EQUAL(saved.music_hidden, loaded.music_hidden);
    CHECK(memcmp(saved.music_order, loaded.music_order, sizeof loaded.music_order) == 0);
    CHECK_EQUAL(saved.home_hidden, loaded.home_hidden);
    CHECK(memcmp(saved.home_order, loaded.home_order, sizeof loaded.home_order) == 0);
    saved.music_hidden = SETTINGS_MUSIC_CORE_MASK;
    settings_encode(&saved, bytes);
    CHECK(settings_decode(bytes, sizeof bytes, &loaded));
    CHECK(!loaded.music_custom);
    CHECK_EQUAL(0, loaded.music_hidden);
    saved.music_hidden = 1;
    saved.music_order[0] = saved.music_order[1];
    settings_encode(&saved, bytes);
    CHECK(settings_decode(bytes, sizeof bytes, &loaded));
    CHECK(!loaded.music_custom);
    CHECK_EQUAL(0, loaded.music_hidden);
    CHECK(memcmp(ORDER, loaded.music_order, sizeof ORDER) == 0);
}

static void a_home_order_in_item_order_is_kept(void)
{
    static const uint8_t ORDER[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
    Settings original = settings_defaults();
    CHECK_EQUAL(sizeof ORDER, sizeof original.home_order);
    memcpy(original.home_order, ORDER, sizeof ORDER);
    original.home_hidden = 1u << 4;
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&original, bytes);
    Settings decoded;
    CHECK(settings_decode(bytes, sizeof bytes, &decoded));
    CHECK(memcmp(ORDER, decoded.home_order, sizeof ORDER) == 0);
    CHECK_EQUAL(original.home_hidden, decoded.home_hidden);
}

static void a_saved_home_order_and_hidden_mask_are_applied_on_load(void)
{
    static const uint8_t ORDER[] = {4, 3, 0, 8, 7, 11, 6, 5, 2, 10, 1, 9};
    for (int hidden = 0; hidden < 2; hidden++) {
        Settings original = settings_defaults();
        CHECK_EQUAL(sizeof ORDER, sizeof original.home_order);
        memcpy(original.home_order, ORDER, sizeof ORDER);
        original.home_hidden = hidden != 0 ? 1u << 2 | 1u << 8 : 0;
        uint8_t bytes[SETTINGS_FILE_SIZE];
        settings_encode(&original, bytes);
        Settings decoded = settings_defaults();
        CHECK(settings_decode(bytes, sizeof bytes, &decoded));
        CHECK(memcmp(ORDER, decoded.home_order, sizeof ORDER) == 0);
        CHECK_EQUAL(original.home_hidden, decoded.home_hidden);
    }
}

static void an_order_from_a_build_with_more_items_drops_the_unknown_ones(void)
{
    static const uint8_t ORDER[] = {9, 4, 0, 1, 2, 3, 5, 6, 7, 8};
    static const uint8_t KNOWN[] = {4, 0, 1, 2, 3, 5, 6, 7, 8};
    uint8_t packed[SETTINGS_HOME_PACKED_SIZE];
    pack_home(packed, ORDER, 10, 1u << 9 | 1u << 2);
    uint8_t order[SETTINGS_HOME_ORDER_SLOTS];
    uint16_t hidden = 0;
    CHECK(settings_home_unpack(packed, 9, order, &hidden));
    CHECK(memcmp(KNOWN, order, sizeof KNOWN) == 0);
    CHECK_EQUAL(1u << 2, hidden);
    CHECK(settings_home_unpack(packed, 10, order, &hidden));
    CHECK(memcmp(ORDER, order, sizeof ORDER) == 0);
    CHECK_EQUAL(1u << 9 | 1u << 2, hidden);
}

static void a_settings_file_from_a_build_with_fewer_home_items_keeps_every_other_setting(void)
{
    static const uint8_t ORDER[] = {6, 0, 1, 2, 3, 4, 5, 7, 8};
    static const uint8_t MIGRATED[] = {6, 0, 1, 2, SETTINGS_HOME_BOOKS_ITEM,  3, 4,
                                       5, 7, 8, 9, SETTINGS_HOME_SHUFFLE_ITEM};
    Settings original = extension_settings();
    original.home_hidden = 0;
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&original, bytes);
    pack_home(bytes + EXTENSION_FIELD + 4, ORDER, 9, 1u << 7);
    bytes[HOME_BOOKS_FIELD] = 0;
    bytes[HOME_SHUFFLE_FIELD] = 0;
    rewrite_checksum(bytes);
    Settings decoded = settings_defaults();
    CHECK(settings_decode(bytes, sizeof bytes, &decoded));
    CHECK(memcmp(MIGRATED, decoded.home_order, sizeof MIGRATED) == 0);
    CHECK_EQUAL((1u << 7) | (1u << SETTINGS_HOME_SHUFFLE_ITEM), decoded.home_hidden);
    CHECK_EQUAL(original.volume, decoded.volume);
    CHECK_EQUAL(original.track_transition, decoded.track_transition);
    CHECK_EQUAL(original.transition_tenths, decoded.transition_tenths);
}

static void an_order_saved_with_fewer_items_gains_the_new_ones_at_the_end_visible(void)
{
    static const uint8_t ORDER[] = {8, 7, 6, 5, 4, 3, 2, 1, 0};
    static const uint8_t MIGRATED[] = {8, 7, 6, 5, 4, 3, 2, 1, 0, 9};
    uint8_t packed[SETTINGS_HOME_PACKED_SIZE];
    pack_home(packed, ORDER, 9, 1u << 2);
    uint8_t order[SETTINGS_HOME_ORDER_SLOTS];
    uint16_t hidden = 0;
    CHECK(settings_home_unpack(packed, 10, order, &hidden));
    CHECK(memcmp(MIGRATED, order, sizeof MIGRATED) == 0);
    CHECK_EQUAL(1u << 2, hidden);
}

static void a_ten_item_build_may_hide_its_tenth_item_but_never_settings(void)
{
    static const uint8_t ORDER[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
    uint8_t packed[SETTINGS_HOME_PACKED_SIZE];
    uint8_t order[SETTINGS_HOME_ORDER_SLOTS];
    uint16_t hidden = 0;
    pack_home(packed, ORDER, 10, 1u << 9);
    CHECK(settings_home_unpack(packed, 10, order, &hidden));
    CHECK_EQUAL(1u << 9, hidden);
    pack_home(packed, ORDER, 10, 1u << SETTINGS_HOME_SETTINGS_ITEM);
    CHECK(!settings_home_unpack(packed, 10, order, &hidden));
}

static void a_hidden_item_the_saving_build_did_not_have_is_rejected(void)
{
    static const uint8_t ORDER[] = {0, 1, 2, 3, 4, 5, 6, 7, 8};
    uint8_t packed[SETTINGS_HOME_PACKED_SIZE];
    pack_home(packed, ORDER, 9, 1u << 9);
    uint8_t order[SETTINGS_HOME_ORDER_SLOTS];
    uint16_t hidden = 0;
    CHECK(!settings_home_unpack(packed, 10, order, &hidden));
}

static void orders_that_are_not_a_permutation_of_the_first_items_are_rejected(void)
{
    static const uint8_t SHORT[] = {0, 1, 2, 3, 4, 5, 6, 7};
    static const uint8_t REPEATED[] = {0, 1, 2, 3, 4, 5, 6, 7, 7};
    static const uint8_t GAP[] = {0, 1, 2, 3, 4, 5, 6, 7, 9};
    static const uint8_t TRAILING[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 1};
    const uint8_t *cases[] = {SHORT, REPEATED, GAP, TRAILING};
    const int counts[] = {8, 9, 9, 10};
    for (int at = 0; at < 4; at++) {
        uint8_t packed[SETTINGS_HOME_PACKED_SIZE];
        pack_home(packed, cases[at], counts[at], 0);
        uint8_t order[SETTINGS_HOME_ORDER_SLOTS];
        uint16_t hidden = 0;
        CHECK(!settings_home_unpack(packed, 10, order, &hidden));
    }
}

static void safe_start_volume_lowers_a_louder_volume_to_its_level(void)
{
    Settings settings = settings_defaults();
    CHECK_EQUAL(SETTINGS_DEFAULT_SAFE_START_VOLUME, settings_safe_start_volume(&settings, 50));
    settings.safe_start_volume_level = 30;
    CHECK_EQUAL(30, settings_safe_start_volume(&settings, 31));
}

static void safe_start_volume_never_raises_the_volume(void)
{
    Settings settings = settings_defaults();
    CHECK_EQUAL(0, settings_safe_start_volume(&settings, 0));
    CHECK_EQUAL(10, settings_safe_start_volume(&settings, 10));
    CHECK_EQUAL(SETTINGS_DEFAULT_SAFE_START_VOLUME,
                settings_safe_start_volume(&settings, SETTINGS_DEFAULT_SAFE_START_VOLUME));
}

static void safe_start_volume_off_keeps_the_volume(void)
{
    Settings settings = settings_defaults();
    settings.safe_start_volume = false;
    CHECK_EQUAL(SETTINGS_VOLUME_MAX, settings_safe_start_volume(&settings, SETTINGS_VOLUME_MAX));
}

static void bluetooth_safe_start_follows_the_safe_start_volume_setting(void)
{
    Settings settings = settings_defaults();
    CHECK_EQUAL(SETTINGS_DEFAULT_SAFE_START_VOLUME,
                settings_safe_start_bluetooth_volume(&settings, SETTINGS_VOLUME_MAX));
    CHECK_EQUAL(SETTINGS_DEFAULT_SAFE_START_VOLUME,
                settings_safe_start_bluetooth_volume(&settings, 25));
    CHECK_EQUAL(24, settings_safe_start_bluetooth_volume(&settings, 24));
    CHECK_EQUAL(20, settings_safe_start_bluetooth_volume(&settings, 20));
    settings.safe_start_volume_level = 18;
    CHECK_EQUAL(18, settings_safe_start_bluetooth_volume(&settings, 56));
    CHECK_EQUAL(18, settings_safe_start_bluetooth_volume(&settings, 18));
    CHECK_EQUAL(12, settings_safe_start_bluetooth_volume(&settings, 12));
    settings.safe_start_volume = false;
    CHECK_EQUAL(SETTINGS_VOLUME_MAX,
                settings_safe_start_bluetooth_volume(&settings, SETTINGS_VOLUME_MAX));
}

static void status_bar_choices_round_trip_in_e13_without_using_other_extensions(void)
{
    Settings settings = settings_defaults();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    bytes[51] = 255;
    rewrite_checksum(bytes);
    CHECK(settings_decode(bytes, sizeof bytes, &settings));
    settings_encode(&settings, bytes);
    CHECK_EQUAL(255, bytes[51]);
    CHECK_EQUAL(0, bytes[49]);
    CHECK_EQUAL(0, bytes[50]);
    CHECK_EQUAL(0, bytes[52]);
    CHECK_EQUAL(0, bytes[53]);
}

static void the_fields_sharing_byte_13_decode_only_their_own_bits(void)
{
    Settings settings = settings_defaults();
    settings.status_items = SETTINGS_STATUS_VOLUME | SETTINGS_STATUS_SEGMENTED;
    settings.power_on_flags = 0x10;
    settings.skip_silence = true;
    settings.speech_boost = true;
    settings_set_now_playing_style(&settings, NOW_PLAYING_CASSETTE);
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    CHECK_EQUAL(0xF9, bytes[EXTENSION_FIELD + 13]);
    Settings decoded;
    CHECK(settings_decode(bytes, sizeof bytes, &decoded));
    CHECK_EQUAL(SETTINGS_STATUS_VOLUME | SETTINGS_STATUS_SEGMENTED | 0x20, decoded.status_items);
    CHECK_EQUAL(0x10, decoded.power_on_flags);
    CHECK(decoded.skip_silence);
    CHECK(decoded.speech_boost);
    CHECK_EQUAL(NOW_PLAYING_CASSETTE, settings_now_playing_style(&decoded));
}

static void all_status_choices_keep_their_values(void)
{
    for (int flags = 0; flags < 256; flags++) {
        Settings settings = settings_defaults();
        uint8_t bytes[SETTINGS_FILE_SIZE];
        settings_encode(&settings, bytes);
        bytes[51] = (uint8_t)flags;
        rewrite_checksum(bytes);
        CHECK(settings_decode(bytes, sizeof bytes, &settings));
        CHECK_EQUAL(flags & 0x2F, settings.status_items);
        CHECK_EQUAL(flags & 0x10, settings.power_on_flags);
        CHECK(!settings.battery_percent);
        settings_encode(&settings, bytes);
        CHECK_EQUAL(flags, bytes[51]);
    }
}

static void the_second_block_round_trips_and_its_checksum_guards_the_file(void)
{
    Settings original = custom_settings();
    original.status_bar_compact = true;
    original.standby_enabled = true;
    original.standby_power_off_option = 2;
    original.long_press_action = 7;
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&original, bytes);
    Settings decoded;
    CHECK(settings_decode(bytes, sizeof bytes, &decoded));
    CHECK(decoded.status_bar_compact);
    CHECK(decoded.standby_enabled);
    CHECK_EQUAL(2, decoded.standby_power_off_option);
    CHECK_EQUAL(7, decoded.long_press_action);
    for (int offset = SECOND_FIELD; offset < SETTINGS_FILE_SIZE; offset++) {
        settings_encode(&original, bytes);
        bytes[offset] ^= 1;
        CHECK(!settings_decode(bytes, sizeof bytes, &decoded));
    }
}

static void the_status_clock_defaults_on_and_can_be_restored_in_an_existing_file(void)
{
    Settings settings = settings_defaults();
    CHECK(settings.status_clock);
    settings.status_bar_compact = true;
    uint8_t base[SETTINGS_FILE_SIZE];
    settings_encode(&settings, base);
    CHECK_EQUAL(0, base[SECOND_FIELD] & 0x80);
    CHECK(settings_decode(base, sizeof base, &settings));
    CHECK(settings.status_clock);
    settings.status_clock = false;
    uint8_t hidden[SETTINGS_FILE_SIZE];
    settings_encode_preserving(&settings, base, hidden);
    CHECK_EQUAL(base[SECOND_FIELD] | 0x80, hidden[SECOND_FIELD]);
    CHECK(settings_decode(hidden, sizeof hidden, &settings));
    CHECK(!settings.status_clock);
    settings.status_clock = true;
    uint8_t shown[SETTINGS_FILE_SIZE];
    settings_encode_preserving(&settings, hidden, shown);
    CHECK_EQUAL(0, memcmp(base, shown, sizeof base));
}

static void the_startup_animation_defaults_on_and_is_kept_in_bit_4_of_f0(void)
{
    Settings settings = settings_defaults();
    CHECK(settings.startup_animation);
    settings.standby_power_off_option = 2;
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    CHECK_EQUAL(0, bytes[SECOND_FIELD] & 0x10);
    settings.startup_animation = false;
    settings_encode(&settings, bytes);
    CHECK_EQUAL(0x10, bytes[SECOND_FIELD] & 0x10);
    Settings decoded;
    CHECK(settings_decode(bytes, sizeof bytes, &decoded));
    CHECK(!decoded.startup_animation);
    CHECK_EQUAL(2, decoded.standby_power_off_option);
}

static void each_unknown_second_block_value_falls_back_without_dropping_other_fields(void)
{
    static const uint8_t CASES[][2] = {{0, 0x20}, {0, 0x0C}, {1, 0x08}, {2, 61}, {3, 1}, {15, 1}};
    Settings defaults = settings_defaults();
    for (uint32_t at = 0; at < sizeof CASES / sizeof CASES[0]; at++) {
        Settings original = custom_settings();
        uint8_t bytes[SETTINGS_FILE_SIZE];
        settings_encode(&original, bytes);
        bytes[SECOND_FIELD + CASES[at][0]] = CASES[at][1];
        rewrite_checksum(bytes);
        Settings decoded;
        CHECK(settings_decode(bytes, sizeof bytes, &decoded));
        CHECK_EQUAL(42, decoded.volume);
        CHECK_EQUAL(defaults.bluetooth_volume, decoded.bluetooth_volume);
        if (CASES[at][0] == 0 && CASES[at][1] == 0x0C) {
            CHECK_EQUAL(defaults.standby_power_off_option, decoded.standby_power_off_option);
        }
    }
}

static void settings_encode_preserving_keeps_every_reserved_bit_and_byte(void)
{
    Settings original = custom_settings();
    settings_set_now_playing_style(&original, NOW_PLAYING_COVER);
    uint8_t base[SETTINGS_FILE_SIZE];
    settings_encode(&original, base);
    base[VERSION_FIELD + 1] |= 0xC0;
    base[LOUDNESS_FIELD] = 0x5A;
    base[EXTENSION_FIELD] |= 0xE0;
    base[EXTENSION_FIELD + 15] = 0xA5;
    base[SECOND_FIELD] |= 0xA0;
    base[SECOND_FIELD + 1] |= 0xF8;
    for (int offset = 3; offset < SECOND_SIZE; offset++) {
        base[SECOND_FIELD + offset] = (uint8_t)(0x30 + offset);
    }
    rewrite_checksum(base);

    Settings decoded;
    CHECK(settings_decode(base, sizeof base, &decoded));
    CHECK_EQUAL(original.brightness, decoded.brightness);
    CHECK_EQUAL(original.volume, decoded.volume);
    CHECK(decoded.hold_back_opens_start);
    decoded.brightness = 9;
    decoded.hold_back_opens_start = false;

    uint8_t saved[SETTINGS_FILE_SIZE];
    settings_encode_preserving(&decoded, base, saved);
    CHECK_EQUAL(9, saved[BRIGHTNESS_FIELD]);
    CHECK_EQUAL(0xC0, saved[VERSION_FIELD + 1] & 0xC0);
    CHECK_EQUAL(0x5A, saved[LOUDNESS_FIELD]);
    CHECK_EQUAL(0xE0, saved[EXTENSION_FIELD] & 0xE0);
    CHECK_EQUAL(0xA5, saved[EXTENSION_FIELD + 15]);
    CHECK_EQUAL(0x80, saved[SECOND_FIELD] & 0xE0);
    CHECK_EQUAL(0xF0, saved[SECOND_FIELD + 1] & 0xF8);
    for (int offset = 3; offset < SECOND_SIZE; offset++) {
        CHECK_EQUAL(0x30 + offset, saved[SECOND_FIELD + offset]);
    }
    Settings reloaded;
    CHECK(settings_decode(saved, sizeof saved, &reloaded));
    CHECK_EQUAL(9, reloaded.brightness);
    CHECK_EQUAL(42, reloaded.volume);
    CHECK(!reloaded.hold_back_opens_start);
}

static void usb_audio_choices_fill_byte_f15_and_unknown_ones_take_their_defaults(void)
{
    CHECK_EQUAL(0, settings_defaults().usb_audio);
    for (int stored = 0; stored <= UINT8_MAX; stored++) {
        UsbAudioChoices choices = usb_audio_unpack((uint8_t)stored);
        int look = stored & 7;
        int charging = stored >> 3 & 7;
        CHECK_EQUAL(look < USB_AUDIO_LOOK_COUNT ? look : 0, choices.look);
        CHECK_EQUAL(charging < USB_AUDIO_CHARGE_COUNT ? charging : 0, choices.charging);
        CHECK_EQUAL(stored >> 6, choices.brightness);
        CHECK_EQUAL(stored, usb_audio_pack((uint8_t)stored, choices));
        choices.look = (uint8_t)((choices.look + 1) % USB_AUDIO_LOOK_COUNT);
        uint8_t changed = usb_audio_pack((uint8_t)stored, choices);
        CHECK(usb_audio_same(choices, usb_audio_unpack(changed)));
        CHECK_EQUAL(changed, usb_audio_pack(changed, choices));
    }
}

static void usb_audio_choices_survive_the_settings_file(void)
{
    Settings original = custom_settings();
    uint8_t base[SETTINGS_FILE_SIZE];
    settings_encode(&original, base);
    CHECK_EQUAL(0, base[SECOND_FIELD + 15]);
    for (int stored = 0; stored <= UINT8_MAX; stored++) {
        original.usb_audio = (uint8_t)stored;
        uint8_t saved[SETTINGS_FILE_SIZE];
        settings_encode_preserving(&original, base, saved);
        CHECK_EQUAL(stored, saved[SECOND_FIELD + 15]);
        Settings decoded;
        CHECK(settings_decode(saved, sizeof saved, &decoded));
        CHECK_EQUAL(stored, decoded.usb_audio);
        CHECK_EQUAL(original.volume, decoded.volume);
        memcpy(base, saved, sizeof base);
    }
}

static void dac_screen_timeout_round_trips_and_preserves_other_bits(void)
{
    Settings current = settings_defaults();
    CHECK(!current.dac_screen_timeout);
    CHECK(!current.genre_view_artists);
    CHECK(current.everscroll);
    CHECK(current.button_hints);
    CHECK(!current.covers_across);
    CHECK(!current.hide_wheel_feedback && !current.hide_back_hint && !current.reverse_stereo);
    CHECK(!current.manual_scan && !current.slow_wheel);
    CHECK(!current.fine_volume && !current.large_volume);
    uint8_t stored[SETTINGS_FILE_SIZE];
    settings_encode(&current, stored);
    stored[SECOND_FIELD + 4] |= 0xE0;
    rewrite_checksum(stored);
    for (int enabled = 1; enabled >= 0; enabled--) {
        current.dac_screen_timeout = enabled != 0;
        current.genre_view_artists = enabled != 0;
        current.everscroll = enabled == 0;
        current.button_hints = enabled == 0;
        current.covers_across = enabled != 0;
        current.manual_scan = enabled != 0;
        current.hide_wheel_feedback = enabled != 0;
        current.hide_back_hint = enabled == 0;
        current.reverse_stereo = enabled != 0;
        current.slow_wheel = enabled == 0;
        current.fine_volume = enabled != 0;
        uint8_t saved[SETTINGS_FILE_SIZE];
        settings_encode_preserving(&current, stored, saved);
        Settings decoded;
        CHECK(settings_decode(saved, sizeof saved, &decoded));
        CHECK_EQUAL(enabled, decoded.dac_screen_timeout);
        CHECK_EQUAL(enabled, decoded.genre_view_artists);
        CHECK_EQUAL(enabled == 0, decoded.everscroll);
        CHECK_EQUAL(enabled == 0, decoded.button_hints);
        CHECK_EQUAL(enabled, decoded.covers_across);
        CHECK_EQUAL(enabled, decoded.manual_scan);
        CHECK_EQUAL(enabled == 0, decoded.slow_wheel);
        CHECK_EQUAL(enabled, decoded.fine_volume);
        CHECK_EQUAL(enabled, decoded.hide_wheel_feedback);
        CHECK_EQUAL(enabled == 0, decoded.hide_back_hint);
        CHECK_EQUAL(enabled, decoded.reverse_stereo);
        CHECK_EQUAL(enabled ? 0x80 : 0, saved[SECOND_FIELD + 4] & 0x80);
        CHECK_EQUAL(current.screen_transition, decoded.screen_transition);
        CHECK_EQUAL(enabled ? 0xC0 : 0, saved[SECOND_FIELD + 3] & 0xC0);
        memcpy(stored, saved, sizeof stored);
    }
}

static void check_volume_steps(const uint8_t *bytes, bool large, bool fine)
{
    Settings decoded;
    CHECK(settings_decode(bytes, SETTINGS_FILE_SIZE, &decoded));
    CHECK_EQUAL(large, decoded.large_volume);
    CHECK_EQUAL(fine, decoded.fine_volume);
    CHECK_EQUAL(LONG_PRESS, decoded.long_press_action);
}

static void guide_history_survives_settings_edits_without_changing_adjacent_fields(void)
{
    Settings previous = custom_settings();
    CHECK_EQUAL(0, settings_defaults().guide_revision);
    uint8_t base[SETTINGS_FILE_SIZE];
    settings_encode(&previous, base);
    for (uint8_t revision = 0; revision < 32; ++revision) {
        Settings current = previous;
        current.guide_revision = revision;
        uint8_t saved[SETTINGS_FILE_SIZE];
        settings_encode_preserving(&current, base, saved);
        CHECK_EQUAL(base[SECOND_FIELD + 1] & 0x3F, saved[SECOND_FIELD + 1] & 0x3F);
        CHECK_EQUAL(base[SECOND_FIELD + 14] & 0x1F, saved[SECOND_FIELD + 14] & 0x1F);
        Settings loaded;
        CHECK(settings_decode(saved, sizeof saved, &loaded));
        CHECK_EQUAL(revision, loaded.guide_revision);
        CHECK_EQUAL(previous.volume, loaded.volume);
        CHECK_EQUAL(previous.home_hidden, loaded.home_hidden);
        memcpy(base, saved, sizeof base);
    }
}

static void volume_steps_round_trip_and_replace_the_saved_choice(void)
{
    static const bool CHOICES[][2] = {{true, false}, {false, false}, {true, false},
                                      {false, true}, {true, false},  {false, false}};
    Settings current = settings_defaults();
    current.long_press_action = LONG_PRESS;
    uint8_t stored[SETTINGS_FILE_SIZE];
    settings_encode(&current, stored);
    CHECK_EQUAL(LONG_PRESS, stored[SECOND_FIELD + 1]);
    check_volume_steps(stored, false, false);
    stored[SECOND_FIELD + 1] |= 0xC0;
    rewrite_checksum(stored);
    CHECK(settings_decode(stored, sizeof stored, &current));
    for (size_t index = 0; index < sizeof CHOICES / sizeof CHOICES[0]; index++) {
        current.large_volume = CHOICES[index][0];
        current.fine_volume = CHOICES[index][1];
        uint8_t next[SETTINGS_FILE_SIZE];
        settings_encode_preserving(&current, stored, next);
        CHECK_EQUAL(0xC0 | LONG_PRESS | (CHOICES[index][0] ? 8 : 0), next[SECOND_FIELD + 1]);
        CHECK_EQUAL(CHOICES[index][1] ? 4 : 0, next[SECOND_FIELD + 4]);
        check_volume_steps(next, CHOICES[index][0], CHOICES[index][1]);
        memcpy(stored, next, sizeof stored);
    }
}

static void folder_view_and_song_list_artists_round_trip_and_default_on(void)
{
    Settings current = settings_defaults();
    CHECK(current.folder_titles);
    CHECK(current.song_list_artists);
    uint8_t stored[SETTINGS_FILE_SIZE];
    settings_encode(&current, stored);
    CHECK_EQUAL(0, stored[SECOND_FIELD + 1] & 0x30);
    stored[SECOND_FIELD + 1] |= 0xC0;
    rewrite_checksum(stored);
    CHECK(settings_decode(stored, sizeof stored, &current));
    for (int mask = 0; mask < 4; mask++) {
        current.folder_titles = (mask & 1) != 0;
        current.song_list_artists = (mask & 2) != 0;
        uint8_t saved[SETTINGS_FILE_SIZE];
        settings_encode_preserving(&current, stored, saved);
        CHECK_EQUAL(0xC0, saved[SECOND_FIELD + 1] & 0xC0);
        CHECK_EQUAL((current.folder_titles ? 0 : 0x10) | (current.song_list_artists ? 0 : 0x20),
                    saved[SECOND_FIELD + 1] & 0x30);
        Settings decoded;
        CHECK(settings_decode(saved, sizeof saved, &decoded));
        CHECK_EQUAL(current.folder_titles, decoded.folder_titles);
        CHECK_EQUAL(current.song_list_artists, decoded.song_list_artists);
        memcpy(stored, saved, sizeof stored);
    }
}

static void an_older_file_keeps_its_fine_volume_choice(void)
{
    Settings current = settings_defaults();
    current.long_press_action = LONG_PRESS;
    uint8_t stored[SETTINGS_FILE_SIZE];
    settings_encode(&current, stored);
    for (int fine = 0; fine <= 1; fine++) {
        stored[SECOND_FIELD + 1] = LONG_PRESS;
        stored[SECOND_FIELD + 4] = fine ? 4 : 0;
        rewrite_checksum(stored);
        check_volume_steps(stored, false, fine != 0);
    }
}

static void a_file_with_both_volume_step_bits_reads_as_fine(void)
{
    Settings current = settings_defaults();
    current.long_press_action = LONG_PRESS;
    current.fine_volume = true;
    uint8_t stored[SETTINGS_FILE_SIZE];
    settings_encode(&current, stored);
    stored[SECOND_FIELD + 1] |= 8;
    rewrite_checksum(stored);
    check_volume_steps(stored, false, true);
}

static void stereo_width_round_trips_without_disturbing_other_options(void)
{
    Settings current = settings_defaults();
    CHECK_EQUAL(0, current.stereo_width);
    current.fine_volume = true;
    current.manual_scan = true;
    current.slow_wheel = true;
    current.reverse_stereo = true;
    uint8_t stored[SETTINGS_FILE_SIZE];
    settings_encode(&current, stored);
    for (int width = 3; width >= 0; width--) {
        current.stereo_width = (uint8_t)width;
        uint8_t next[SETTINGS_FILE_SIZE];
        settings_encode_preserving(&current, stored, next);
        CHECK_EQUAL(0x87 | (width << 3), next[SECOND_FIELD + 4]);
        CHECK(settings_decode(next, sizeof next, &current));
        CHECK_EQUAL(width, current.stereo_width);
        CHECK(current.reverse_stereo);
        memcpy(stored, next, sizeof stored);
    }
}

static void reverse_stereo_defaults_off_and_round_trips_in_bit_seven_of_options(void)
{
    Settings defaults = settings_defaults();
    CHECK(!defaults.reverse_stereo);
    uint8_t base[SETTINGS_FILE_SIZE];
    settings_encode(&defaults, base);
    CHECK_EQUAL(0, base[SECOND_FIELD + 4] & 0x80);

    Settings current = defaults;
    current.slow_wheel = true;
    current.manual_scan = true;
    current.fine_volume = true;
    current.stereo_width = 2;
    current.hide_wheel_feedback = true;
    current.hide_back_hint = true;
    current.reverse_stereo = true;
    uint8_t saved[SETTINGS_FILE_SIZE];
    settings_encode(&current, saved);
    CHECK_EQUAL(0xF7, saved[SECOND_FIELD + 4]);
    Settings decoded;
    CHECK(settings_decode(saved, sizeof saved, &decoded));
    CHECK(decoded.reverse_stereo);
    CHECK(decoded.slow_wheel && decoded.manual_scan && decoded.fine_volume);
    CHECK_EQUAL(2, decoded.stereo_width);
    CHECK(decoded.hide_wheel_feedback && decoded.hide_back_hint);

    decoded.reverse_stereo = false;
    uint8_t cleared[SETTINGS_FILE_SIZE];
    settings_encode_preserving(&decoded, saved, cleared);
    CHECK_EQUAL(0x77, cleared[SECOND_FIELD + 4]);
    CHECK(settings_decode(cleared, sizeof cleared, &decoded));
    CHECK(!decoded.reverse_stereo);
    CHECK_EQUAL(2, decoded.stereo_width);
}

static void screen_transitions_round_trip_through_the_v1_settings_record(void)
{
    Settings current = settings_defaults();
    CHECK_EQUAL(SCREEN_TRANSITION_HORIZONTAL, current.screen_transition);
    uint8_t stored[SETTINGS_FILE_SIZE];
    settings_encode(&current, stored);
    for (uint8_t mode = 0; mode < SCREEN_TRANSITION_COUNT; mode++) {
        current.screen_transition = mode;
        uint8_t next[SETTINGS_FILE_SIZE];
        settings_encode_preserving(&current, stored, next);
        Settings decoded;
        CHECK(settings_decode(next, sizeof next, &decoded));
        CHECK_EQUAL(mode, decoded.screen_transition);
        CHECK_EQUAL(0, next[SECOND_FIELD + 3] & 0xF8);
    }
}

static void settings_encode_preserving_keeps_untouched_future_enums_and_buttons(void)
{
    Settings original = custom_settings();
    uint8_t base[SETTINGS_FILE_SIZE];
    settings_encode(&original, base);
    base[27] = APPEARANCE_THEME_COUNT;
    base[17] = ACCENT_COLOR_COUNT;
    base[EXTENSION_FIELD + 3] = 7;
    base[EXTENSION_FIELD + 14] = (uint8_t)((base[EXTENSION_FIELD + 14] & ~7u) | DAC_FILTER_COUNT);
    base[SECOND_FIELD] = (uint8_t)((base[SECOND_FIELD] & ~0x0Cu) | 0x0Cu);
    rewrite_checksum(base);

    Settings decoded;
    CHECK(settings_decode(base, sizeof base, &decoded));
    CHECK_EQUAL(APPEARANCE_DEFAULT, decoded.appearance);
    CHECK_EQUAL(ACCENT_BLUE, decoded.accent);
    CHECK_EQUAL(SETTINGS_SPEED_NORMAL, decoded.playback_speed);
    CHECK_EQUAL(DAC_FILTER_FAST_LOW_LATENCY, decoded.dac_filter);
    CHECK_EQUAL(1, decoded.standby_power_off_option);

    decoded.brightness = 9;
    uint8_t saved[SETTINGS_FILE_SIZE];
    settings_encode_preserving(&decoded, base, saved);
    CHECK_EQUAL(9, saved[BRIGHTNESS_FIELD]);
    CHECK_EQUAL(APPEARANCE_THEME_COUNT, saved[27]);
    CHECK_EQUAL(ACCENT_COLOR_COUNT, saved[17]);
    CHECK_EQUAL(7, saved[EXTENSION_FIELD + 3]);
    CHECK_EQUAL(DAC_FILTER_COUNT, saved[EXTENSION_FIELD + 14] & 7u);
    CHECK_EQUAL(0x0Cu, saved[SECOND_FIELD] & 0x0Cu);

    decoded.appearance = APPEARANCE_SUNSET;
    settings_encode_preserving(&decoded, base, saved);
    CHECK_EQUAL(APPEARANCE_SUNSET, saved[27]);

    uint8_t buttons_base[SETTINGS_BUTTONS_FILE_SIZE];
    settings_buttons_encode(&original, buttons_base);
    buttons_base[BUTTONS_FLAGS_FIELD] |= 0xFE;
    buttons_base[7] = 0x42;
    buttons_base[8] = BUTTON_ACTION_COUNT;
    buttons_base[27] = 0x99;
    hash_store(buttons_base + 28, hash_update(HASH_START, buttons_base, 28));

    Settings loaded = settings_defaults();
    CHECK(settings_buttons_decode(buttons_base, sizeof buttons_base, &loaded));
    CHECK_EQUAL(BUTTON_ACTION_DEFAULT, settings_button_action(&loaded, PLAYBACK_VOLUME_UP_TAP));
    loaded.button_actions[PLAYBACK_PLAY_HOLD] = BUTTON_ACTION_UP_NEXT;
    uint8_t buttons_saved[SETTINGS_BUTTONS_FILE_SIZE];
    settings_buttons_encode_preserving(&loaded, buttons_base, buttons_saved);
    CHECK_EQUAL(0xFE, buttons_saved[BUTTONS_FLAGS_FIELD] & 0xFE);
    CHECK_EQUAL(0x42, buttons_saved[7]);
    CHECK_EQUAL(BUTTON_ACTION_COUNT, buttons_saved[8]);
    CHECK_EQUAL(BUTTON_ACTION_UP_NEXT, buttons_saved[8 + PLAYBACK_PLAY_HOLD]);
    CHECK_EQUAL(0x99, buttons_saved[27]);
}

static void the_bluetooth_level_lives_in_f2_and_defaults_to_twenty_four(void)
{
    Settings settings = settings_defaults();
    CHECK_EQUAL(SETTINGS_DEFAULT_BLUETOOTH_VOLUME, settings.bluetooth_volume);
    CHECK_EQUAL(SETTINGS_DEFAULT_SAFE_START_VOLUME, SETTINGS_DEFAULT_BLUETOOTH_VOLUME);
    CHECK_EQUAL(24, SETTINGS_DEFAULT_BLUETOOTH_VOLUME);
    static const uint8_t LEVELS[] = {0, 33, 50, SETTINGS_VOLUME_MAX};
    for (uint32_t at = 0; at < sizeof LEVELS; at++) {
        settings.bluetooth_volume = LEVELS[at];
        uint8_t bytes[SETTINGS_FILE_SIZE];
        settings_encode(&settings, bytes);
        CHECK_EQUAL(LEVELS[at], bytes[SECOND_FIELD + 2]);
        Settings decoded;
        CHECK(settings_decode(bytes, sizeof bytes, &decoded));
        CHECK_EQUAL(LEVELS[at], decoded.bluetooth_volume);
        CHECK_EQUAL(settings.volume, decoded.volume);
    }
}

static void cassette_style_and_other_e13_flags_survive_saving(void)
{
    Settings settings = settings_defaults();
    settings_set_now_playing_style(&settings, NOW_PLAYING_COVER);
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    bytes[EXTENSION_FIELD + 13] = 0xB5;
    rewrite_checksum(bytes);
    CHECK(settings_decode(bytes, sizeof bytes, &settings));
    CHECK_EQUAL(NOW_PLAYING_CASSETTE, settings_now_playing_style(&settings));
    settings_set_now_playing_style(&settings, NOW_PLAYING_COVER);
    settings_encode(&settings, bytes);
    CHECK_EQUAL(0x95, bytes[EXTENSION_FIELD + 13]);
    settings_set_now_playing_style(&settings, NOW_PLAYING_CASSETTE);
    settings_encode(&settings, bytes);
    CHECK_EQUAL(0xB5, bytes[EXTENSION_FIELD + 13]);
}

static Settings settings_with_neighboring_bits(void)
{
    Settings settings = settings_defaults();
    settings.status_items = 0x95;
    settings.power_on_flags = 0x10;
    settings.speech_boost = true;
    settings.battery_care = 2;
    settings.crossfeed = 1;
    settings.hold_back_opens_start = true;
    return settings;
}

static void all_styles_use_only_their_three_allocated_bits(void)
{
    Settings settings = settings_with_neighboring_bits();
    for (int style = 0; style < NOW_PLAYING_STYLE_COUNT; style++) {
        settings_set_now_playing_style(&settings, (NowPlayingStyle)style);
        uint8_t bytes[SETTINGS_FILE_SIZE];
        settings_encode(&settings, bytes);
        CHECK_EQUAL(0x95 | ((style & 1) << 5), bytes[EXTENSION_FIELD + 13]);
        CHECK_EQUAL(0x30 | ((style & 2) << 6), bytes[EXTENSION_FIELD + 14]);
        CHECK_EQUAL(0x20 | ((style & 4) << 4), bytes[SECOND_FIELD] & 0x60);
        Settings decoded;
        CHECK(settings_decode(bytes, sizeof bytes, &decoded));
        CHECK_EQUAL(style, settings_now_playing_style(&decoded));
        settings_set_now_playing_style(&decoded, NOW_PLAYING_COVER);
        settings_encode(&decoded, bytes);
        CHECK_EQUAL(0x95, bytes[EXTENSION_FIELD + 13]);
        CHECK_EQUAL(0x30, bytes[EXTENSION_FIELD + 14]);
        CHECK_EQUAL(0x20, bytes[SECOND_FIELD] & 0x60);
    }
}

static void edge_to_edge_now_playing_style_round_trips_and_keeps_older_bits_clear(void)
{
    Settings settings = settings_defaults();
    settings.status_items = 0x95;
    settings.power_on_flags = 0x10;
    settings.speech_boost = true;
    settings_set_now_playing_style(&settings, NOW_PLAYING_EDGE_TO_EDGE);
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    CHECK_EQUAL(0x95, bytes[EXTENSION_FIELD + 13]);
    CHECK_EQUAL(0, bytes[EXTENSION_FIELD + 14]);
    CHECK_EQUAL(0x40, bytes[SECOND_FIELD] & 0x40);
    Settings decoded;
    CHECK(settings_decode(bytes, sizeof bytes, &decoded));
    CHECK_EQUAL(NOW_PLAYING_EDGE_TO_EDGE, settings_now_playing_style(&decoded));
    CHECK(!settings_now_playing_uses_stage(NOW_PLAYING_COVER));
    CHECK(!settings_now_playing_uses_stage(NOW_PLAYING_EDGE_TO_EDGE));
    CHECK(settings_now_playing_uses_stage(NOW_PLAYING_CASSETTE));
    CHECK(settings_now_playing_uses_stage(NOW_PLAYING_VU));
    CHECK(settings_now_playing_uses_stage(NOW_PLAYING_SPECTRUM));
    settings_set_now_playing_style(&decoded, NOW_PLAYING_VU);
    settings_encode(&decoded, bytes);
    CHECK_EQUAL(0, bytes[SECOND_FIELD] & 0x40);
    CHECK_EQUAL(0x80, bytes[EXTENSION_FIELD + 14]);
}

static void audio_scope_style_round_trips_and_older_builds_read_a_known_style(void)
{
    Settings settings = settings_defaults();
    settings.status_items = 0x95;
    settings.power_on_flags = 0x10;
    settings.speech_boost = true;
    settings_set_now_playing_style(&settings, NOW_PLAYING_SCOPE);
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    CHECK_EQUAL(0x95 | 0x20, bytes[EXTENSION_FIELD + 13]);
    CHECK_EQUAL(0, bytes[EXTENSION_FIELD + 14] & 0x80);
    CHECK_EQUAL(0x40, bytes[SECOND_FIELD] & 0x40);
    Settings decoded;
    CHECK(settings_decode(bytes, sizeof bytes, &decoded));
    CHECK_EQUAL(NOW_PLAYING_SCOPE, settings_now_playing_style(&decoded));
    CHECK(settings_now_playing_uses_stage(NOW_PLAYING_SCOPE));
    CHECK_EQUAL(NOW_PLAYING_EDGE_TO_EDGE + 1, NOW_PLAYING_SCOPE);
    int two_bit_style =
        (bytes[EXTENSION_FIELD + 13] >> 5 & 1) | (bytes[EXTENSION_FIELD + 14] >> 6 & 2);
    CHECK_EQUAL(NOW_PLAYING_CASSETTE, two_bit_style);
    decoded.status_items = 0x95;
    settings_set_now_playing_style(&decoded, NOW_PLAYING_VU);
    settings_encode(&decoded, bytes);
    CHECK_EQUAL(0, bytes[SECOND_FIELD] & 0x40);
    CHECK_EQUAL(0x95, bytes[EXTENSION_FIELD + 13]);
    CHECK_EQUAL(0x80, bytes[EXTENSION_FIELD + 14] & 0x80);
}

static void stereo_wave_uses_style_six_and_leaves_seven_reserved(void)
{
    Settings settings = settings_defaults();
    settings_set_now_playing_style(&settings, NOW_PLAYING_STEREO_WAVE);
    CHECK_EQUAL(6, NOW_PLAYING_STEREO_WAVE);
    CHECK(settings_now_playing_uses_stage(NOW_PLAYING_STEREO_WAVE));
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    CHECK_EQUAL(0, bytes[EXTENSION_FIELD + 13] & 0x20);
    CHECK_EQUAL(0x80, bytes[EXTENSION_FIELD + 14] & 0x80);
    CHECK_EQUAL(0x40, bytes[SECOND_FIELD] & 0x40);
    Settings decoded;
    CHECK(settings_decode(bytes, sizeof bytes, &decoded));
    CHECK_EQUAL(NOW_PLAYING_STEREO_WAVE, settings_now_playing_style(&decoded));
    bytes[EXTENSION_FIELD + 13] |= 0x20;
    rewrite_checksum(bytes);
    CHECK(settings_decode(bytes, sizeof bytes, &decoded));
    CHECK_EQUAL(NOW_PLAYING_COVER, settings_now_playing_style(&decoded));
}

static void battery_care_owns_only_e14_bits_three_and_four(void)
{
    for (int filter = 0; filter < DAC_FILTER_COUNT; filter++) {
        Settings settings = settings_defaults();
        uint8_t bytes[SETTINGS_FILE_SIZE];
        settings_encode(&settings, bytes);
        bytes[52] = (uint8_t)(filter | 16);
        rewrite_checksum(bytes);
        CHECK(settings_decode(bytes, sizeof bytes, &settings));
        settings.volume = 7;
        settings_encode(&settings, bytes);
        CHECK_EQUAL(filter | 16, bytes[52]);
        CHECK_EQUAL(2, settings.battery_care);
        CHECK_EQUAL(filter, settings.dac_filter);
        settings.battery_care = 0;
        settings_encode(&settings, bytes);
        CHECK_EQUAL(filter, bytes[52]);
    }
}

static void new_gain_and_battery_care_keep_their_encoded_values(void)
{
    Settings settings = settings_defaults();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings.gain = GAIN_MEDIUM;
    settings.battery_care = 3;
    settings_encode(&settings, bytes);
    CHECK_EQUAL(2, bytes[8]);
    CHECK_EQUAL(24, bytes[52]);
    Settings restored;
    CHECK(settings_decode(bytes, sizeof bytes, &restored));
    CHECK_EQUAL(2, restored.gain);
    CHECK_EQUAL(3, restored.battery_care);
}

static const uint8_t GOLDEN_SETTINGS[] = {
    0x44, 0x53, 0x53, 0x54, 0x01, 0x04, 0x07, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0D, 0x02, 0x00,
    0x23, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x01, 0x14, 0x14, 0x14, 0x14,
    0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x17, 0x18, 0x1E, 0x00, 0x60, 0x97, 0x18, 0x52, 0x43, 0x26,
    0x00, 0xD4, 0xFE, 0x5B, 0x40, 0x00, 0x0F, 0xA2, 0x22, 0x75, 0x04, 0x00, 0x32, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xA3, 0xEA, 0xAB, 0xC1,
};
static const uint8_t GOLDEN_BUTTONS[] = {
    0x44, 0x53, 0x42, 0x54, 0x01, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x6F, 0x04, 0xEF, 0x64,
};
static Settings golden_sample(void)
{
    Settings settings = settings_defaults();
    settings.orientation = ORIENTATION_LANDSCAPE;
    settings_set_now_playing_style(&settings, NOW_PLAYING_COVER);
    settings.appearance = APPEARANCE_NEON_NOIR;
    settings.bluetooth_volume = 50;
    settings.status_items = 0x0B;
    settings.power_on_flags = 0x10;
    settings.skip_silence = true;
    settings.crossfeed = 2;
    settings.clock_offset_minutes = -300;
    settings.track_transition = TRACK_TRANSITION_CROSSFADE;
    settings.transition_tenths = 30;
    static const uint8_t HOME_ORDER[] = {
        0, 6, 7, 9, 8, 1, 2, 5, SETTINGS_HOME_BOOKS_ITEM, 3, 4, SETTINGS_HOME_SHUFFLE_ITEM};
    memcpy(settings.home_order, HOME_ORDER, sizeof HOME_ORDER);
    settings.home_hidden = 0x26 | (1u << SETTINGS_HOME_SHUFFLE_ITEM);
    return settings;
}

static void the_stored_bytes_stay_those_of_the_current_layout(void)
{
    Settings sample = golden_sample();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&sample, bytes);
    CHECK_EQUAL(sizeof GOLDEN_SETTINGS, sizeof bytes);
    CHECK(memcmp(GOLDEN_SETTINGS, bytes, sizeof bytes) == 0);
    Settings decoded;
    CHECK(settings_decode(GOLDEN_SETTINGS, sizeof GOLDEN_SETTINGS, &decoded));
    settings_encode(&decoded, bytes);
    CHECK(memcmp(GOLDEN_SETTINGS, bytes, sizeof bytes) == 0);
    CHECK_EQUAL(-300, decoded.clock_offset_minutes);
    CHECK_EQUAL(50, decoded.bluetooth_volume);
    uint8_t buttons[SETTINGS_BUTTONS_FILE_SIZE];
    settings_buttons_encode(&sample, buttons);
    CHECK_EQUAL(sizeof GOLDEN_BUTTONS, sizeof buttons);
    CHECK(memcmp(GOLDEN_BUTTONS, buttons, sizeof buttons) == 0);
    CHECK(settings_buttons_decode(GOLDEN_BUTTONS, sizeof GOLDEN_BUTTONS, &decoded));
}

static void headset_hold_mode_round_trips_in_the_buttons_record(void)
{
    Settings sample = golden_sample();
    sample.headset_hold_volume = true;
    sample.button_actions[PLAYBACK_PLAY_TAP] = BUTTON_ACTION_NEXT;
    uint8_t values[SETTINGS_FILE_SIZE];
    uint8_t buttons[SETTINGS_BUTTONS_FILE_SIZE];
    settings_encode(&sample, values);
    settings_buttons_encode(&sample, buttons);
    CHECK(memcmp(GOLDEN_SETTINGS, values, sizeof values) == 0);
    CHECK(!settings_file_newer(values, sizeof values));
    CHECK_EQUAL(1, buttons[VERSION_FIELD]);
    CHECK_EQUAL(1, buttons[BUTTONS_FLAGS_FIELD]);

    Settings decoded = settings_defaults();
    CHECK(settings_decode(values, sizeof values, &decoded));
    CHECK(settings_buttons_decode(buttons, sizeof buttons, &decoded));
    CHECK(decoded.headset_hold_volume);
    CHECK_EQUAL(BUTTON_ACTION_NEXT, settings_button_action(&decoded, PLAYBACK_PLAY_TAP));

    buttons[BUTTONS_FLAGS_FIELD] = 0;
    CHECK(!settings_buttons_decode(buttons, sizeof buttons, &decoded));
    CHECK(decoded.headset_hold_volume);
}

static void legacy_settings_and_button_records_default_to_skipping_tracks(void)
{
    Settings decoded = settings_defaults();
    decoded.headset_hold_volume = true;
    CHECK(settings_decode(GOLDEN_SETTINGS, sizeof GOLDEN_SETTINGS, &decoded));
    CHECK(!decoded.headset_hold_volume);
    decoded.headset_hold_volume = true;
    CHECK(settings_buttons_decode(GOLDEN_BUTTONS, sizeof GOLDEN_BUTTONS, &decoded));
    CHECK(!decoded.headset_hold_volume);
}

static void home_with_places(uint8_t *order, const uint8_t *ten, int shuffle, int books)
{
    uint8_t eleven[SETTINGS_HOME_ORDER_SLOTS + 1];
    for (int index = 0; index <= SETTINGS_HOME_ORDER_SLOTS; index++) {
        eleven[index] =
            index == shuffle ? SETTINGS_HOME_SHUFFLE_ITEM : ten[index - (index > shuffle)];
    }
    for (int index = 0; index < SETTINGS_HOME_ITEM_COUNT; index++) {
        order[index] = index == books ? SETTINGS_HOME_BOOKS_ITEM : eleven[index - (index > books)];
    }
}

static int home_place(const uint8_t *order, int item)
{
    for (int index = 0; index < SETTINGS_HOME_ITEM_COUNT; index++) {
        if (order[index] == item) {
            return index;
        }
    }
    return -1;
}

static bool home_complete(const Settings *settings)
{
    unsigned seen = 0;
    for (int index = 0; index < SETTINGS_HOME_ITEM_COUNT; index++) {
        seen |= 1u << settings->home_order[index];
    }
    return seen == HOME_ALL_ITEMS && (settings->home_hidden & ~(unsigned)HOME_ALL_ITEMS) == 0 &&
           (settings->home_hidden & 1u << SETTINGS_HOME_SETTINGS_ITEM) == 0;
}

static bool books_above_settings(const Settings *settings)
{
    return home_place(settings->home_order, SETTINGS_HOME_BOOKS_ITEM) + 1 ==
           home_place(settings->home_order, SETTINGS_HOME_SETTINGS_ITEM);
}

static uint32_t next_random(uint32_t *state)
{
    *state ^= *state << 13;
    *state ^= *state >> 17;
    *state ^= *state << 5;
    return *state;
}

static void random_ten(uint8_t *ten, uint32_t *state)
{
    for (int index = 0; index < SETTINGS_HOME_ORDER_SLOTS; index++) {
        int other = (int)(next_random(state) % (uint32_t)(index + 1));
        ten[index] = ten[other];
        ten[other] = (uint8_t)index;
    }
}

static void home_shuffle_uses_second_block_and_keeps_ten_item_projection_valid(void)
{
    enum {
        LAST = SETTINGS_HOME_ITEM_COUNT - 1
    };
    static const uint8_t BASE_TEN[] = {0, 6, 7, 9, 8, 1, 2, 5, 3, 4};
    Settings decoded;
    CHECK(settings_decode(GOLDEN_SETTINGS, sizeof GOLDEN_SETTINGS, &decoded));
    CHECK_EQUAL(SETTINGS_HOME_SHUFFLE_ITEM, decoded.home_order[LAST]);
    CHECK_EQUAL(0x26 | (1u << SETTINGS_HOME_SHUFFLE_ITEM), decoded.home_hidden);

    for (int pos = 0; pos <= SETTINGS_HOME_ORDER_SLOTS; pos++) {
        for (int shown = 0; shown < 2; shown++) {
            Settings original = settings_defaults();
            home_with_places(original.home_order, BASE_TEN, pos, LAST);
            original.home_hidden =
                (uint16_t)(0x26 | (shown ? 0u : (1u << SETTINGS_HOME_SHUFFLE_ITEM)));
            uint8_t bytes[SETTINGS_FILE_SIZE];
            settings_encode(&original, bytes);
            CHECK_EQUAL(SETTINGS_HOME_ITEM_COUNT, bytes[HOME_BOOKS_FIELD]);

            uint8_t projected[SETTINGS_HOME_ORDER_SLOTS];
            uint16_t projected_hidden = 0;
            CHECK(settings_home_unpack(bytes + EXTENSION_FIELD + 4, SETTINGS_HOME_ORDER_SLOTS,
                                       projected, &projected_hidden));
            CHECK(memcmp(BASE_TEN, projected, sizeof BASE_TEN) == 0);
            CHECK_EQUAL(0x26, projected_hidden);
            CHECK_EQUAL(0, bytes[EXTENSION_FIELD + 10] & 0x04);
            CHECK_EQUAL((SETTINGS_HOME_SHUFFLE_ITEM - pos) | (shown ? 0x10 : 0),
                        bytes[SECOND_FIELD + 14]);

            Settings restored;
            CHECK(settings_decode(bytes, sizeof bytes, &restored));
            CHECK(memcmp(original.home_order, restored.home_order, sizeof restored.home_order) ==
                  0);
            CHECK_EQUAL(original.home_hidden, restored.home_hidden);
        }
    }

    uint8_t base[SETTINGS_FILE_SIZE];
    memcpy(base, GOLDEN_SETTINGS, sizeof base);
    base[SECOND_FIELD + 14] = 0xA0 | 0x10 | 0x0D;
    base[SECOND_FIELD + 15] = 0x5C;
    rewrite_checksum(base);
    CHECK(settings_decode(base, sizeof base, &decoded));
    CHECK(!decoded.music_custom);
    CHECK_EQUAL(SETTINGS_HOME_SHUFFLE_ITEM, decoded.home_order[LAST]);
    CHECK_EQUAL(0, decoded.home_hidden & (1u << SETTINGS_HOME_SHUFFLE_ITEM));

    uint8_t preserved[SETTINGS_FILE_SIZE];
    settings_encode_preserving(&decoded, base, preserved);
    CHECK_EQUAL(base[SECOND_FIELD + 14], preserved[SECOND_FIELD + 14]);
    CHECK_EQUAL(0x5C, preserved[SECOND_FIELD + 15]);

    decoded.home_hidden |= (uint16_t)(1u << SETTINGS_HOME_SHUFFLE_ITEM);
    decoded.home_order[LAST] = decoded.home_order[0];
    decoded.home_order[0] = SETTINGS_HOME_SHUFFLE_ITEM;
    settings_encode_preserving(&decoded, base, preserved);
    CHECK_EQUAL(0xA0 | SETTINGS_HOME_SHUFFLE_ITEM, preserved[SECOND_FIELD + 14]);
    CHECK_EQUAL(0x5C, preserved[SECOND_FIELD + 15]);
}

static const uint8_t GOLDEN_1_0_2[] = {
    0x44, 0x53, 0x53, 0x54, 0x01, 0x04, 0x07, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0D, 0x02, 0x00,
    0x23, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x01, 0x14, 0x14, 0x14, 0x14,
    0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x07, 0x18, 0x0F, 0x00, 0x07, 0x39, 0x86, 0x51, 0x42, 0x86,
    0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0xA4, 0x39, 0xC7, 0xF6, 0x04, 0x00, 0x38, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xA9, 0x3D, 0x2A, 0x4D,
};
static const uint8_t GOLDEN_BEFORE_BOOKS[] = {
    0x44, 0x53, 0x53, 0x54, 0x01, 0x04, 0x07, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0D, 0x02, 0x00,
    0x23, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x06, 0x14, 0x14, 0x14, 0x14,
    0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x07, 0x18, 0x0F, 0x00, 0x07, 0x39, 0x86, 0x51, 0x42, 0x86,
    0x02, 0x00, 0x00, 0x20, 0x00, 0x00, 0xC1, 0x8C, 0xB8, 0x09, 0x04, 0x00, 0x38, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1A, 0x00, 0x53, 0xAC, 0x6A, 0x29,
};

static void settings_from_1_0_2_show_books_above_settings_and_change_nothing_else(void)
{
    static const uint8_t ORDER[] = {7, 0, 9, SETTINGS_HOME_BOOKS_ITEM,  3, 6, 8, 1,
                                    5, 2, 4, SETTINGS_HOME_SHUFFLE_ITEM};
    Settings loaded;
    CHECK(settings_decode(GOLDEN_1_0_2, sizeof GOLDEN_1_0_2, &loaded));
    CHECK(memcmp(ORDER, loaded.home_order, sizeof ORDER) == 0);
    CHECK_EQUAL(0x286 | 1u << SETTINGS_HOME_SHUFFLE_ITEM, loaded.home_hidden);
    uint8_t saved[SETTINGS_FILE_SIZE];
    settings_encode_preserving(&loaded, GOLDEN_1_0_2, saved);
    CHECK(memcmp(GOLDEN_1_0_2, saved, sizeof saved) == 0);
}

static void older_items_keep_the_bytes_from_before_books_wherever_books_goes(void)
{
    static const uint8_t TEN[] = {7, 0, 9, 3, 6, 8, 1, 5, 2, 4};
    for (int place = 0; place < SETTINGS_HOME_ITEM_COUNT; place++) {
        for (int hidden = 0; hidden < 2; hidden++) {
            Settings settings;
            CHECK(settings_decode(GOLDEN_BEFORE_BOOKS, sizeof GOLDEN_BEFORE_BOOKS, &settings));
            CHECK_EQUAL(0x286, settings.home_hidden);
            home_with_places(settings.home_order, TEN, 0, place);
            settings.home_hidden |= (uint16_t)(hidden << SETTINGS_HOME_BOOKS_ITEM);
            uint8_t bytes[SETTINGS_FILE_SIZE];
            settings_encode(&settings, bytes);
            int stored = books_above_settings(&settings) ? 0 : place + 1;
            CHECK_EQUAL(stored | hidden << 4, bytes[HOME_BOOKS_FIELD]);
            bytes[HOME_BOOKS_FIELD] = 0;
            rewrite_checksum(bytes);
            CHECK(memcmp(GOLDEN_BEFORE_BOOKS, bytes, sizeof bytes) == 0);
        }
    }
}

static void check_home_round_trip(const Settings *original)
{
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(original, bytes);
    Settings decoded;
    CHECK(settings_decode(bytes, sizeof bytes, &decoded));
    CHECK(memcmp(original->home_order, decoded.home_order, sizeof decoded.home_order) == 0);
    CHECK_EQUAL(original->home_hidden, decoded.home_hidden);
}

static void every_books_and_shuffle_place_round_trips_with_many_orders(void)
{
    enum {
        ORDERS = 60
    };
    uint32_t state = 0x5EED;
    Settings original = settings_defaults();
    for (int sample = 0; sample < ORDERS; sample++) {
        uint8_t ten[SETTINGS_HOME_ORDER_SLOTS];
        random_ten(ten, &state);
        for (int shuffle = 0; shuffle <= SETTINGS_HOME_ORDER_SLOTS; shuffle++) {
            for (int books = 0; books < SETTINGS_HOME_ITEM_COUNT; books++) {
                home_with_places(original.home_order, ten, shuffle, books);
                original.home_hidden = (uint16_t)(next_random(&state) & HOME_ALL_ITEMS &
                                                  ~(1u << SETTINGS_HOME_SETTINGS_ITEM));
                CHECK(home_complete(&original));
                check_home_round_trip(&original);
            }
        }
    }
}

static void every_hidden_combination_round_trips(void)
{
    static const uint8_t ORDER[] = {11, 10, 4, 3, 0, 8, 7, 6, 5, 2, 1, 9};
    Settings original = settings_defaults();
    memcpy(original.home_order, ORDER, sizeof ORDER);
    for (unsigned hidden = 0; hidden <= HOME_ALL_ITEMS; hidden++) {
        if ((hidden & 1u << SETTINGS_HOME_SETTINGS_ITEM) == 0) {
            original.home_hidden = (uint16_t)hidden;
            check_home_round_trip(&original);
        }
    }
}

static void an_older_build_moving_settings_takes_unmoved_books_along(void)
{
    static const uint8_t MOVED[] = {3, 0, 6, 5, 7, 8, 9, 1, 2, 4};
    Settings settings = settings_defaults();
    uint8_t bytes[SETTINGS_FILE_SIZE];
    settings.home_hidden |= (uint16_t)(1u << SETTINGS_HOME_BOOKS_ITEM);
    settings_encode(&settings, bytes);
    pack_home(bytes + HOME_ORDER_FIELD, MOVED, SETTINGS_HOME_ORDER_SLOTS, 1u << 7);
    rewrite_checksum(bytes);
    CHECK(settings_decode(bytes, sizeof bytes, &settings));
    CHECK(home_complete(&settings) && books_above_settings(&settings));
    CHECK_EQUAL(SETTINGS_HOME_BOOKS_ITEM, settings.home_order[0]);
    CHECK((settings.home_hidden & 1u << SETTINGS_HOME_BOOKS_ITEM) != 0);
}

static void any_books_and_shuffle_bytes_leave_home_complete(void)
{
    uint8_t bytes[SETTINGS_FILE_SIZE];
    memcpy(bytes, GOLDEN_SETTINGS, sizeof bytes);
    for (int value = 0; value < 0x10000; value++) {
        int place = value & 0xF;
        bytes[HOME_BOOKS_FIELD] = (uint8_t)value;
        bytes[HOME_SHUFFLE_FIELD] = (uint8_t)(value >> 8);
        rewrite_checksum(bytes);
        Settings loaded;
        CHECK(settings_decode(bytes, sizeof bytes, &loaded));
        CHECK(home_complete(&loaded));
        CHECK_EQUAL(value >> 4 & 1, loaded.home_hidden >> SETTINGS_HOME_BOOKS_ITEM);
        if (place == 0 || place > SETTINGS_HOME_ITEM_COUNT) {
            CHECK(books_above_settings(&loaded));
        } else {
            CHECK_EQUAL(place - 1, home_place(loaded.home_order, SETTINGS_HOME_BOOKS_ITEM));
        }
        uint8_t saved[SETTINGS_FILE_SIZE];
        settings_encode_preserving(&loaded, bytes, saved);
        CHECK_EQUAL(value & 0xE0, saved[HOME_BOOKS_FIELD] & 0xE0);
        Settings reloaded;
        CHECK(settings_decode(saved, sizeof saved, &reloaded));
        CHECK(memcmp(&loaded, &reloaded, sizeof loaded) == 0);
    }
}

static void damaged_older_home_bytes_leave_home_complete(void)
{
    enum {
        SAMPLES = 50000
    };
    static const uint8_t FIELDS[] = {HOME_BOOKS_FIELD, HOME_SHUFFLE_FIELD};
    uint32_t state = 0xDA4A6E;
    int kept = 0;
    for (int sample = 0; sample < SAMPLES; sample++) {
        uint8_t bytes[SETTINGS_FILE_SIZE];
        memcpy(bytes, GOLDEN_SETTINGS, sizeof bytes);
        for (int index = 0; index < 2; index++) {
            bytes[FIELDS[index]] = (uint8_t)next_random(&state);
        }
        for (unsigned change = next_random(&state) % 3; change > 0; change--) {
            uint32_t random = next_random(&state);
            bytes[HOME_ORDER_FIELD + random % SETTINGS_HOME_PACKED_SIZE] ^=
                (uint8_t)(1u << (random >> 8 & 7));
        }
        rewrite_checksum(bytes);
        Settings loaded;
        CHECK(settings_decode(bytes, sizeof bytes, &loaded));
        CHECK(home_complete(&loaded));
        kept += loaded.home_order[1] == 6 && loaded.home_order[2] == 5 ? 0 : 1;
    }
    CHECK(kept > SAMPLES / 4);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(the_stored_bytes_stay_those_of_the_current_layout),
        TEST_CASE(headset_hold_mode_round_trips_in_the_buttons_record),
        TEST_CASE(legacy_settings_and_button_records_default_to_skipping_tracks),
        TEST_CASE(all_styles_use_only_their_three_allocated_bits),
        TEST_CASE(cassette_style_and_other_e13_flags_survive_saving),
        TEST_CASE(stereo_wave_uses_style_six_and_leaves_seven_reserved),
        TEST_CASE(battery_care_owns_only_e14_bits_three_and_four),
        TEST_CASE(new_gain_and_battery_care_keep_their_encoded_values),
        TEST_CASE(all_status_choices_keep_their_values),
        TEST_CASE(the_fields_sharing_byte_13_decode_only_their_own_bits),
        TEST_CASE(status_bar_choices_round_trip_in_e13_without_using_other_extensions),
        TEST_CASE(defaults_are_comfortable),
        TEST_CASE(the_extension_defaults_keep_todays_behaviour),
        TEST_CASE(the_gain_default_is_unchanged_and_the_filter_defaults_to_stocks_fast_low_latency),
        TEST_CASE(each_dac_filter_round_trips_alone_in_the_low_bits_of_extension_byte_fourteen),
        TEST_CASE(the_extension_block_sits_between_the_language_and_the_checksum),
        TEST_CASE(every_extension_field_survives_a_round_trip),
        TEST_CASE(each_comfort_flag_and_the_fade_round_trip_alone),
        TEST_CASE(the_utc_offset_uses_two_spare_extension_bytes_and_round_trips),
        TEST_CASE(the_checksum_covers_the_extension_block),
        TEST_CASE(each_unknown_extension_value_falls_back_without_dropping_other_fields),
        TEST_CASE(power_on_preserves_every_other_bit_in_extension_thirteen),
        TEST_CASE(the_listening_effects_use_their_extension_bits),
        TEST_CASE(turning_the_listening_effects_off_clears_their_bits_after_a_reload),
        TEST_CASE(playback_speed_is_a_signed_step_from_normal_in_the_fourth_extension_byte),
        TEST_CASE(every_item_but_settings_may_be_hidden),
        TEST_CASE(music_order_keeps_old_settings_and_rejects_missing_duplicate_or_empty_menus),
        TEST_CASE(a_home_order_in_item_order_is_kept),
        TEST_CASE(a_saved_home_order_and_hidden_mask_are_applied_on_load),
        TEST_CASE(an_order_from_a_build_with_more_items_drops_the_unknown_ones),
        TEST_CASE(a_settings_file_from_a_build_with_fewer_home_items_keeps_every_other_setting),
        TEST_CASE(an_order_saved_with_fewer_items_gains_the_new_ones_at_the_end_visible),
        TEST_CASE(a_ten_item_build_may_hide_its_tenth_item_but_never_settings),
        TEST_CASE(a_hidden_item_the_saving_build_did_not_have_is_rejected),
        TEST_CASE(orders_that_are_not_a_permutation_of_the_first_items_are_rejected),
        TEST_CASE(normalization_defaults_off_with_peak_protection),
        TEST_CASE(normalization_modes_and_peak_protection_round_trip_in_the_flags_byte),
        TEST_CASE(battery_percentage_defaults_off_and_round_trips_in_a_spare_flag_bit),
        TEST_CASE(reserved_and_unknown_normalization_flags_fall_back_per_field),
        TEST_CASE(a_theme_survives_saving_without_moving_existing_settings),
        TEST_CASE(button_maps_survive_a_separate_bounded_record),
        TEST_CASE(seek_actions_round_trip_in_the_original_button_slots),
        TEST_CASE(cycle_gain_round_trips_in_the_original_button_slots),
        TEST_CASE(volume_chord_maps_keep_the_v1_record_and_default_to_zero),
        TEST_CASE(the_second_block_round_trips_and_its_checksum_guards_the_file),
        TEST_CASE(the_status_clock_defaults_on_and_can_be_restored_in_an_existing_file),
        TEST_CASE(the_startup_animation_defaults_on_and_is_kept_in_bit_4_of_f0),
        TEST_CASE(each_unknown_second_block_value_falls_back_without_dropping_other_fields),
        TEST_CASE(settings_encode_preserving_keeps_every_reserved_bit_and_byte),
        TEST_CASE(usb_audio_choices_fill_byte_f15_and_unknown_ones_take_their_defaults),
        TEST_CASE(usb_audio_choices_survive_the_settings_file),
        TEST_CASE(guide_history_survives_settings_edits_without_changing_adjacent_fields),
        TEST_CASE(volume_steps_round_trip_and_replace_the_saved_choice),
        TEST_CASE(folder_view_and_song_list_artists_round_trip_and_default_on),
        TEST_CASE(an_older_file_keeps_its_fine_volume_choice),
        TEST_CASE(a_file_with_both_volume_step_bits_reads_as_fine),
        TEST_CASE(stereo_width_round_trips_without_disturbing_other_options),
        TEST_CASE(reverse_stereo_defaults_off_and_round_trips_in_bit_seven_of_options),
        TEST_CASE(home_shuffle_uses_second_block_and_keeps_ten_item_projection_valid),
        TEST_CASE(settings_from_1_0_2_show_books_above_settings_and_change_nothing_else),
        TEST_CASE(older_items_keep_the_bytes_from_before_books_wherever_books_goes),
        TEST_CASE(every_books_and_shuffle_place_round_trips_with_many_orders),
        TEST_CASE(every_hidden_combination_round_trips),
        TEST_CASE(an_older_build_moving_settings_takes_unmoved_books_along),
        TEST_CASE(any_books_and_shuffle_bytes_leave_home_complete),
        TEST_CASE(damaged_older_home_bytes_leave_home_complete),
        TEST_CASE(screen_transitions_round_trip_through_the_v1_settings_record),
        TEST_CASE(dac_screen_timeout_round_trips_and_preserves_other_bits),
        TEST_CASE(settings_encode_preserving_keeps_untouched_future_enums_and_buttons),
        TEST_CASE(the_bluetooth_level_lives_in_f2_and_defaults_to_twenty_four),
        TEST_CASE(bluetooth_safe_start_follows_the_safe_start_volume_setting),
        TEST_CASE(timeout_options_end_with_never),
        TEST_CASE(sleep_options_start_with_off),
        TEST_CASE(settings_survive_a_round_trip),
        TEST_CASE(a_corrupted_file_is_rejected),
        TEST_CASE(out_of_range_brightness_falls_back_to_default),
        TEST_CASE(auto_off_options_are_stocks),
        TEST_CASE(the_usb_mode_and_dac_volume_are_saved_at_bytes_fifteen_and_sixteen),
        TEST_CASE(a_saved_balanced_output_needs_a_balanced_jack),
        TEST_CASE(a_dac_volume_above_the_top_falls_back_to_default),
        TEST_CASE(an_unknown_usb_mode_falls_back_to_default),
        TEST_CASE(plugging_in_asks_by_default),
        TEST_CASE(every_plug_in_answer_round_trips_in_bits_four_and_five_of_the_flags_byte),
        TEST_CASE(the_usb_dac_plug_in_answer_is_kept),
        TEST_CASE(the_reserved_plug_in_bits_are_ignored_and_preserved),
        TEST_CASE(every_version_but_one_is_rejected),
        TEST_CASE(only_a_later_version_with_the_settings_magic_is_newer),
        TEST_CASE(a_volume_above_the_top_falls_back_to_default),
        TEST_CASE(a_current_volume_up_to_sixty_is_kept),
        TEST_CASE(the_accent_color_is_saved_at_byte_seventeen),
        TEST_CASE(an_unknown_accent_color_falls_back_to_default),
        TEST_CASE(the_equalizer_is_saved_after_the_dac_volume),
        TEST_CASE(a_file_shorter_than_the_layout_is_rejected),
        TEST_CASE(the_language_code_is_saved_at_bytes_nineteen_to_twenty_three),
        TEST_CASE(a_short_language_code_is_padded_with_zeros),
        TEST_CASE(the_default_language_is_the_image_default),
        TEST_CASE(a_language_code_with_other_characters_falls_back_to_default),
        TEST_CASE(a_language_code_with_text_after_its_end_falls_back_to_default),
        TEST_CASE(the_text_size_is_saved_at_byte_twenty_four),
        TEST_CASE(an_unknown_text_size_falls_back_to_default),
        TEST_CASE(the_retired_skip_byte_is_written_as_zero),
        TEST_CASE(a_saved_skip_songs_choice_still_loads_the_other_settings),
        TEST_CASE(every_replay_gain_level_is_saved_and_read_back),
        TEST_CASE(returning_replay_gain_levels_to_zero_replaces_the_saved_choice),
        TEST_CASE(the_orientation_is_saved_at_byte_twenty_six),
        TEST_CASE(saved_orientation_values_keep_their_meaning),
        TEST_CASE(only_a_board_with_a_front_wheel_starts_in_portrait),
        TEST_CASE(a_saved_orientation_wins_over_the_board_default),
        TEST_CASE(an_unknown_orientation_falls_back_to_default),
        TEST_CASE(an_unknown_equalizer_preset_falls_back_to_default),
        TEST_CASE(a_custom_gain_beyond_ten_decibels_falls_back_to_zero),
        TEST_CASE(equalizer_off_is_a_flat_curve),
        TEST_CASE(bass_boosts_63_and_125_hz_with_stocks_pre_attenuation),
        TEST_CASE(jazz_uses_all_five_stock_bands),
        TEST_CASE(presets_keep_stocks_pre_attenuation),
        TEST_CASE(custom_skips_flat_bands),
        TEST_CASE(custom_with_one_boost_attenuates_by_that_boost_and_the_margin),
        TEST_CASE(custom_attenuates_more_for_a_bigger_peak),
        TEST_CASE(custom_with_only_cuts_keeps_headroom_that_grows_with_the_cut),
        TEST_CASE(flat_custom_is_a_flat_curve),
        TEST_CASE(safe_start_volume_lowers_a_louder_volume_to_its_level),
        TEST_CASE(safe_start_volume_never_raises_the_volume),
        TEST_CASE(safe_start_volume_off_keeps_the_volume),
        TEST_CASE(edge_to_edge_now_playing_style_round_trips_and_keeps_older_bits_clear),
        TEST_CASE(audio_scope_style_round_trips_and_older_builds_read_a_known_style),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
