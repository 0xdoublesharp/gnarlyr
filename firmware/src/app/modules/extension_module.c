#include "debug_runner.h"
#include "extension_entry.h"
#include "hal/clock.h"
#include "hal/storage.h"
#include "hal/system.h"
#include "screen_modules.h"
#include "theme_runtime.h"
#include "wheel_control.h"

#ifdef ECHO_DEVICE_MODULE
#include "board.h"
#endif

const ExtensionModuleEntry EXTENSION_MODULE_ENTRY = {
    .menu_hold = app_menu_hold,
    .head = {.magic = SCREEN_MODULE_MAGIC(EXTENSION_MODULE_NUMBER)},
    .standby_follow = standby_follow,
    .standby_frame = standby_frame,
    .motion_run = wire_motion_run,
    .motion_progress = wire_motion_progress,
    .motion_end = wire_motion_end,
    .motion_shown = wire_motion_shown,
    .motion_due = wire_motion_due,
    .motion_tick = wire_motion_tick,
    .motion_fit = wire_motion_fit,
    .motion_draw = wire_motion_draw,
    .panel_draw = message_draw_panel,
    .names_translate = library_names_translate,
    .figure_draw = wire_figure_draw,
    .file_remove = hal_file_remove,
    .theme_draw = theme_art_module_draw,
    .clock_set = hal_clock_set_wall,
    .clock_restore = hal_clock_restore_wall,
    .battery_follow = battery_follow,
#ifdef ECHO_DEVICE_MODULE
    .forget_time_file = board_wall_time_delete_file,
    .rtc_set = hal_system_rtc_set,
#endif
#if BOARD_INPUT_HAS_WHEEL
    .wheel_header_draw = wheel_header_draw,
    .wheel_event = wheel_control_event,
    .wheel_before = wheel_control_before,
    .wheel_after = wheel_control_after,
    .wheel_header = wheel_control_header,
#endif
#ifdef ECHO_DEBUG_LOOP
    .rtc_read = hal_system_rtc_read,
#endif
};
