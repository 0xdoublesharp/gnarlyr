#include "button_caps.h"

#include <string.h>

#include "core/bytes.h"
#include "core/record.h"
#include "settings/settings.h"

enum {
    CAPS_VERSION = 1,
    BUILD_AT = 8,
    ROWS_AT = 32,
    ROW_BYTES = 4,
    CONTROL_COUNT = PLAYBACK_BUTTON_COUNT + 3,
    SEAL_AT = ROWS_AT + ROW_BYTES * CONTROL_COUNT,
    CAPS_BYTES = SEAL_AT + RECORD_SEAL_BYTES,
    DISC_SEAL_AT = 28,
    DISC_CAPS_BYTES = DISC_SEAL_AT + RECORD_SEAL_BYTES,
    PLAYER_SEAL_AT = 36,
    PLAYER_CAPS_BYTES = PLAYER_SEAL_AT + RECORD_SEAL_BYTES
};

_Static_assert(CAPS_BYTES == 80, "button capabilities version 1 is 80 bytes");
_Static_assert(DISC_CAPS_BYTES == 32, "disc capabilities version 1 is 32 bytes");
_Static_assert(PLAYER_CAPS_BYTES == 40, "player capabilities version 1 is 40 bytes");
_Static_assert(USER_STATE_BUILD_BYTES == 16, "disc capability build occupies 16 bytes");
_Static_assert(USER_STATE_BUILD_BYTES <= ROWS_AT - BUILD_AT, "build fits the capability record");
_Static_assert(BUTTON_ACTION_COUNT <= 16 && BUTTON_CHORD_COUNT <= 16, "action masks fit u16");

static const UserStatePlace PLACE = {USER_STATE_INTERNAL, USER_STATE_FOLDER "button_caps.bin"};
static const UserStatePlace DISC_PLACE = {USER_STATE_INTERNAL, USER_STATE_FOLDER "disc_caps.bin"};
static const UserStatePlace PLAYER_PLACE = {USER_STATE_INTERNAL,
                                            USER_STATE_FOLDER "player_caps.bin"};

static bool digit(char ch)
{
    return ch >= '0' && ch <= '9';
}

