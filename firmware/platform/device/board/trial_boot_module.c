#include <stddef.h>

#include "app/app.h"
#include "app/debug_loop.h"
#include "app_state.h"
#include "bluetooth_store.h"
#include "board.h"
#include "card_files.h"
#include "core/i18n.h"
#include "core/seam.h"
#include "core/string_builder.h"
#include "debug_probe.h"
#include "device/battery_gauge.h"
#include "device/slot_copy.h"
#include "favorite_playlist.h"
#include "favorites_store.h"
#include "hal/clock.h"
#include "hal/system.h"
#include "headphone_store.h"
#include "internal_volume.h"
#include "language_source.h"
#include "library_rescan.h"
#include "library_store.h"
#include "music_walk.h"
#include "overlay.h"
#include "player.h"
#include "screen_modules.h"
#include "settings_store.h"
#include "spoken_store.h"
#include "trial_module.h"
#include "trial_record.h"
#include "usb_session.h"

enum {
    MESSAGE_CAPACITY = 96,
    PERCENT = 100,
    PERCENT_STEP = 5,
    SECTOR_BYTES = 512,
    OVERLAY_HEADER_WORDS = OVERLAY_HEADER_BYTES / 4
};

static bool record_read(FatVolume *volume, UpdateTrial *trial)
{
    uint8_t bytes[UPDATE_TRIAL_BYTES];
    FatFile record;
    if (!fat_open(volume, UPDATE_TRIAL_PATH, &record) ||
        !fat_read(volume, &record, 0, bytes, sizeof bytes)) {
        return false;
    }
    *trial = update_trial_decode(bytes);
    return true;
}

static bool record_write(FatVolume *volume, UpdateTrial trial)
{
    uint8_t bytes[UPDATE_TRIAL_BYTES];
    update_trial_encode(trial, bytes);
    return trial_record_store(volume, bytes);
}

static bool record_clear(FatVolume *volume)
{
    if (!record_write(volume, (UpdateTrial){UPDATE_TRIAL_NONE, 0})) {
        return false;
    }
    fat_delete(volume, UPDATE_TRIAL_PATH);
    return true;
}

static void keep_diagnostics(FatVolume *volume, uint32_t *buffer)
{
    FatFile file;
    if (!fat_open(volume, UPDATE_TRIAL_PATH, &file) ||
        !fat_read(volume, &file, 0, buffer, UPDATE_TRIAL_FILE_BYTES)) {
        return;
    }
    FatReserveResult reserved =
        fat_reserve(volume, UPDATE_TRIAL_DIAG_PATH, UPDATE_TRIAL_FILE_BYTES);
    if ((reserved == FAT_RESERVE_EXISTS || reserved == FAT_RESERVE_CREATED) &&
        fat_open(volume, UPDATE_TRIAL_DIAG_PATH, &file)) {
        fat_write(volume, &file, 0, buffer, UPDATE_TRIAL_FILE_BYTES);
    }
}

static void roll_back(const TrialDisk *disk, uint32_t *buffer)
{
    const UpdateStorage *storage = &disk->storage;
    SlotValidity validity = slot_copy_check(storage, storage->slot_2, buffer);
    if (validity == SLOT_UNREADABLE) {
        return;
    }
    if (validity == SLOT_INVALID) {
        record_clear(disk->volume);
        return;
    }
    keep_diagnostics(disk->volume, buffer);
    if (trial_record_copy(disk, storage->slot_2, storage->slot_1, buffer,
                          (UpdateProgress){NULL, NULL}) &&
        record_write(disk->volume, (UpdateTrial){UPDATE_TRIAL_ROLLED_BACK, 0})) {
        board_restart_clean();
    }
}

static void take_step(FatVolume *volume, UsbShared *shared, UpdateTrial trial, UpdateTrialStep step)
{
    bool rolled_back = step == UPDATE_TRIAL_STEP_REPORT;
    if (!rolled_back && !record_write(volume, trial)) {
        return;
    }
    shared->trial.running = trial.state == UPDATE_TRIAL_RUNNING;
    shared->trial.promoting = trial.state == UPDATE_TRIAL_PROMOTING;
    shared->trial.rolled_back = rolled_back;
    shared->trial.settle = shared->trial.running ? USB_SETTLE_CHANGED : 0;
    shared->trial.settle |= rolled_back ? USB_SETTLE_CHANGED | USB_SETTLE_ROLLED_BACK : 0;
}

