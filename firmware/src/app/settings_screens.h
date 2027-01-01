#pragma once

#include <stdint.h>

#include "button_settings.h"
#include "core/debug_script.h"
#include "core/power_policy.h"
#include "equalizer_presets.h"
#include "headphone_editor.h"
#include "hidden_tracks.h"
#include "home_editor.h"
#include "language.h"
#include "language_picker.h"
#include "player.h"
#include "screens/bluetooth_screen.h"
#include "screens/equalizer_browser.h"
#include "screens/equalizer_screen.h"
#include "screens/parametric_screen.h"
#include "screens/plug_chooser.h"
#include "screens/set_clock_screen.h"
#include "settings/user_state.h"
#include "settings_preview.h"
#include "settings_store.h"
#include "ui/choice_screen.h"
#include "ui/menu_screen.h"
#include "ui/theme.h"
#include "ui/toast.h"

enum {
    SETTINGS_MAIN_CHOICE_COUNT = 31,
    SETTINGS_SAFE_VOLUME_OPTIONS = 6,
    SETTINGS_STATUS_CHOICE = 20,
    SETTINGS_STATUS_COUNT = 7,
    SETTINGS_STANDBY_CHOICE = SETTINGS_MAIN_CHOICE_COUNT + SETTINGS_STATUS_COUNT - 1,
    SETTINGS_NOW_PLAYING_CHOICE = SETTINGS_STANDBY_CHOICE + 3,
    SETTINGS_OUTPUT_PREFERENCE_CHOICE = SETTINGS_NOW_PLAYING_CHOICE + 1,
#if !BOARD_INPUT_HAS_WHEEL
    SETTINGS_HOLD_BACK_CHOICE = SETTINGS_OUTPUT_PREFERENCE_CHOICE + 1,
    SETTINGS_SCREEN_TRANSITION_CHOICE = SETTINGS_HOLD_BACK_CHOICE + 1,
#else
    SETTINGS_SCREEN_TRANSITION_CHOICE = SETTINGS_OUTPUT_PREFERENCE_CHOICE + 1,
#endif
    SETTINGS_GENRE_VIEW_CHOICE = SETTINGS_SCREEN_TRANSITION_CHOICE + 1,
    SETTINGS_FOLDER_VIEW_CHOICE = SETTINGS_GENRE_VIEW_CHOICE + 1,
    SETTINGS_SONG_LIST_CHOICE = SETTINGS_FOLDER_VIEW_CHOICE + 1,
    SETTINGS_EVERSCROLL_CHOICE = SETTINGS_SONG_LIST_CHOICE + 1,
    SETTINGS_BUTTON_HINTS_CHOICE = SETTINGS_EVERSCROLL_CHOICE + 1,
    SETTINGS_VOLUME_STEPS_CHOICE = SETTINGS_BUTTON_HINTS_CHOICE + 1,
    SETTINGS_AUTO_SCAN_CHOICE = SETTINGS_VOLUME_STEPS_CHOICE + 1,
    SETTINGS_STEREO_WIDTH_CHOICE = SETTINGS_AUTO_SCAN_CHOICE + 1,
    SETTINGS_REVERSE_STEREO_CHOICE = SETTINGS_STEREO_WIDTH_CHOICE + 1,
    SETTINGS_COVER_DIRECTION_CHOICE = SETTINGS_REVERSE_STEREO_CHOICE + 1,
    SETTINGS_PREAMP_CHOICE = SETTINGS_COVER_DIRECTION_CHOICE + 1,
    SETTINGS_UNTAGGED_CHOICE = SETTINGS_PREAMP_CHOICE + 1,
#if BOARD_POWER_HAS_USB_SUPPLY_CONTROL
    SETTINGS_BATTERY_CARE_CHOICE = SETTINGS_UNTAGGED_CHOICE + 1,
    SETTINGS_CHOICE_COUNT = SETTINGS_BATTERY_CARE_CHOICE + 1,
#else
    SETTINGS_CHOICE_COUNT = SETTINGS_UNTAGGED_CHOICE + 1,
#endif
    SETTINGS_LANGUAGE_CHOICE = 10,
    SETTINGS_USB_MODE_CHOICE = 18,
    SETTINGS_SOUND_FIRST = 0,
    SETTINGS_CUSTOM_EQ_ITEM = 1,
    SETTINGS_PARAMETRIC_ITEM = 2,
    SETTINGS_HEADPHONES_ITEM = 3,
    SETTINGS_CLIPPING_ITEM = 9,
    SETTINGS_PREAMP_ITEM = 10,
    SETTINGS_UNTAGGED_ITEM = 11,
    SETTINGS_REVERSE_STEREO_ITEM = 15,
    SETTINGS_PLAYBACK_FIRST = 16,
    SETTINGS_TRANSITION_LENGTH_ITEM = 20,
    SETTINGS_DISPLAY_FIRST = 25,
    SETTINGS_ACCENT_ITEM = 28,
    SETTINGS_COVER_DIRECTION_ITEM = 31,
    SETTINGS_DATE_TIME_ITEM = 33,
    SETTINGS_STATUS_BAR_ITEM = 35,
    SETTINGS_HOME_ITEM = 36,
    SETTINGS_MUSIC_ITEM = 37,
    SETTINGS_POWER_FIRST = 41,
    SETTINGS_STANDBY_TIMEOUT_ITEM = SETTINGS_POWER_FIRST + 2,
    SETTINGS_BATTERY_TIME_ITEM = SETTINGS_POWER_FIRST + 5,
#if BOARD_POWER_HAS_USB_SUPPLY_CONTROL
    SETTINGS_BATTERY_CARE_ITEM = SETTINGS_BATTERY_TIME_ITEM + 1,
    SETTINGS_CONNECTIONS_FIRST = SETTINGS_BATTERY_CARE_ITEM + 1,
#else
    SETTINGS_CONNECTIONS_FIRST = SETTINGS_BATTERY_TIME_ITEM + 1,
#endif
    SETTINGS_BLUETOOTH_ITEM = SETTINGS_CONNECTIONS_FIRST,
    SETTINGS_LIBRARY_FIRST = SETTINGS_CONNECTIONS_FIRST + 4,
    SETTINGS_RESCAN_ITEM = SETTINGS_LIBRARY_FIRST,
    SETTINGS_AUTO_SCAN_ITEM = SETTINGS_LIBRARY_FIRST + 1,
    SETTINGS_BUILD_COVERS_ITEM = SETTINGS_LIBRARY_FIRST + 2,
    SETTINGS_GENRE_VIEW_ITEM = SETTINGS_LIBRARY_FIRST + 3,
    SETTINGS_FOLDER_VIEW_ITEM = SETTINGS_LIBRARY_FIRST + 4,
    SETTINGS_SONG_LIST_ITEM = SETTINGS_LIBRARY_FIRST + 5,
    SETTINGS_HIDDEN_ITEM = SETTINGS_LIBRARY_FIRST + 6,
    SETTINGS_RESTORE_ITEM = SETTINGS_LIBRARY_FIRST + 7,
    SETTINGS_EJECT_ITEM = SETTINGS_LIBRARY_FIRST + 8,
    SETTINGS_MOUNT_ITEM = SETTINGS_LIBRARY_FIRST + 9,
    SETTINGS_FORMAT_ITEM = SETTINGS_LIBRARY_FIRST + 10,
    SETTINGS_ITEM_COUNT = SETTINGS_FORMAT_ITEM + 1,
    SETTINGS_MESSAGE_CAPACITY = 64,
    SETTINGS_COUNTDOWN_CAPACITY = 16
};

