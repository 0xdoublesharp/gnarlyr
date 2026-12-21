#include <stddef.h>

#include "core/seam.h"
#include "extension_entry.h"
#include "hal/audio.h"
#include "hal/storage.h"
#include "hal/system.h"
#include "theme_runtime.h"
#include "wheel_control.h"

static const ExtensionModuleEntry *extension(void)
{
    return hal_system_extension_code();
}

void wire_motion_run(WireMotion *motion, const void *owner, WireShape shape, uint32_t now_ms)
{
    const ExtensionModuleEntry *code = extension();
    if (code != NULL) {
        code->motion_run(motion, owner, shape, now_ms);
    }
}

void wire_motion_progress(WireMotion *motion, uint32_t done, uint32_t total)
{
    const ExtensionModuleEntry *code = extension();
    if (code != NULL) {
        code->motion_progress(motion, done, total);
    }
}

void wire_motion_end(WireMotion *motion, const void *owner)
{
    const ExtensionModuleEntry *code = extension();
    if (code != NULL) {
        code->motion_end(motion, owner);
    }
}

bool wire_motion_shown(const WireMotion *motion, const void *owner)
{
    const ExtensionModuleEntry *code = extension();
    return code != NULL && code->motion_shown(motion, owner);
}

CORE_SEAM bool wire_motion_due(const WireMotion *motion, uint32_t now_ms)
{
    const ExtensionModuleEntry *code = extension();
    return code != NULL && code->motion_due(motion, now_ms);
}

void wire_motion_tick(WireMotion *motion, uint32_t now_ms)
{
    const ExtensionModuleEntry *code = extension();
    if (code != NULL) {
        code->motion_tick(motion, now_ms);
    }
}

Rect wire_motion_fit(Rect space)
{
    const ExtensionModuleEntry *code = extension();
    return code != NULL ? code->motion_fit(space) : (Rect){space.x, space.y, 0, 0};
}

void wire_motion_draw(WireMotion *motion, Canvas *canvas, const Theme *theme, Rect space)
{
    const ExtensionModuleEntry *code = extension();
    if (code != NULL) {
        code->motion_draw(motion, canvas, theme, space);
    }
}

bool hal_file_remove(const char *path)
{
    const ExtensionModuleEntry *code = extension();
    return code != NULL && code->file_remove(path);
}

CORE_SEAM bool theme_art_module_draw(const Theme *theme, Canvas *canvas, int slot, Rect area)
{
    const ExtensionModuleEntry *code = extension();
    return code != NULL && code->theme_draw(theme, canvas, slot, area);
}

bool hal_clock_restore_wall(int16_t offset_minutes)
{
    const ExtensionModuleEntry *code = extension();
    return code != NULL && code->clock_restore(offset_minutes);
}

bool app_menu_hold(struct AppScreens *screens, KeyEvent event)
{
    const ExtensionModuleEntry *code = extension();
    return code != NULL && code->menu_hold(screens, event);
}

void standby_follow(Standby *standby, PowerPolicy *power, const Settings *settings)
{
    const ExtensionModuleEntry *code = extension();
    if (code != NULL) {
        code->standby_follow(standby, power, settings);
    }
}

void standby_frame(Standby *standby)
{
    const ExtensionModuleEntry *code = extension();
    if (code != NULL) {
        code->standby_frame(standby);
    }
}

StoreResult listening_log_append(ListeningLog *log, const ListeningPlay *play)
{
    const ExtensionModuleEntry *code = extension();
    return code != NULL ? code->listening_log_append(log, play) : STORE_IDLE;
}

StoreResult listening_log_note(ListeningLog *log, ListeningEvent event)
{
    const ExtensionModuleEntry *code = extension();
    return code != NULL ? code->listening_log_note(log, event) : STORE_IDLE;
}

#if BOARD_INPUT_HAS_WHEEL
void wheel_header_draw(Canvas *canvas, const Theme *theme, const StatusBarState *state, Rect logo)
{
    const ExtensionModuleEntry *code = extension();
    if (code != NULL) {
        code->wheel_header_draw(canvas, theme, state, logo);
    }
}

bool wheel_control_event(AppState *state, HalWheelEvent wheel, KeyEvent *event)
{
    const ExtensionModuleEntry *code = extension();
    if (code != NULL) {
        return code->wheel_event(state, wheel, event);
    }
    *event = (KeyEvent){.key = wheel.detents > 0 ? KEY_VOLUME_UP : KEY_VOLUME_DOWN, .repeats = 1};
    return true;
}

bool wheel_control_before(AppState *state, KeyEvent *event, uint32_t now_ms)
{
    const ExtensionModuleEntry *code = extension();
    return code == NULL || code->wheel_before(state, event, now_ms);
}

bool wheel_control_after(AppState *state, KeyEvent event)
{
    const ExtensionModuleEntry *code = extension();
    return code != NULL && code->wheel_after(state, event);
}

void wheel_control_header(AppState *state, StatusBarState *bar)
{
    const ExtensionModuleEntry *code = extension();
    if (code != NULL) {
        code->wheel_header(state, bar);
    }
}
#endif