CORE_SEAM bool trial_boot_module_start(UsbShared *shared, uint32_t *buffer, uint32_t charge)
{
    TrialDisk disk;
    UpdateTrial trial;
    if (!trial_record_open(&disk) || !record_read(disk.volume, &trial)) {
        return false;
    }
    if (trial.state == UPDATE_TRIAL_NONE) {
        fat_delete(disk.volume, UPDATE_TRIAL_PATH);
        return false;
    }
    UpdateTrialStep step = update_trial_boot(&trial);
    if (step != UPDATE_TRIAL_STEP_ROLL_BACK) {
        take_step(disk.volume, shared, trial, step);
        return false;
    }
    if (battery_percent_for(charge) < UPDATE_TRIAL_COPY_PERCENT) {
        return true;
    }
    roll_back(&disk, buffer);
    return false;
}

static bool settle(UsbShared *shared)
{
    if (!user_state_module_settle(shared)) {
        return false;
    }
    if ((shared->trial.settle & USB_SETTLE_ROLLED_BACK) == 0) {
        return true;
    }
    FatVolume *volume = internal_volume_mount();
    UpdateTrial trial;
    if (volume == NULL || !record_read(volume, &trial) ||
        (trial.state == UPDATE_TRIAL_ROLLED_BACK && !record_clear(volume))) {
        return false;
    }
    shared->trial.settle = 0;
    return true;
}

static bool running_from_slot_1(const UpdateStorage *storage, uint32_t *buffer,
                                const uint32_t *window)
{
    if (!storage->read(NULL, storage->slot_1 + USB_OVERLAY_IMAGE_OFFSET / SECTOR_BYTES, 1,
                       buffer)) {
        return false;
    }
    for (uint32_t index = 0; index < OVERLAY_HEADER_WORDS; index++) {
        if (buffer[index] != window[index]) {
            return false;
        }
    }
    return true;
}

static void show_backup(uint32_t percent)
{
    char text[MESSAGE_CAPACITY];
    StringBuilder builder = string_builder_make(text, sizeof text);
    i18n_format_counts(&builder, STR_UPDATE_PROGRESS, percent, 0);
    wire_motion_progress(&app_notice.motion, percent, PERCENT);
    app_show_progress(i18n_text(STR_UPDATE_BACKUP), text);
    board_display_service();
}

static void report_backup(void *context, uint32_t done, uint32_t total)
{
    uint32_t *shown = context;
    uint32_t percent = done * PERCENT / total;
    if (percent >= *shown + PERCENT_STEP) {
        *shown = percent;
        show_backup(percent);
        return;
    }
    wire_motion_progress(&app_notice.motion, percent, PERCENT);
    app_animate_notice();
}

static UpdateTrialPromotion promotion(const TrialDisk *disk, const UsbShared *shared,
                                      uint32_t *buffer, const uint32_t *running)
{
    UpdateTrial trial;
    if (!record_read(disk->volume, &trial)) {
        return UPDATE_TRIAL_KEEP;
    }
    SlotValidity validity = slot_copy_check(&disk->storage, disk->storage.slot_1, buffer);
    if (validity == SLOT_UNREADABLE) {
        return UPDATE_TRIAL_KEEP;
    }
    UpdateTrialCheck check = {.confirmed = shared->last_session.end == HAL_USB_END_EJECTED &&
                                           shared->last_session.left_mounted == 0 &&
                                           shared->last_session.internal_write_ok,
                              .slot_1_valid = validity == SLOT_VALID,
                              .running_slot_1 =
                                  validity == SLOT_VALID &&
                                  running_from_slot_1(&disk->storage, buffer, running)};
    return update_trial_promotion(trial.state, check);
}

static bool end_trial(FatVolume *volume, UsbShared *shared)
{
    if (!record_clear(volume)) {
        return false;
    }
    shared->trial.running = false;
    shared->trial.promoting = false;
    shared->trial.charged = false;
    shared->trial.session_due = false;
    return true;
}