static bool alphanumeric(char ch)
{
    return digit(ch) || (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z');
}

static const char *build_suffix(const char *build)
{
    for (int part = 0; part < 3; part++) {
        if (!digit(*build)) {
            return NULL;
        }
        do {
            build++;
        } while (digit(*build));
        if (part == 2) {
            return build;
        }
        if (*build++ != '.') {
            return NULL;
        }
    }
    return NULL;
}

/* make_image uses a seven-digit Git revision followed by '+' for a local edit. */
static bool local_build_suffix(const char *suffix)
{
    if (*suffix++ != '-') {
        return false;
    }
    for (int i = 0; i < 7; i++) {
        char ch = *suffix++;
        if (!digit(ch) && !(ch >= 'a' && ch <= 'f') && !(ch >= 'A' && ch <= 'F')) {
            return false;
        }
    }
    return suffix[0] == '+' && suffix[1] == '\0';
}

static bool build_suffix_valid(const char *suffix)
{
    if (*suffix == '\0' || local_build_suffix(suffix)) {
        return true;
    }
    if (*suffix != '-' && *suffix != '+') {
        return false;
    }
    do {
        if (!alphanumeric(*++suffix)) {
            return false;
        }
        do {
            suffix++;
        } while (alphanumeric(*suffix));
    } while (*suffix == '.' || *suffix == '-');
    return *suffix == '\0';
}

static uint32_t build_length(const char *build)
{
    uint32_t length = 0;
    while (length <= USER_STATE_BUILD_BYTES && build[length] != '\0') {
        length++;
    }
    if (length > USER_STATE_BUILD_BYTES) {
        return 0;
    }
    const char *suffix = build_suffix(build);
    return suffix != NULL && build_suffix_valid(suffix) ? length : 0;
}

static void encode_row(uint8_t *record, uint8_t control, uint8_t action, uint16_t allowed)
{
    uint8_t *row = record + ROWS_AT + control * ROW_BYTES;
    row[0] = control;
    row[1] = action;
    bytes_put_le16(row + 2, allowed);
}

static uint16_t playback_allowed(PlaybackButton button, uint8_t action)
{
    if (BOARD_INPUT_HAS_WHEEL && button >= PLAYBACK_MENU_TAP) {
        return (uint16_t)(1u << action);
    }
    return (uint16_t)((1u << BUTTON_ACTION_COUNT) - 1);
}

static uint16_t chord_allowed(uint8_t index, uint8_t action)
{
    if (BOARD_INPUT_HAS_WHEEL && index != 0) {
        return (uint16_t)(1u << action);
    }
    return (uint16_t)((1u << BUTTON_CHORD_COUNT) - 1);
}

static void encode_controls(uint8_t *record)
{
    Settings defaults = settings_defaults();
    for (uint8_t index = 0; index < PLAYBACK_BUTTON_COUNT; index++) {
        uint8_t action = (uint8_t)settings_button_action(&defaults, (PlaybackButton)index);
        encode_row(record, index, action, playback_allowed((PlaybackButton)index, action));
    }
    for (uint8_t index = 0; index < 2; index++) {
        uint8_t action = defaults.volume_chords[index];
        encode_row(record, PLAYBACK_BUTTON_COUNT + index, action, chord_allowed(index, action));
    }
    encode_row(record, CONTROL_COUNT - 1, defaults.headset_hold_volume, 3);
}

static void refresh(const UserStateIo *io, const UserStatePlace *place, uint8_t *bytes,
                    uint32_t length)
{
    record_seal(bytes, length - RECORD_SEAL_BYTES);
    bool sized = io->size(io->context, place) == length;
    UserStateChunk current = {0, io->buffer, length};
    if (sized && io->read(io->context, place, current) && memcmp(io->buffer, bytes, length) == 0) {
        return;
    }
    if (sized || io->create(io->context, place, length)) {
        (void)io->write(io->context, place, (UserStateChunk){0, bytes, length});
    }
}

void button_caps_refresh(const UserStateIo *io, const char *build)
{
    uint32_t length = build_length(build);
    if (length == 0 || io->buffer_bytes < CAPS_BYTES) {
        return;
    }
    uint8_t bytes[CAPS_BYTES] = {'D',
                                 'S',
                                 'B',
                                 'C',
                                 CAPS_VERSION,
                                 SETTINGS_BUTTONS_FORMAT_VERSION,
                                 SETTINGS_BUTTONS_FILE_SIZE,
                                 CONTROL_COUNT};
    memcpy(bytes + BUILD_AT, build, length);
    encode_controls(bytes);
    refresh(io, &PLACE, bytes, sizeof bytes);
}

void disc_caps_refresh(const UserStateIo *io, const char *build)
{
    uint32_t length = build_length(build);
    if (length == 0 || io->buffer_bytes < DISC_CAPS_BYTES) {
        return;
    }
    uint8_t bytes[DISC_CAPS_BYTES] = {'D', 'S', 'C', 'P', 1, 3, 99, 3};
    memcpy(bytes + BUILD_AT, build, length);
    refresh(io, &DISC_PLACE, bytes, sizeof bytes);
}

static uint32_t player_feature_flags(void)
{
    return (BOARD_INPUT_HAS_WHEEL ? 1u << 0 : 0u) |
           (BOARD_INPUT_HAS_HEADSET_REMOTE ? 1u << 1 : 0u) |
           (BOARD_AUDIO_HAS_BALANCED ? 1u << 2 : 0u) | (BOARD_AUDIO_HAS_HW_EQ ? 1u << 3 : 0u) |
           (BOARD_AUDIO_HAS_WIDEBAND_192K ? 1u << 4 : 0u) | (BOARD_AUDIO_HAS_DOP ? 1u << 5 : 0u) |
           (BOARD_POWER_HAS_USB_SUPPLY_CONTROL ? 1u << 6 : 0u) |
           (BOARD_STORAGE_SD_NAND ? 1u << 7 : 0u) | (BOARD_HAS_BLUETOOTH ? 1u << 8 : 0u);
}

void player_caps_refresh(const UserStateIo *io, const char *build)
{
    uint32_t length = build_length(build);
    if (length == 0 || io->buffer_bytes < PLAYER_CAPS_BYTES) {
        return;
    }
    uint8_t bytes[PLAYER_CAPS_BYTES] = {
        'D', 'S', 'P', 'L', 1, (uint8_t)BOARD_UPDATER_PROFILE, (uint8_t)BOARD_DISPLAY_LAYOUT, 0};
    memcpy(bytes + BUILD_AT, build, length);
    bytes_put_le16(bytes + 24, (uint16_t)BOARD_DISPLAY_WIDTH);
    bytes_put_le16(bytes + 26, (uint16_t)BOARD_DISPLAY_HEIGHT);
    bytes_put_le32(bytes + 28, player_feature_flags());
    bytes[32] = (uint8_t)BOARD_DAC_FAMILY;
    bytes[33] = (uint8_t)BOARD_DAC_CHIPS;
    refresh(io, &PLAYER_PLACE, bytes, sizeof bytes);
}
