#include "settings/settings.h"

#include "core/record.h"
#include "settings_format.h"

void settings_buttons_encode(const Settings *settings, uint8_t *bytes)
{
    static const uint8_t magic[] = {'D', 'S', 'B', 'T'};
    for (int index = 0; index < SETTINGS_BUTTONS_FILE_SIZE; index++) {
        bytes[index] = index < 4 ? magic[index] : 0;
    }
    bytes[4] = SETTINGS_BUTTONS_FORMAT_VERSION;
    bytes[5] = PLAYBACK_BUTTON_COUNT;
    bytes[BUTTONS_FLAGS_FIELD] =
        (uint8_t)((settings->headset_hold_volume ? HEADSET_HOLD_VOLUME_BIT : 0) |
                  (settings->buttons_wake != BOARD_INPUT_HAS_WHEEL ? BUTTONS_WAKE_CHANGED_BIT : 0));
    for (int index = 0; index < PLAYBACK_BUTTON_COUNT; index++) {
        bytes[8 + index] = (uint8_t)settings_button_action(settings, (PlaybackButton)index);
    }
    for (int index = 0; index < 2; index++) {
        uint8_t action = settings->volume_chords[index];
        bytes[16 + index] = action < BUTTON_CHORD_COUNT ? action : BUTTON_CHORD_DEFAULT;
    }
#if BOARD_INPUT_HAS_WHEEL
    for (int index = 0; index < WHEEL_BUTTON_COUNT; index++) {
        bytes[BUTTONS_WHEEL_FIELD + index] = settings->wheel_buttons[index];
    }
#endif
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
        (uint8_t)(base[BUTTONS_FLAGS_FIELD] &
                  (uint8_t)~(HEADSET_HOLD_VOLUME_BIT | BUTTONS_WAKE_CHANGED_BIT));
    bytes[7] = base[7];
    for (int index = 0; index < PLAYBACK_BUTTON_COUNT; index++) {
        if (base[8 + index] >= BUTTON_ACTION_COUNT && bytes[8 + index] == BUTTON_ACTION_DEFAULT) {
            bytes[8 + index] = base[8 + index];
        }
    }
    for (int index = 0; index < 2; index++) {
        if (base[16 + index] >= BUTTON_CHORD_COUNT && bytes[16 + index] == BUTTON_CHORD_DEFAULT) {
            bytes[16 + index] = base[16 + index];
        }
    }
    for (int index = BUTTONS_WHEEL_FIELD; index < 28; index++) {
        int button = index - BUTTONS_WHEEL_FIELD;
        if (!BOARD_INPUT_HAS_WHEEL || button >= WHEEL_BUTTON_COUNT ||
            (base[index] >= settings_wheel_choices((WheelButton)button) && bytes[index] == 0)) {
            bytes[index] = base[index];
        }
    }
    record_seal(bytes, 28);
}
