#include "trial.h"

#include <stddef.h>
#include <string.h>

#include "app/app.h"
#include "audio_process.h"
#include "bluetooth_store.h"
#include "board.h"
#include "card_files.h"
#include "core/deadline.h"
#include "core/i18n.h"
#include "core/seam.h"
#include "device/battery_gauge.h"
#include "device/fat.h"
#include "device/key_ladder.h"
#include "device/slot_copy.h"
#include "device/update_trial.h"
#include "emmc.h"
#include "favorite_playlist.h"
#include "favorites_store.h"
#include "hal/audio.h"
#include "hal/clock.h"
#include "hal/input.h"
#include "hal/power.h"
#include "hal/system.h"
#include "headphone_store.h"
#include "internal_volume.h"
#include "irq.h"
#include "language_source.h"
#include "library_rescan.h"
#include "library_store.h"
#include "mmc.h"
#include "modules/modules.h"
#include "music_walk.h"
#include "overlay.h"
#include "player.h"
#include "settings_store.h"
#include "spoken_store.h"
#include "trial_module.h"
#include "usb.h"
#include "usb_session.h"

enum {
    SECTOR_WORDS = 512 / 4,
    ESCAPE_LADDER_KEY = 1u << KEY_VOLUME_UP,
    ESCAPE_HOLD_MS = 3000,
    DIAG_SNAPSHOT_WORDS = 18,
    DIAG_REPORT_WORDS = 4,
    DIAG_SPARE_WORDS = DIAG_SNAPSHOT_WORDS - DIAG_REPORT_WORDS - sizeof(MmcFailure) / 4 - 5,
    DIAG_AT = 2,
    KEEP_ATTEMPTS = 0xFF
};

#define RECORD_MAGIC 0x54555344u
#define RECORD_RUNNING 0x015B0001u
#define DIAG_MAGIC 0x47414944u

typedef struct TrialSnapshot {
    uint32_t uptime;
    uint32_t clock;
    uint32_t report[DIAG_REPORT_WORDS];
    uint32_t link;
    MmcFailure failure;
    uint32_t session;
    uint32_t written;
    uint32_t spare[DIAG_SPARE_WORDS];
} TrialSnapshot;

typedef struct TrialDiag {
    uint32_t magic;
    TrialSnapshot snapshots[2];
} TrialDiag;

_Static_assert(sizeof(UsbReport) >= DIAG_REPORT_WORDS * 4 &&
                   sizeof(TrialSnapshot) == DIAG_SNAPSHOT_WORDS * 4,
               "trial diagnostics preserve the sector format");

static uint32_t power_since_ms;
static uint32_t escape_since_ms;
static bool power_released;
static bool boot_module_failed;
static uint32_t boot_module_failed_at;
__attribute__((section(".noinit"))) static TrialDiag diag;

void board_slot_cache_invalidate(void);

static uint32_t *copy_buffer(void)
{
    return (uint32_t *)(uintptr_t)(OVERLAY_WINDOW_BASE + OVERLAY_WINDOW_BYTES -
                                   SLOT_COPY_BUFFER_WORDS * 4);
}

enum {
    BOOT_MODULE_RETRY_MS = 10000
};

static const TrialBootModuleEntry *boot_module(void)
{
    uint32_t now_ms = hal_clock_milliseconds();
    if (boot_module_failed &&
        !deadline_elapsed(now_ms, boot_module_failed_at, BOOT_MODULE_RETRY_MS)) {
        return NULL;
    }
    const TrialBootModuleEntry *entry = hal_system_load_module(TRIAL_BOOT_MODULE_NUMBER);
    boot_module_failed = entry == NULL;
    if (boot_module_failed) {
        boot_module_failed_at = now_ms;
    }
    return entry;
}

static uint32_t record_locate(FatVolume *volume)
{
    FatFile record;
    uint32_t lba;
    if (volume != NULL && fat_open(volume, UPDATE_TRIAL_PATH, &record) &&
        record.size >= UPDATE_TRIAL_FILE_BYTES && fat_file_sector(volume, &record, 0, &lba)) {
        return lba;
    }
    return 0;
}

static uint32_t record_header(uint32_t attempts)
{
    return RECORD_RUNNING ^ (attempts << 16 | attempts << 8);
}