typedef enum SettingsGroup {
    SETTINGS_GROUP_SOUND,
    SETTINGS_GROUP_PLAYBACK,
    SETTINGS_GROUP_DISPLAY,
    SETTINGS_GROUP_LANGUAGE,
    SETTINGS_GROUP_POWER,
    SETTINGS_GROUP_CONNECTIONS,
    SETTINGS_GROUP_BUTTONS,
    SETTINGS_GROUP_LIBRARY,
    SETTINGS_GROUP_ABOUT,
    SETTINGS_GROUP_GUIDE,
    SETTINGS_GROUP_COUNT
} SettingsGroup;

typedef struct SettingsContext {
    SettingsStore *store;
    HeadphoneStore *headphones;
    Player *player;
    PowerPolicy *power;
    Toast *toast;
    void (*format_prepare)(void);
    void (*reload)(StringId toast);
    bool *rescan_requested;
    bool *covers_requested;
    bool *language_requested;
    LibraryStore *library;
    BluetoothScreen *bluetooth;
    Theme *theme;
    Screen *equalizer;
    Screen *graphic;
    Screen *parametric;
    Screen *card_format;
    Screen *set_clock;
    EqualizerPresets *presets;
    LanguageList *languages;
    char message[SETTINGS_MESSAGE_CAPACITY];
} SettingsContext;

