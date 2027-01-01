#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "app/extension.h"
#include "hal/clock.h"
#include "hal/input.h"
#include "hal/power.h"
#include "hal/system.h"
#include "library/library_names.h"
#include "standby.h"
#include "ui/message_screen.h"
#include "ui/screen.h"
#include "ui/wheel_header.h"
#include "ui/wire_figure.h"
#include "ui/wire_motion.h"

struct AppScreens;

typedef struct ExtensionModuleEntry {
    ExtensionModuleHead head;
    bool (*menu_hold)(struct AppScreens *screens, KeyEvent event);
    void (*standby_follow)(Standby *, PowerPolicy *, const Settings *);
    void (*standby_frame)(Standby *);
    void (*motion_run)(WireMotion *motion, const void *owner, WireShape shape, uint32_t now_ms);
    void (*motion_progress)(WireMotion *motion, uint32_t done, uint32_t total);
    void (*motion_end)(WireMotion *motion, const void *owner);
    bool (*motion_shown)(const WireMotion *motion, const void *owner);
    bool (*motion_due)(const WireMotion *motion, uint32_t now_ms);
    void (*motion_tick)(WireMotion *motion, uint32_t now_ms);
    Rect (*motion_fit)(Rect space);
    void (*motion_draw)(WireMotion *motion, Canvas *canvas, const Theme *theme, Rect space);
    void (*panel_draw)(Canvas *canvas, const Theme *theme, Rect area, const char *text);
    void (*names_translate)(char *text, size_t capacity, LibraryNameKind kind);
    void (*figure_draw)(Canvas *canvas, const Theme *theme, Rect area, WireFigureFrame frame);
    bool (*file_remove)(const char *path);
    bool (*theme_draw)(const Theme *theme, Canvas *canvas, int slot, Rect area);
    void (*forget_time_file)(void);
    bool (*clock_set)(HalWallTime time);
    bool (*clock_restore)(int16_t offset_minutes);
    void (*battery_follow)(struct AppScreens *screens, HalBattery battery, uint32_t now_ms,
                           bool display_on);
    HalRtcRead (*rtc_set)(uint32_t utc_s);
#if BOARD_INPUT_HAS_WHEEL
    void (*wheel_header_draw)(Canvas *canvas, const Theme *theme, const StatusBarState *state,
                              Rect logo);
    bool (*wheel_event)(HalWheelEvent wheel, KeyEvent *event);
    bool (*wheel_before)(KeyEvent *event, uint32_t now_ms);
    bool (*wheel_after)(KeyEvent event);
    void (*wheel_header)(StatusBarState *bar);
#endif
#ifdef ECHO_DEBUG_LOOP
    HalRtcRead (*rtc_read)(void);
#endif
} ExtensionModuleEntry;

extern const ExtensionModuleEntry EXTENSION_MODULE_ENTRY;

bool app_menu_hold(struct AppScreens *screens, KeyEvent event);
