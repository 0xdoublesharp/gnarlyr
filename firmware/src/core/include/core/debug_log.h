#pragma once

#include <stdint.h>

enum {
    DEBUG_LOG_CAPACITY = 48,
    DEBUG_LOG_TEXT_BYTES = 7,
    DEBUG_FRAME_PARTS = 6,
    DEBUG_PLAYER_STANDBY = 3,
    DEBUG_SCAN_PHASE_SHIFT = 24,
    DEBUG_SCAN_NUMBER_MASK = 0xFFFFFF,
    DEBUG_COVER_FULL = 1u << 16,
    DEBUG_COVER_FOUND = 1u << 17,
    DEBUG_COVER_ALBUM_MASK = 0xFFFF
};

typedef enum DebugScanPhase {
    DEBUG_SCAN_START,
    DEBUG_SCAN_LIBRARY,
    DEBUG_SCAN_COVERS,
    DEBUG_SCAN_COVERS_DONE,
    DEBUG_SCAN_COVERS_STOPPED,
    DEBUG_SCAN_UP_TO_DATE,
    DEBUG_SCAN_EMMC_OK,
    DEBUG_SCAN_EMMC_FAILED,
    DEBUG_SCAN_EMMC_FLAG_LOST,
    DEBUG_SCAN_PHASE_COUNT
} DebugScanPhase;

typedef enum DebugEventKind {
    DEBUG_EVENT_KEY,
    DEBUG_EVENT_SCREEN,
    DEBUG_EVENT_PLAYER,
    DEBUG_EVENT_UNDERRUN,
    DEBUG_EVENT_OUTPUT_UNDERRUN,
    DEBUG_EVENT_REFUSAL,
    DEBUG_EVENT_STORAGE,
    DEBUG_EVENT_USB_START,
    DEBUG_EVENT_USB_END,
    DEBUG_EVENT_SCRIPT,
    DEBUG_EVENT_POWER,
    DEBUG_EVENT_USB_CONNECT,
    DEBUG_EVENT_SCAN,
    DEBUG_EVENT_COVER,
    DEBUG_EVENT_DISPLAY_FALLBACK,
    DEBUG_EVENT_LADDER,
    DEBUG_EVENT_SUPPLY,
    DEBUG_EVENT_KIND_COUNT
} DebugEventKind;

typedef enum DebugBootStep {
    DEBUG_BOOT_CLOCK,
    DEBUG_BOOT_DISPLAY,
    DEBUG_BOOT_GLYPHS,
    DEBUG_BOOT_APP,
    DEBUG_BOOT_FRAME,
    DEBUG_BOOT_EXTENSION,
    DEBUG_BOOT_INTERACTIVE,
    DEBUG_BOOT_AUDIO,
    DEBUG_BOOT_COUNT
} DebugBootStep;

typedef enum DebugReportReason {
    DEBUG_REPORT_NONE,
    DEBUG_REPORT_USB_SESSION,
    DEBUG_REPORT_SHUTDOWN,
    DEBUG_REPORT_AUTO_OFF,
    DEBUG_REPORT_SLEEP_TIMER,
    DEBUG_REPORT_LOW_BATTERY,
    DEBUG_REPORT_UNPLUGGED,
    DEBUG_REPORT_RESTART,
    DEBUG_REPORT_NO_HOST,
    DEBUG_REPORT_REASON_COUNT
} DebugReportReason;

typedef struct DebugEvent {
    uint32_t time_ms;
    uint32_t value;
    uint8_t kind;
    char text[DEBUG_LOG_TEXT_BYTES];
} DebugEvent;

typedef struct DebugLog {
    DebugEvent events[DEBUG_LOG_CAPACITY];
    uint32_t recorded;
    uint32_t next_slot;
} DebugLog;

typedef struct DebugRefusals {
    uint32_t count;
    uint32_t time_ms;
    uint32_t value;
} DebugRefusals;

typedef struct DebugFrames {
    uint32_t count;
    uint32_t total_us;
    uint32_t worst_us;
    uint32_t update_us;
    uint32_t draw_us;
    uint32_t send_us;
    uint32_t part_us[DEBUG_FRAME_PARTS];
} DebugFrames;

DebugEvent debug_event_make(uint32_t time_ms, DebugEventKind kind, uint32_t value,
                            const char *text);
void debug_log_reset(DebugLog *log);
void debug_log_record(DebugLog *log, const DebugEvent *event);
uint32_t debug_log_count(const DebugLog *log);
uint32_t debug_log_dropped(const DebugLog *log);
const DebugEvent *debug_log_at(const DebugLog *log, uint32_t index);
