#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "app/extension.h"
#include "hal/clock.h"
#include "hal/input.h"
#include "hal/system.h"
#include "playback/listening_log.h"
#include "standby.h"
#include "ui/screen.h"
#include "ui/wheel_header.h"
#include "ui/wire_figure.h"
#include "ui/wire_motion.h"

struct AppScreens;
struct AppState;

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
    void (*figure_draw)(Canvas *canvas, const Theme *theme, Rect area, WireFigureFrame frame);
    bool (*file_remove)(const char *path);
    bool (*theme_draw)(const Theme *theme, Canvas *canvas, int slot, Rect area);
    void (*forget_time_file)(void);
    bool (*clock_set)(HalWallTime time);
    bool (*clock_restore)(int16_t offset_minutes);
    StoreResult (*listening_log_append)(ListeningLog *log, const ListeningPlay *play);
    StoreResult (*listening_log_note)(ListeningLog *log, ListeningEvent event);
    HalRtcRead (*rtc_set)(uint32_t utc_s);
#if BOARD_INPUT_HAS_WHEEL
    void (*wheel_header_draw)(Canvas *canvas, const Theme *theme, const StatusBarState *state,
                              Rect logo);
    bool (*wheel_event)(struct AppState *state, HalWheelEvent wheel, KeyEvent *event);
    bool (*wheel_before)(struct AppState *state, KeyEvent *event, uint32_t now_ms);
    bool (*wheel_after)(struct AppState *state, KeyEvent event);
    void (*wheel_header)(struct AppState *state, StatusBarState *bar);
#endif
#ifdef ECHO_DEBUG_LOOP
    HalRtcRead (*rtc_read)(void);
#endif
} ExtensionModuleEntry;

extern const ExtensionModuleEntry EXTENSION_MODULE_ENTRY;

bool app_menu_hold(struct AppScreens *screens, KeyEvent event);