__attribute__((noinline)) static bool record_running(const uint32_t *words)
{
    return words[0] == RECORD_MAGIC && words[1] == record_header(words[1] >> 8 & 0xFFu);
}

__attribute__((noinline)) static bool record_commit(uint32_t *sector, uint32_t attempts)
{
    if (attempts <= UPDATE_TRIAL_LIMIT + 1) {
        sector[1] = record_header(attempts);
    }
    if (diag.magic == DIAG_MAGIC) {
        memcpy(sector + DIAG_AT, &diag, sizeof diag);
        diag.magic = 0;
    }
    return emmc_volume_write(NULL, usb_session_shared()->trial.record_lba, 1, sector);
}

static bool count_start(UsbTrial *trial, uint32_t *sector)
{
    uint32_t attempts = sector[1] >> 8 & 0xFFu;
    if (!record_running(sector) || attempts >= UPDATE_TRIAL_LIMIT) {
        return false;
    }
    trial->attempts = (uint8_t)(attempts + 1);
    trial->running = true;
    trial->settle = USB_SETTLE_CHANGED;
    trial->charged = record_commit(sector, trial->attempts);
    trial->session_due = trial->charged;
    return true;
}

bool board_trial_boot(uint32_t charge)
{
    if (battery_boot_cutoff(charge, false)) {
        return true;
    }
    UsbTrial *trial = &usb_session_shared()->trial;
    uint32_t sector[SECTOR_WORDS];
    trial->record_lba = record_locate(internal_volume_mount());
    if (trial->record_lba == 0 || !emmc_volume_read(NULL, trial->record_lba, 1, sector) ||
        count_start(trial, sector)) {
        return false;
    }
    const TrialBootModuleEntry *entry = boot_module();
    return entry != NULL && entry->start(usb_session_shared(), copy_buffer(), charge);
}

CORE_SEAM void headphone_store_load(HeadphoneStore *store)
{
    const TrialBootModuleEntry *entry = boot_module();
    if (entry != NULL) {
        entry->headphones_load(store);
        return;
    }
    *store = (HeadphoneStore){.profiles = {.current = HEADPHONE_PROFILE_NONE},
                              .active = {.left = REPLAY_GAIN_UNITY, .right = REPLAY_GAIN_UNITY},
                              .load = STORE_UNSUPPORTED};
    store->file.needs_reload = true;
    hal_audio_set_headphones(store->active);
}

CORE_SEAM void settings_store_read(SettingsStore *store)
{
    const TrialBootModuleEntry *entry = boot_module();
    if (entry != NULL) {
        entry->settings_read(store);
        return;
    }
    store->settings = settings_defaults();
    store->has_saved = false;
    store->has_saved_buttons = false;
    store->unread = true;
}

CORE_SEAM void settings_store_restore_playback(const SettingsStore *store, Player *player,
                                               uint32_t seed)
{
    const TrialBootModuleEntry *entry = boot_module();
    if (entry != NULL) {
        entry->restore_playback(store, player, seed);
    }
}

CORE_SEAM bool player_restore(Player *player, bool cold_start)
{
    const TrialBootModuleEntry *entry = boot_module();
    player->storage.write_blocked = entry == NULL;
    return entry != NULL && entry->player_restore(player, cold_start);
}

CORE_SEAM StoreLoad favorites_store_read(Favorites *favorites)
{
    const TrialBootModuleEntry *entry = boot_module();
    return entry != NULL ? entry->favorites_read(favorites) : STORE_UNSUPPORTED;
}

CORE_SEAM bool favorite_playlist_read(const Library *library, LibraryExtraPlaylist *extra,
                                      uint16_t *indexed)
{
    const TrialBootModuleEntry *entry = boot_module();
    return entry != NULL && entry->favorite_playlist_read(library, extra, indexed);
}

CORE_SEAM StoreLoad spoken_store_read(Bookmarks *bookmarks)
{
    const TrialBootModuleEntry *entry = boot_module();
    return entry != NULL ? entry->spoken_read(bookmarks) : STORE_UNSUPPORTED;
}

CORE_SEAM StoreLoad listening_log_open(ListeningLog *log, ListeningLogConfig config)
{
    const TrialBootModuleEntry *entry = boot_module();
    if (entry != NULL) {
        return entry->listening_open(log, config);
    }
    *log = (ListeningLog){
        .file = config.file, .root = {.next = 1}, .enabled = config.enabled, .needs_reload = true};
    return STORE_UNREADABLE;
}

