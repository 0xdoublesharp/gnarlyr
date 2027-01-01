#pragma once

#include "core/debug_script.h"
#include "settings/settings.h"
#include "ui/choice_screen.h"
#include "ui/menu_screen.h"

typedef struct ButtonSettingsConfig {
    Settings *settings;
    const Theme *theme;
    void (*changed)(void *context, Settings *next, bool defaults_restored);
    void *context;
} ButtonSettingsConfig;

enum {
    BUTTON_LONG_ACTION_COUNT = 6,
    BUTTON_ROW_FIRST = 1,
    BUTTON_ROW_SKIP = BUTTON_ROW_FIRST + PLAYBACK_BUTTON_COUNT,
    BUTTON_ROW_SEEK,
#if BOARD_INPUT_HAS_WHEEL
    BUTTON_ROW_TURN,
    BUTTON_ROW_DOUBLE,
#endif
    BUTTON_ROW_EVERY_SCREEN,
    BUTTON_ROW_LONG,
#if !BOARD_INPUT_HAS_WHEEL
    BUTTON_ROW_HOLD_BACK,
#endif
    BUTTON_ROW_HINTS,
#if BOARD_INPUT_HAS_WHEEL
    BUTTON_ROW_BACK_HINT,
    BUTTON_ROW_FEEDBACK,
#endif
#if BOARD_INPUT_HAS_HEADSET_REMOTE
    BUTTON_ROW_HEADSET_HOLD,
#endif
    BUTTON_ROW_WAKE,
    BUTTON_ROW_RESET,
    BUTTON_ROW_COUNT,
    BUTTON_ENTRY_COUNT = BUTTON_ROW_EVERY_SCREEN - BUTTON_ROW_FIRST,
    BUTTON_VALUE_BYTES = 64
};

typedef struct ButtonSettings ButtonSettings;

typedef struct ButtonChoices {
    const StringId *buttons;
    const StringId *actions;
    const StringId *long_actions;
    StringId long_title;
    void (*choose)(void *item, int action);
    void (*long_choose)(void *buttons, int action);
} ButtonChoices;

struct ButtonSettings {
    ButtonSettingsConfig config;
    MenuScreen menu;
    ChoiceScreen choice;
    MenuItem items[BUTTON_ROW_COUNT];
};

StringId button_settings_meaning(Settings *settings, PlaybackButton button);
StringId button_settings_quick_key(Settings *settings);
Screen *button_settings_init(ButtonSettings *buttons, ButtonSettingsConfig config);

#ifdef ECHO_DEBUG_LOOP
extern const ButtonChoices BUTTON_CHOICES;
#endif
