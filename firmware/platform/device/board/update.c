#include "usb_session.h"

#include <stddef.h>

#include "app/app.h"
#include "app_state.h"
#include "audio_dsp.h"
#include "board.h"
#include "core/i18n.h"
#include "core/string_builder.h"
#include "debug_probe.h"
#include "device/fat.h"
#include "device/storage_reserve.h"
#include "device/update_names.h"
#include "device/update_trial.h"
#include "device/updater.h"
#include "emmc.h"
#include "hal/board_caps.h"
#include "hal/clock.h"
#include "hal/power.h"
#include "internal_volume.h"
#include "trial_module.h"

enum {
    MESSAGE_CAPACITY = 96,
    PERCENT_STEP = 5,
    PERCENT = 100,
    RESTART_HOLD_MS = 2000,
    BOTH_SLOTS_TEXT_BYTES = 10
};

static char update_path[UPDATE_NAME_CAPACITY];
static StringId install_title;

static FatVolume *volume;
static FatFile file;
static uint32_t last_percent;
static UsbShared *shared;

static bool read_update(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    (void)context;
    return fat_read(volume, &file, offset, buffer, length);
}

static void show_percent(uint32_t percent)
{
    char text[MESSAGE_CAPACITY];
    StringBuilder builder = string_builder_make(text, sizeof text);
    i18n_format_counts(&builder, STR_UPDATE_PROGRESS, percent, 0);
    wire_motion_progress(&app_notice.motion, percent, PERCENT);
    app_show_progress(i18n_text(install_title), text);
    board_display_service();
}

static void report(void *context, uint32_t done, uint32_t total)
{
    (void)context;
    uint32_t percent = done * PERCENT / total;
    if (percent >= last_percent + PERCENT_STEP) {
        last_percent = percent;
        show_percent(percent);
        return;
    }
    wire_motion_progress(&app_notice.motion, percent, PERCENT);
    app_animate_notice();
}

static void remove_update_file(void)
{
    fat_delete(volume, update_path);
}

static bool mount_volume(EmmcInfo *info)
{
    if (!emmc_start(info)) {
        return false;
    }
    volume = internal_volume_remount();
    return volume != NULL;
}

static bool open_update(UpdateStorage *storage)
{
    EmmcInfo info;
    if (!mount_volume(&info) || (BOARD_EMMC_SLOT_2_HALF_AREA && info.layout.slot_2 == 0) ||
        !update_open(volume, update_path, &file)) {
        return false;
    }
    *storage = (UpdateStorage){emmc_read,          emmc_write,         NULL,
                               info.layout.slot_1, info.layout.slot_2, info.layout.slot_sectors};
    return true;
}

static bool both_slots_requested(void)
{
    static const char TEXT[BOTH_SLOTS_TEXT_BYTES] = {'B', 'O', 'T', 'H', ' ',
                                                     'S', 'L', 'O', 'T', 'S'};
    char bytes[BOTH_SLOTS_TEXT_BYTES];
    FatFile request;
    if (!fat_open(volume, UPDATE_BOTH_SLOTS_PATH, &request) ||
        request.size < BOTH_SLOTS_TEXT_BYTES ||
        !fat_read(volume, &request, 0, bytes, sizeof bytes)) {
        return false;
    }
    for (uint32_t index = 0; index < BOTH_SLOTS_TEXT_BYTES; index++) {
        if (bytes[index] != TEXT[index]) {
            return false;
        }
    }
    return true;
}

static bool podium_switch(UpdateCheck check)
{
    return BOARD_UPDATER_PROFILE == BOARD_UPDATER_ECHO && check == UPDATE_OTHER;
}

static bool write_slots(const UpdateFile *update, const UpdateStorage *storage, bool both)
{
    TrialInstall job = {
        {volume, *storage}, update, usb_session_buffer(), (UpdateProgress){report, NULL}};
    bool installed = trial_module_install(&job, both);
    if (installed && both) {
        fat_delete(volume, UPDATE_BOTH_SLOTS_PATH);
    }
    return installed;
}