CORE_SEAM bool library_store_open(LibraryStore *store)
{
    const TrialBootModuleEntry *entry = boot_module();
    if (entry != NULL) {
        return entry->library_open(store);
    }
    if (store->available) {
        hal_file_close(&store->file);
    }
    store->available = false;
    store->library = (Library){0};
    return false;
}

CORE_SEAM void bluetooth_store_load(BluetoothSaved *saved)
{
    const TrialBootModuleEntry *entry = boot_module();
    if (entry != NULL) {
        entry->bluetooth_load(saved);
        return;
    }
    *saved = (BluetoothSaved){.enabled = false, .count = 0};
}

CORE_SEAM bool card_files_prepare_step(size_t *prepare_index, CardFilesReport *report,
                                       bool charging, bool *finished)
{
    const TrialBootModuleEntry *entry = boot_module();
    if (entry != NULL) {
        return entry->card_files_prepare(prepare_index, report, charging, finished);
    }
    *finished = true;
    return false;
}

void card_files_report(CardFilesReport files, uint32_t now_ms)
{
    const TrialBootModuleEntry *entry = boot_module();
    if (entry != NULL) {
        entry->card_files_report(files, now_ms);
    }
}

CORE_COLD void board_trial_switch_off_empty(void)
{
    const TrialBootModuleEntry *entry = boot_module();
    if (entry != NULL) {
        entry->empty_notice();
    }
    hal_power_off(true);
}

bool language_attach(const char *code, const LanguageSource *custom)
{
    const TrialBootModuleEntry *entry = boot_module();
    if (entry != NULL) {
        return entry->attach_language(code, custom);
    }
    const SettingsModuleEntry *settings = hal_system_load_module(SCREEN_MODULE_SETTINGS);
    return settings != NULL && settings->attach_language(code, custom);
}

bool font_pack_decode_extra(FontPackExtra *extra, const uint8_t *header, uint32_t size)
{
    const TrialBootModuleEntry *entry = boot_module();
    return entry != NULL && entry->decode_extra(extra, header, size);
}

bool music_walk_start(uint32_t files, bool *unchecked)
{
    const TrialBootModuleEntry *entry = boot_module();
    *unchecked = entry == NULL;
    return entry != NULL && entry->music_walk(files, unchecked);
}

const char *library_rescan_format(const RescanOutcome *outcome, bool covers, char *text,
                                  uint32_t capacity)
{
    ScanResult result = covers ? outcome->cover_result : outcome->result;
    bool refused = result == SCAN_NO_CODE || result == SCAN_RESTART_NEEDED;
    const TrialBootModuleEntry *entry = refused ? NULL : boot_module();
    if (entry == NULL) {
        return i18n_text(result == SCAN_RESTART_NEEDED ? STR_RESTART_TO_FINISH : STR_SCAN_NO_CODE);
    }
    return entry->rescan_format(outcome, covers, text, capacity);
}

ScanResult library_rescan_prepare(uint32_t *capacity, HalFile *scratch)
{
    const TrialBootModuleEntry *entry = boot_module();
    return entry != NULL ? entry->rescan_prepare(capacity, scratch) : SCAN_NO_CODE;
}

bool hal_system_settle_user_state(bool requested)
{
    UsbShared *shared = usb_session_shared();
    const TrialBootModuleEntry *entry = boot_module();
    if (entry == NULL) {
        return false;
    }
    if (!requested && !entry->needs_settle(shared)) {
        return true;
    }
    board_audio_shut_down();
    board_audio_process_forget();
    return entry->settle(shared);
}

void board_trial_report(void)
{
    UsbTrial *trial = &usb_session_shared()->trial;
    if (trial->rolled_back) {
        trial->rolled_back = false;
        app_show_notice(i18n_text(STR_UPDATE_ROLLED_BACK), i18n_text(STR_UPDATE_ROLLED_BACK_HINT));
        board_wait_for_key();
    }
}

__attribute__((noinline, noclone)) static void write_record(uint32_t attempts)
{
    uint32_t lba = usb_session_shared()->trial.record_lba;
    uint32_t sector[SECTOR_WORDS];
    if (lba != 0 && emmc_volume_read(NULL, lba, 1, sector) && record_running(sector)) {
        record_commit(sector, attempts);
    }
}

