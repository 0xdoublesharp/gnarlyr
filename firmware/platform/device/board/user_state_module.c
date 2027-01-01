#include "trial_module.h"

#include <stddef.h>

#include "app/app.h"
#include "app_render.h"
#include "app_state.h"
#include "board.h"
#include "button_caps.h"
#include "core/deadline.h"
#include "core/drive_path.h"
#include "core/i18n.h"
#include "core/seam.h"
#include "device/audio_process.h"
#include "device/slot_copy.h"
#include "extension_entry.h"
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

enum {
    SETTLE_FRAME_MS = 2 * WIRE_MOTION_FRAME_MS
};

static BlockDevice settle_devices[2];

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
    board_extension_start();
    wire_motion_run(&app_notice.motion, &app_notice.notice, WIRE_SHAPE_ICOSAHEDRON,
                    hal_clock_milliseconds());
    app_show_notice(i18n_text(restoring ? STR_RESTORE_BACKUP : STR_UPDATE),
                    i18n_text(restoring ? STR_RESTORING_SETTINGS : STR_UPDATE_SAVING_SETTINGS));
}

static void draw_figure(void *context, Canvas *canvas)
{
    (void)context;
    const ExtensionModuleEntry *code = hal_system_extension_code();
    const Theme *theme = app_notice.notice.config.theme;
    canvas_fill_rect(canvas, app_notice.motion.area, theme->colors.background);
    code->motion_draw(&app_notice.motion, canvas, theme, app_notice.motion.area);
}

static void settle_tick(void)
{
    const ExtensionModuleEntry *code = hal_system_extension_code();
    uint32_t now_ms = hal_clock_milliseconds();
    if (code == NULL || app_notice.motion.owner != &app_notice.notice ||
        !code->motion_due(&app_notice.motion, now_ms) ||
        !deadline_elapsed(now_ms, app_notice.motion.ticked_ms, SETTLE_FRAME_MS) ||
        rect_is_empty(app_notice.motion.area)) {
        return;
    }
    code->motion_tick(&app_notice.motion, now_ms);
    app_render_area(app_notice.motion.area, (FrameDrawer){draw_figure, NULL});
}

static bool settle_read(void *context, uint32_t lba, uint32_t count, void *buffer)
{
    const BlockDevice *device = context;
    settle_tick();
    return device->read(device->context, lba, count, buffer);
}

static bool settle_write(void *context, uint32_t lba, uint32_t count, const void *buffer)
{
    const BlockDevice *device = context;
    settle_tick();
    return device->write(device->context, lba, count, buffer);
}

static void follow_volume(FatVolume *volume, BlockDevice *saved)
{
    if (volume == NULL) {
        return;
    }
    *saved = volume->device;
    volume->device = (BlockDevice){settle_read, saved, saved->write != NULL ? settle_write : NULL};
}

static void leave_volume(FatVolume *volume, const BlockDevice *saved)
{
    if (volume != NULL) {
        volume->device = *saved;
    }
}

static bool run_settle(UserStateDisk *disk, bool changed)
{
    UserStateIo io = user_state_fat_io(disk, (uint8_t *)(uintptr_t)USER_STATE_BUFFER_BASE,
                                       SLOT_COPY_BUFFER_WORDS * 4);
    io.busy = show_saving;
    FatVolume *music = disk->music != disk->internal ? disk->music : NULL;
    follow_volume(disk->internal, &settle_devices[0]);
    follow_volume(music, &settle_devices[1]);
    bool settled = user_state_run(&io, hal_system_version(), changed);
    leave_volume(music, &settle_devices[1]);
    leave_volume(disk->internal, &settle_devices[0]);
    wire_motion_end(&app_notice.motion, &app_notice.notice);
    return settled;
}

bool user_state_module_needs_settle(UsbShared *shared)
{
    if (shared->trial.settle != 0) {
        return true;
    }
    /* Stock updaters can preserve an older build's settings without leaving a trial record. */
    UserStateDisk disk = {.internal = internal_volume_mount()};
    UserStateIo io = user_state_fat_io(&disk, NULL, 0);
    if (disk.internal == NULL || !user_state_build_changed(&io, hal_system_version())) {
        return false;
    }
    shared->trial.settle = USB_SETTLE_CHANGED;
    return true;
}

CORE_SEAM bool user_state_module_settle(UsbShared *shared)
{
    bool changed = (shared->trial.settle & USB_SETTLE_CHANGED) != 0;
    FatVolume *internal = internal_volume_mount();
    FatVolume *music = hal_file_volume() == HAL_VOLUME_CARD ? board_music_volume() : internal;
    UserStateDisk disk = {.internal = internal, .music = music};
    if (internal == NULL || !run_settle(&disk, changed)) {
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
        UserStateDisk disk = {.internal = internal};
        UserStateIo io = user_state_fat_io(&disk, (uint8_t *)(uintptr_t)USER_STATE_BUFFER_BASE,
                                           LANGUAGE_BUFFER_BYTES);
        const char *build = hal_system_version();
        button_caps_refresh(&io, build);
        disc_caps_refresh(&io, build);
        player_caps_refresh(&io, build);
        language_descriptor_refresh(&io, build);
    }
}
