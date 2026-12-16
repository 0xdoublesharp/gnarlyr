#include "trial_module.h"

#include <stddef.h>

#include "app/app.h"
#include "board.h"
#include "button_caps.h"
#include "core/drive_path.h"
#include "core/i18n.h"
#include "core/seam.h"
#include "device/audio_process.h"
#include "device/slot_copy.h"
#include "hal/storage.h"
#include "hal/system.h"
#include "internal_volume.h"
#include "language.h"
#include "language_source.h"
#include "overlay.h"
#include "settings_store.h"
#include "storage_reset.h"
#include "usb_session.h"
#include "user_state_fat.h"

#define USER_STATE_BUFFER_BASE                                                                     \
    (OVERLAY_WINDOW_BASE + OVERLAY_WINDOW_BYTES - SLOT_COPY_BUFFER_WORDS * 4)
#define LANGUAGE_BUFFER_BYTES (AUDIO_PROCESS_BASE - USER_STATE_BUFFER_BASE)

_Static_assert(USER_STATE_BUFFER_BASE + LANGUAGE_BUFFER_BYTES <= AUDIO_PROCESS_BASE,
               "language refresh stays below the audio processing slot");
_Static_assert(LANGUAGE_BUFFER_BYTES >= 512, "language refresh holds a sector");

static void attach_saved_language(void)
{
    uint8_t bytes[SETTINGS_FILE_SIZE];
    Settings saved;
    LanguageSource custom;
    const char *code = "";
    if (hal_internal_file_read(SETTINGS_STORE_PATH, bytes, sizeof bytes) &&
        settings_decode(bytes, sizeof bytes, &saved)) {
        code = saved.language;
    }
    if (language_source_open(code, &custom)) {
        hal_file_close(&custom.file);
        code = "";
    }
    (void)language_load(code);
}

static void show_saving(void *context, bool restoring)
{
    (void)context;
    if (!i18n_attached()) {
        attach_saved_language();
    }
    app_show_notice(i18n_text(restoring ? STR_RESTORE_BACKUP : STR_UPDATE),
                    i18n_text(restoring ? STR_RESTORING_SETTINGS : STR_UPDATE_SAVING_SETTINGS));
}

CORE_SEAM bool user_state_module_settle(UsbShared *shared)
{
    bool changed = (shared->trial.settle & USB_SETTLE_CHANGED) != 0;
    FatVolume *internal = internal_volume_mount();
    FatVolume *music = hal_file_volume() == HAL_VOLUME_CARD ? board_music_volume() : internal;
    UserStateDisk disk = {internal, music};
    UserStateIo io = user_state_fat_io(&disk, (uint8_t *)(uintptr_t)USER_STATE_BUFFER_BASE,
                                       SLOT_COPY_BUFFER_WORDS * 4);
    io.busy = show_saving;
    if (internal == NULL || !user_state_run(&io, hal_system_version(), changed)) {
        return false;
    }
    shared->trial.settle &= USB_SETTLE_ROLLED_BACK;
    return true;
}

CORE_SEAM void user_state_module_languages(void)
{
    const char *root = DRIVE_PATH_INTERNAL_ROOT;
    FatVolume *internal = board_route_volume(&root);
    if (internal != NULL) {
        UserStateDisk disk = {internal, NULL};
        UserStateIo io = user_state_fat_io(&disk, (uint8_t *)(uintptr_t)USER_STATE_BUFFER_BASE,
                                           LANGUAGE_BUFFER_BYTES);
        const char *build = hal_system_version();
        button_caps_refresh(&io, build);
        disc_caps_refresh(&io, build);
        player_caps_refresh(&io, build);
        language_descriptor_refresh(&io, build);
    }
}
