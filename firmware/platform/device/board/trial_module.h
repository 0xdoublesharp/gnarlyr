#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "device/updater.h"
#include "library/library_scan.h"
#include "playback/store.h"
#include "settings/user_state.h"
#include "trial_record.h"

#define TRIAL_BOOT_MODULE_NUMBER 15u

struct UsbShared;
struct HeadphoneStore;
struct SettingsStore;
struct Player;
struct Favorites;
struct Bookmarks;
struct Library;
struct ListeningObservation;
struct ListeningStore;
struct HalFile;
struct FontPackExtra;
struct RescanOutcome;
struct BluetoothSaved;
struct CardFilesReport;
struct CardStartScan;

typedef struct TrialBootModuleEntry {
    uint32_t magic;
    bool (*start)(struct UsbShared *shared, uint32_t *buffer, uint32_t charge);
    void (*session_end)(struct UsbShared *shared, uint32_t *buffer, const uint32_t *running);
    bool (*settle)(struct UsbShared *shared);
    void (*headphones_load)(struct HeadphoneStore *store);
    void (*settings_read)(struct SettingsStore *store);
    bool (*player_restore)(struct Player *player, bool cold_start);
    StoreLoad (*favorites_read)(struct Favorites *favorites);
    StoreLoad (*spoken_read)(struct Bookmarks *bookmarks);
    void (*spoken_write)(const struct Bookmarks *bookmarks);
    void (*listening_load)(struct ListeningStore *store, const struct Library *library);
    void (*listening_begin)(struct ListeningStore *store, struct ListeningObservation observation,
                            uint32_t now_ms);
    void (*listening_save_pending)(struct ListeningStore *store, uint32_t now_ms);
    ScanResult (*rescan_prepare)(uint32_t *capacity, struct HalFile *scratch);
    const char *(*rescan_message)(struct RescanOutcome outcome, char *text, uint32_t capacity);
    bool (*font_parse_extra)(const uint8_t *header, uint32_t file_size, struct FontPackExtra *out);
    void (*bluetooth_load)(struct BluetoothSaved *saved);
    bool (*card_files_prepare)(size_t *prepare_index, struct CardFilesReport *report, bool charging,
                               bool *finished);
    struct CardStartScan (*card_start_scan)(bool created, bool available, bool rebuilt);
} TrialBootModuleEntry;

typedef struct TrialInstall {
    TrialDisk disk;
    const UpdateFile *update;
    uint32_t *buffer;
    UpdateProgress progress;
} TrialInstall;

extern const TrialBootModuleEntry TRIAL_BOOT_MODULE_ENTRY;

bool trial_module_install(const TrialInstall *install, bool both);
bool trial_boot_module_unpowered(void);
bool trial_boot_module_start(struct UsbShared *shared, uint32_t *buffer, uint32_t charge);
void trial_boot_module_session_end(struct UsbShared *shared, uint32_t *buffer,
                                   const uint32_t *running);
bool user_state_module_settle(struct UsbShared *shared);
void user_state_module_languages(void);
void language_descriptor_refresh(const UserStateIo *io, const char *build);