static void diag_snapshot(TrialSnapshot *snapshot, const UsbShared *shared)
{
    snapshot->failure = mmc_last_failure();
    snapshot->uptime = hal_clock_milliseconds();
    snapshot->clock = hal_system_clock_mhz() | (uint32_t)shared->high_speed_failed << 16;
    memcpy(snapshot->report, &shared->report, sizeof snapshot->report);
    snapshot->link = (uint32_t)shared->link.step | (uint32_t)shared->link.high_speed_allowed << 8 |
                     (uint32_t)shared->link.dedicated_fifos << 16;
    snapshot->session =
        (uint32_t)shared->last_session.end | (uint32_t)shared->last_session.internal_write_ok << 8;
    snapshot->written = shared->last_session.internal_written;
}

void board_trial_snapshot(uint32_t kind)
{
    UsbShared *shared = usb_session_shared();
    if (hal_system_restart_pending()) {
        shared->trial.record_lba = 0;
        board_slot_cache_invalidate();
        return;
    }
    if (!shared->trial.running) {
        return;
    }
    diag_snapshot(&diag.snapshots[kind], shared);
    if (kind != 0) {
        shared->trial.record_lba = record_locate(internal_volume_remount());
    }
    diag.magic = DIAG_MAGIC;
    write_record(KEEP_ATTEMPTS);
}

static bool discharge(bool failed)
{
    UsbTrial *trial = &usb_session_shared()->trial;
    bool charged = trial->charged;
    if (charged) {
        trial->charged = false;
        write_record(failed ? UPDATE_TRIAL_LIMIT : trial->attempts - 1u);
    }
    return charged;
}

void board_trial_end(void)
{
    if (board_display_shown() && i18n_attached()) {
        discharge(false);
    }
}

void board_trial_settle(void)
{
    if (hal_clock_milliseconds() >= UPDATE_TRIAL_SETTLE_MS) {
        board_trial_end();
    }
}

void board_trial_fail(void)
{
    if (discharge(true)) {
        board_restart_clean();
    }
}

bool board_trial_running(void)
{
    return usb_session_shared()->trial.running;
}

void board_trial_session_starting(void)
{
    UsbTrial *trial = &usb_session_shared()->trial;
    trial->counted = trial->session_due;
    trial->session_due = false;
    if (trial->counted) {
        write_record(trial->attempts + trial->charged);
    }
    trial->charged = false;
}

bool board_trial_session_ended(void)
{
    UsbShared *shared = usb_session_shared();
#ifdef ECHO_DEBUG_LOOP
    trial_start_script(shared);
#endif
    bool confirmed = shared->trial.running && shared->last_session.end == HAL_USB_END_EJECTED &&
                     shared->last_session.left_mounted == 0 &&
                     shared->last_session.internal_write_ok;
    const TrialBootModuleEntry *entry = confirmed || shared->trial.promoting ? boot_module() : NULL;
    if (entry == NULL) {
        return false;
    }
    entry->session_end(shared, copy_buffer(), (const uint32_t *)(uintptr_t)OVERLAY_WINDOW_BASE);
    board_slot_cache_invalidate();
    return !shared->trial.running && !shared->trial.promoting;
}

static bool escape_held(void)
{
    bool power = board_power_key_down();
    uint32_t primask = irq_save();
    power_released |= !power;
    bool released = power_released;
    irq_restore(primask);
    return power && (released || !board_start_after_loader()) && usb_vbus_present() &&
           (board_input_held() & ~(1u << KEY_POWER)) == ESCAPE_LADDER_KEY;
}

bool hal_input_loader_keys_held(void)
{
    return escape_held();
}

void board_trial_poll_power(uint32_t now_ms)
{
    if (!escape_held()) {
        escape_since_ms = now_ms;
    } else if (deadline_elapsed(now_ms, escape_since_ms, ESCAPE_HOLD_MS)) {
        board_loader_reboot();
    }
    if (!usb_session_shared()->trial.running || !board_power_key_down()) {
        power_since_ms = now_ms;
    } else if (deadline_elapsed(now_ms, power_since_ms, UPDATE_TRIAL_RESET_HOLD_MS)) {
        board_restart();
    }
}
