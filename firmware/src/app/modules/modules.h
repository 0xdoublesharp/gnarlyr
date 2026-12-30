#pragma once

#include <stdbool.h>

#include "app_screens.h"
#include "core/debug_script.h"
#include "hal/power.h"
#include "headphone_store.h"
#include "library/music_fingerprint.h"
#include "screen_modules.h"
#include "screens/wire_boot.h"

struct LanguageSource;

typedef struct PlayingModuleEntry {
    ScreenModuleEntry module;
    int (*section)(const BrowseScreen *browse, int index);
    ListSections (*sections)(const BrowseScreen *browse, int index);
    void (*now_playing_attach)(NowPlayingScreen *now_playing);
    void (*wire_boot)(Canvas *canvas, const Theme *theme, const Fade *fade, const char *text);
    Screen *(*artist_strip)(AppScreens *screens, BrowseScreen *browse, BrowseQuery albums);
    bool (*only_album)(const BrowseScreen *browse, BrowseQuery albums, BrowseQuery *album);
    Screen *(*song_actions)(BrowseScreen *browse, uint16_t track, const char *name);
    bool (*genre_item)(const BrowseScreen *browse, int index, BrowseItem *item);
    void (*update_browse_rows)(BrowseScreen *browse, bool entering);
    void (*draw_browse_rows)(const BrowseScreen *browse, Canvas *canvas);
    ScreenAction (*play_browse_item)(BrowseScreen *browse, int index, BrowseItem item);
} PlayingModuleEntry;

typedef struct ViewsModuleEntry {
    ScreenModuleEntry module;
    void (*cancel)(MixtapeUi *ui);
    void (*step)(MixtapeUi *ui, uint32_t now_ms);
    Screen *(*add)(MixtapeUi *ui, uint16_t track);
    void (*theme_boot)(ThemeRuntime *runtime);
    void (*theme_restore)(ThemeRuntime *runtime);
    Screen *(*manage)(AppScreens *screens, uint16_t track, SongManage manage);
} ViewsModuleEntry;

typedef struct ClockModuleEntry {
    ScreenModuleEntry module;
    void (*charge_observe)(HalBattery battery, uint32_t now_ms);
    void (*charge_draw)(Canvas *canvas, const Theme *theme, HalBattery battery, uint32_t now_ms);
} ClockModuleEntry;

extern const ClockModuleEntry CLOCK_MODULE_ENTRY;

typedef struct ListeningModuleEntry {
    ScreenModuleEntry module;
    void (*cancel)(AppScreens *screens);
} ListeningModuleEntry;

extern const PlayingModuleEntry PLAYING_MODULE_ENTRY;
extern const PlayingModuleEntry STAGE_MODULE_ENTRY;
extern const PlayingModuleEntry TAPE_MODULE_ENTRY;
extern const ViewsModuleEntry VIEWS_MODULE_ENTRY;
extern const ListeningModuleEntry LISTENING_MODULE_ENTRY;
extern const ScreenModuleEntry FORMAT_MODULE_ENTRY;

typedef struct SettingsModuleEntry {
    ScreenModuleEntry module;
    ScreenAction (*menu_hold)(AppScreens *screens, uint8_t action);
    Screen *(*language_row)(AppScreens *screens);
    Screen *(*usb_modes)(AppScreens *screens, bool prompt);
    Screen *(*shuffle_all)(AppScreens *screens);
    const struct SettingsChooseTables *choose_tables;
    void (*dac_headphones)(HeadphoneStore *store, uint8_t chosen, Player *player,
                           SettingsStore *settings);
    bool (*file_sound)(HalFile file, const char *code);
    void (*cycle_gain)(SettingsStore *store, Player *player, Toast *toast);
    bool (*attach_language)(const char *code, const struct LanguageSource *custom);
} SettingsModuleEntry;

extern const SettingsModuleEntry SETTINGS_MODULE_ENTRY;

typedef enum LibraryBrowseMode {
    LIBRARY_BROWSE_OPTIONS,
    LIBRARY_BROWSE_HOLD,
    LIBRARY_BROWSE_STRIP
} LibraryBrowseMode;

typedef struct LibraryModuleEntry {
    ScreenModuleEntry module;
    Screen *(*open)(AppScreens *screens, BrowseQuery source, bool edit_search);
    Screen *(*options)(AppScreens *screens, BrowseQuery source);
    Screen *(*info)(AppScreens *screens, uint16_t track);
    Screen *(*tags)(AppScreens *screens, uint16_t track);
    Screen *(*browse)(AppScreens *screens, BrowseScreen *browse, LibraryBrowseMode mode);
    void (*step)(AppScreens *screens, uint32_t now_ms);
    void (*cancel)(AppScreens *screens);
} LibraryModuleEntry;

extern const LibraryModuleEntry LIBRARY_MODULE_ENTRY;

extern const ParametricModuleEntry EQUALIZER_MODULE_ENTRY;
