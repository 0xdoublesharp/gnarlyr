#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app/rescan_module.h"
#include "device/updater.h"
#include "gfx/font_pack_extra.h"
#include "playback/listening_log.h"
#include "playback/store.h"
#include "settings/user_state.h"
#include "trial_record.h"

#define TRIAL_BOOT_MODULE_NUMBER 15u

struct UsbShared;
struct HeadphoneStore;
struct SettingsStore;
struct Player;
struct Favorites;
struct Library;
struct LibraryStore;
struct LibraryExtraPlaylist;
struct Bookmarks;
struct BluetoothSaved;
struct CardFilesReport;
struct LanguageSource;

typedef struct TrialBootModuleEntry {
    uint32_t magic;
#ifdef ECHO_DEBUG_LOOP
    void (*load_script)(uint32_t length);
#endif
    bool (*start)(struct UsbShared *shared, uint32_t *buffer, uint32_t charge);
    void (*session_end)(struct UsbShared *shared, uint32_t *buffer, const uint32_t *running);
    bool (*needs_settle)(struct UsbShared *shared);
    bool (*settle)(struct UsbShared *shared);
    void (*headphones_load)(struct HeadphoneStore *store);
    void (*settings_read)(struct SettingsStore *store);
    void (*restore_playback)(const struct SettingsStore *store, struct Player *player,
                             uint32_t seed);
    bool (*player_restore)(struct Player *player, bool cold_start);
    StoreLoad (*favorites_read)(struct Favorites *favorites);
    bool (*favorite_playlist_read)(const struct Library *library,
                                   struct LibraryExtraPlaylist *extra, uint16_t *indexed);
    StoreLoad (*spoken_read)(struct Bookmarks *bookmarks);
    StoreLoad (*listening_open)(ListeningLog *log, ListeningLogConfig config);
    bool (*library_open)(struct LibraryStore *store);
    void (*bluetooth_load)(struct BluetoothSaved *saved);
    bool (*card_files_prepare)(size_t *prepare_index, struct CardFilesReport *report, bool charging,
                               bool *finished);
    void (*card_files_report)(struct CardFilesReport files, uint32_t now_ms);
    void (*empty_notice)(void);
    ScanResult (*rescan_prepare)(uint32_t *capacity, HalFile *scratch);
    const char *(*rescan_format)(const RescanOutcome *outcome, bool covers, char *text,
                                 uint32_t capacity);
    bool (*attach_language)(const char *code, const struct LanguageSource *custom);
    bool (*decode_extra)(FontPackExtra *extra, const uint8_t *header, uint32_t size);
    bool (*music_walk)(uint32_t files, bool *unchecked);
} TrialBootModuleEntry;

typedef struct TrialInstall {
    TrialDisk disk;
    const UpdateFile *update;
    uint32_t *buffer;
    UpdateProgress progress;
} TrialInstall;

extern const TrialBootModuleEntry TRIAL_BOOT_MODULE_ENTRY;

#ifdef ECHO_DEBUG_LOOP
void trial_start_script(struct UsbShared *shared);
#endif

bool trial_module_install(const TrialInstall *install, bool both);
bool trial_boot_module_unpowered(void);
void empty_notice_show(void);
bool trial_boot_module_start(struct UsbShared *shared, uint32_t *buffer, uint32_t charge);
void trial_boot_module_session_end(struct UsbShared *shared, uint32_t *buffer,
                                   const uint32_t *running);
bool user_state_module_needs_settle(struct UsbShared *shared);
bool user_state_module_settle(struct UsbShared *shared);
void user_state_module_languages(void);
void language_descriptor_refresh(const UserStateIo *io, const char *build);
