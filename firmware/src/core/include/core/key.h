#pragma once

typedef enum Key {
    KEY_VOLUME_UP,
    KEY_VOLUME_DOWN,
    KEY_PLAY,
    KEY_MENU,
    KEY_BACK,
    KEY_POWER
} Key;

typedef enum KeyChordValue {
    KEY_CHORD_NONE,
    KEY_CHORD_PLAY,
    KEY_CHORD_MENU,
    KEY_CHORD_VOLUME,
    KEY_CHORD_OFF,
    KEY_CHORD_BACKGROUND_SEEK,
    KEY_CHORD_TAP_HOLD,
    KEY_CHORD_QUICK_MENU
} KeyChordValue;

enum {
    KEY_COUNT = KEY_POWER + 1
};