static void wait_for_restart(bool fiio)
{
    const char *title = i18n_text(fiio ? STR_UPDATE_INSTALLED_STOCK : STR_UPDATE_INSTALLED);
    wire_motion_progress(&app_notice.motion, PERCENT, PERCENT);
    app_show_progress(title, i18n_text(STR_UPDATE_UNPLUG));
    do {
        board_wait_for_power_hold(RESTART_HOLD_MS);
        app_show_progress(title, i18n_text(STR_UPDATE_UNPLUG_FIRST));
    } while (hal_power_battery().usb_power);
    app_show_progress(title, i18n_text(STR_UPDATE_TURNING_OFF));
    board_display_service();
    hal_power_off(false);
}

static void finish_failed(UpdateCheck check)
{
    wire_motion_end(&app_notice.motion, &app_notice.notice);
    app_show_notice(i18n_text(STR_UPDATE_FAILED), i18n_text(STR_UPDATE_FAILED_HINT));
    board_wait_for_key();
    if (podium_switch(check)) {
        board_restart_clean();
    }
}

static bool prepare_cleanup(bool stock)
{
    if (!stock || BOARD_UPDATER_PROFILE != BOARD_UPDATER_FOSI_NEO) {
        return true;
    }
    // After Fosi replaces both slots, fat_delete cannot load its module from either one.
    return board_audio_dsp_load(volume->type == FAT_TYPE_EXFAT ? STORAGE_RESERVE_EXFAT_MODULE_NUMBER
                                                               : STORAGE_RESERVE_MODULE_NUMBER);
}

static void install(const UpdateFile *update, const UpdateStorage *storage, UpdateCheck check,
                    bool both)
{
    bool stock = check == UPDATE_STOCK;
    bool fiio = stock && BOARD_UPDATER_PROFILE != BOARD_UPDATER_FOSI_NEO;
    if (!prepare_cleanup(stock)) {
        finish_failed(check);
        return;
    }
    install_title = fiio ? STR_UPDATE_INSTALLING_STOCK : STR_UPDATE_INSTALLING;
    last_percent = 0;
    show_percent(0);
    shared->flash_rewritten = true;
    bool installed = write_slots(update, storage, both || stock || podium_switch(check));
    if (updater_should_remove_file(check, installed)) {
        remove_update_file();
    }
    if (!installed) {
        finish_failed(check);
        return;
    }
    debug_restart_after_install(volume, shared);
    wait_for_restart(fiio);
}

static void show_refused(const char *name)
{
    char text[MESSAGE_CAPACITY];
    StringBuilder builder = string_builder_make(text, sizeof text);
    i18n_format_text(&builder, STR_UPDATE_REFUSED, name);
    app_show_notice(i18n_text(STR_UPDATE_NOT_INSTALLED), text);
    board_wait_for_key();
}

static void show_checking(const char *name)
{
    char text[MESSAGE_CAPACITY];
    StringBuilder builder = string_builder_make(text, sizeof text);
    i18n_format_text(&builder, STR_UPDATE_CHECKING, name);
    board_extension_start();
    wire_motion_run(&app_notice.motion, &app_notice.notice, WIRE_SHAPE_ICOSAHEDRON,
                    hal_clock_milliseconds());
    app_show_progress(i18n_text(STR_UPDATE), text);
}

static void finish_skipped(UpdateCheck check, bool both, const char *name)
{
    wire_motion_end(&app_notice.motion, &app_notice.notice);
    if (both && check == UPDATE_ALREADY_INSTALLED) {
        fat_delete(volume, UPDATE_BOTH_SLOTS_PATH);
    }
    if (updater_should_remove_file(check, false)) {
        remove_update_file();
    }
    if (check == UPDATE_INVALID) {
        show_refused(name);
    }
}

void update_after_usb(UsbShared *state)
{
    UpdateStorage storage;
    shared = state;
    if (!open_update(&storage)) {
        return;
    }
    _Static_assert(UPDATER_SCRATCH_WORDS * 4 <= USB_SESSION_BUFFER_BYTES,
                   "the USB write buffer holds the scratch");
    updater_use_scratch(usb_session_buffer());
    UpdateFile update = {read_update, file.size, NULL};
    const char *name = update_path + 1;
    show_checking(name);
    bool both = both_slots_requested();
    UpdateCheck check = updater_check(&update, &storage, both);
    if (check == UPDATE_VALID || check == UPDATE_STOCK || podium_switch(check)) {
        install(&update, &storage, check, both);
    } else {
        finish_skipped(check, both, name);
    }
}