typedef struct SettingsScreens SettingsScreens;

typedef enum SettingFieldKind {
    SETTING_FIELD_CUSTOM = 0,
    SETTING_FIELD_BOOL,
    SETTING_FIELD_U8,
    SETTING_FIELD_U16,
    SETTING_FIELD_U32,
    SETTING_FIELD_BIT
} SettingFieldKind;

typedef struct SettingField {
    uint16_t offset;
    uint8_t kind;
    uint8_t mask;
} SettingField;

typedef struct SettingChoice {
    uint16_t title;
    SettingField field;
    uint8_t option_count;
    const StringId *options;
    int (*current)(const void *context);
    void (*choose)(void *context, int index);
} SettingChoice;

typedef struct SettingsChooseTables {
    const SettingChoice *choices;
    const ButtonChoices *buttons;
    void (*extend)(SettingsScreens *screens, const SettingChoice *choice, ChoiceConfig *config);
    int (*current)(const SettingChoice *choice, const SettingsContext *context);
    void (*choose)(const SettingChoice *choice, SettingsContext *context, int index);
} SettingsChooseTables;

struct SettingsScreens {
    SettingsContext context;
    const Theme *theme;
    StringId choice_preview;
    SettingsPreview preview;
    const Settings *(*preview_settings)(SettingsScreens *screens, bool active);
    MenuScreen menu;
    MenuScreen group_menu;
    union {
        MenuScreen status_menu;
        MenuScreen backup_menu;
    };
    union {
        MenuItem status_items[SETTINGS_STATUS_COUNT];
        MenuItem backup_items[USER_STATE_BACKUPS];
    };
    union {
        ChoiceScreen choice;
        HiddenTracksChoice hidden;
        PlugChooser plug;
        LanguagePicker language;
    };
    ChoiceScreen sleep_choice;
    union {
        UserStateList backups;
        ButtonSettings buttons;
        HeadphoneEditor headphones;
        HomeEditor home_editor;
    };
#ifndef ECHO_DEVICE_OVERLAYS
    LanguageList languages;
#endif
    const char *safe_volume_options[SETTINGS_SAFE_VOLUME_OPTIONS];
    PlugChooser usb;
    bool has_backups;
    bool card_needs_format;
    uint32_t missing_names;
    Screen *about;
    Screen guide;
    uint8_t guide_first;
    uint8_t guide_page;
    uint8_t entries[SETTINGS_CHOICE_COUNT];
    MenuItem groups[SETTINGS_GROUP_COUNT];
    MenuItem items[SETTINGS_ITEM_COUNT];
};

// Increment only when adding a page that warrants an upgrade prompt.
enum {
    GUIDE_REVISION = 1
};
void welcome_guide_bind(SettingsScreens *screens);

Screen *settings_screens_init(SettingsScreens *screens, SettingsContext context,
                              const Theme *theme);
#ifdef ECHO_DEBUG_LOOP
extern const SettingsChooseTables SETTINGS_CHOOSE_TABLES;
#endif
#ifdef ECHO_DEVICE_OVERLAYS
void settings_screens_restore_languages(SettingsScreens *screens);
void settings_screens_restore_sleep(SettingsScreens *screens);
#endif
Screen *settings_screens_usb_modes(SettingsScreens *screens, bool prompt);

ScreenAction settings_screens_sleep(SettingsScreens *screens);
MenuItem hidden_choice_item(SettingsScreens *screens);
MenuItem settings_backup_item(SettingsScreens *screens);
