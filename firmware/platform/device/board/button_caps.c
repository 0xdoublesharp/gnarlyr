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
    CAPS_BYTES = SEAL_AT + RECORD_SEAL_BYTES
};

_Static_assert(CAPS_BYTES == 80, "button capabilities version 1 is 80 bytes");
_Static_assert(USER_STATE_BUILD_BYTES <= ROWS_AT - BUILD_AT, "build fits the capability record");
_Static_assert(BUTTON_ACTION_COUNT <= 16 && BUTTON_CHORD_COUNT <= 16, "action masks fit u16");

static const UserStatePlace PLACE = {USER_STATE_INTERNAL, USER_STATE_FOLDER "button_caps.bin"};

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

static bool build_suffix_valid(const char *suffix)
{
    if (*suffix == '\0') {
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

static void encode_row(uint8_t *record, uint8_t control, uint8_t action, uint8_t count)
{
    uint8_t *row = record + ROWS_AT + control * ROW_BYTES;
    row[0] = control;
    row[1] = action;
    bytes_put_le16(row + 2, (uint16_t)((1u << count) - 1));
}

static void encode_controls(uint8_t *record)
{
    Settings defaults = settings_defaults();
    for (uint8_t index = 0; index < PLAYBACK_BUTTON_COUNT; index++) {
        encode_row(record, index, (uint8_t)settings_button_action(&defaults, (PlaybackButton)index),
                   BUTTON_ACTION_COUNT);
    }
    for (uint8_t index = 0; index < 2; index++) {
        encode_row(record, PLAYBACK_BUTTON_COUNT + index, defaults.volume_chords[index],
                   BUTTON_CHORD_COUNT);
    }
    encode_row(record, CONTROL_COUNT - 1, defaults.headset_hold_volume, 2);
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
    record_seal(bytes, SEAL_AT);
    bool sized = io->size(io->context, &PLACE) == sizeof bytes;
    UserStateChunk current = {0, io->buffer, sizeof bytes};
    if (sized && io->read(io->context, &PLACE, current) &&
        memcmp(io->buffer, bytes, sizeof bytes) == 0) {
        return;
    }
    if (sized || io->create(io->context, &PLACE, sizeof bytes)) {
        (void)io->write(io->context, &PLACE, (UserStateChunk){0, bytes, sizeof bytes});
    }
}