static bool promote(const TrialDisk *disk, UsbShared *shared, uint32_t *buffer)
{
    uint32_t shown = 0;
    board_extension_start();
    wire_motion_run(&app_notice.motion, &app_notice.notice, WIRE_SHAPE_ICOSAHEDRON,
                    hal_clock_milliseconds());
    show_backup(shown);
    bool promoted = record_write(disk->volume, (UpdateTrial){UPDATE_TRIAL_PROMOTING, 0});
    if (promoted) {
        shared->trial.promoting = true;
        promoted = trial_record_copy(disk, disk->storage.slot_1, disk->storage.slot_2, buffer,
                                     (UpdateProgress){report_backup, &shown}) &&
                   end_trial(disk->volume, shared);
    }
    wire_motion_end(&app_notice.motion, &app_notice.notice);
    return promoted;
}

CORE_SEAM bool trial_boot_module_unpowered(void)
{
    return !usb_vbus_present();
}

void trial_boot_module_session_end(UsbShared *shared, uint32_t *buffer, const uint32_t *running)
{
    TrialDisk disk;
    if (trial_boot_module_unpowered() || !trial_record_open(&disk)) {
        return;
    }
    UpdateTrialPromotion step = promotion(&disk, shared, buffer, running);
    if (step == UPDATE_TRIAL_CLEAR) {
        end_trial(disk.volume, shared);
        return;
    }
    if (step == UPDATE_TRIAL_PROMOTE && !promote(&disk, shared, buffer)) {
        app_show_notice(i18n_text(STR_UPDATE_FAILED), i18n_text(STR_UPDATE_FAILED_HINT));
        board_wait_for_key();
    }
}

static void rename_stock_label(FatVolume *volume)
{
    if (volume != NULL && !usb_session_shared()->reconnect.in_session) {
        fat_fix_label(volume, FIRMWARE_VOLUME_LABEL, FIRMWARE_STOCK_VOLUME_LABEL);
    }
}

#ifdef ECHO_DEBUG_LOOP
static void check_debug_restart(FatVolume *volume)
{
    static const char RESTART_DONE[] = DEBUG_RESTART_DONE;
    FatFile file;
    char text[sizeof RESTART_DONE - 1];
    if (volume == NULL || usb_session_shared()->reconnect.in_session ||
        !fat_open(volume, DEBUG_RESTART_PATH, &file) || file.size < sizeof text ||
        !fat_read(volume, &file, 0, text, sizeof text)) {
        return;
    }
    for (size_t index = 0; index < sizeof text; index++) {
        if (text[index] != RESTART_DONE[index]) {
            return;
        }
        text[index] = 0;
    }
    if (fat_write(volume, &file, 0, text, sizeof text)) {
        board_debug_note_restarted();
    }
}
#endif

static void start_with_headphones(HeadphoneStore *store)
{
    FatVolume *volume = internal_volume_mount();
    rename_stock_label(volume);
#ifdef ECHO_DEBUG_LOOP
    check_debug_restart(volume);
#endif
    headphone_store_load(store);
}

static bool prepare_storage(size_t *index, CardFilesReport *report, bool charging, bool *finished)
{
    bool pause = card_files_prepare_step(index, report, charging, finished);
    if (*finished) {
        user_state_module_languages();
    }
    return pause;
}

#ifdef ECHO_DEBUG_LOOP
static void load_script(uint32_t length)
{
    DebugScriptHost host = {hal_system_version(), hal_system_restart_pending()};
    debug_script_load(debug_runner_script(), length, host);
    debug_runner_begin();
}
#endif

const TrialBootModuleEntry TRIAL_BOOT_MODULE_ENTRY = {SCREEN_MODULE_MAGIC(TRIAL_BOOT_MODULE_NUMBER),
#ifdef ECHO_DEBUG_LOOP
                                                      load_script,
#endif
                                                      trial_boot_module_start,
                                                      trial_boot_module_session_end,
                                                      user_state_module_needs_settle,
                                                      settle,
                                                      start_with_headphones,
                                                      settings_store_read,
                                                      settings_store_restore_playback,
                                                      player_restore,
                                                      favorites_store_read,
                                                      favorite_playlist_read,
                                                      spoken_store_read,
                                                      listening_log_open,
                                                      library_store_open,
                                                      bluetooth_store_load,
                                                      prepare_storage,
                                                      card_files_report,
                                                      empty_notice_show,
                                                      library_rescan_prepare,
                                                      library_rescan_format,
                                                      language_attach,
                                                      font_pack_decode_extra,
                                                      music_walk_start};
