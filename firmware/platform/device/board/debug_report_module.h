#pragma once

#include <stdint.h>

#include "device/debug_report.h"
#include "hal/system.h"
#include "usb_session.h"

#define DEBUG_REPORT_MODULE_NUMBER 22u
#define DEBUG_REPORT_MODULE_MAGIC (0x004D5344u | (DEBUG_REPORT_MODULE_NUMBER << 24))
#define DEBUG_RECORDS_MODULE_NUMBER 23u
#define DEBUG_RECORDS_MODULE_MAGIC (0x004D5344u | (DEBUG_RECORDS_MODULE_NUMBER << 24))

typedef struct DebugReportEntry {
    uint32_t magic;
    uint32_t (*begin)(const UsbShared *shared, uint32_t reason, uint32_t readable,
                      DebugReportWriter *writer);
} DebugReportEntry;

typedef struct DebugRecordsEntry {
    uint32_t magic;
    void (*finish)(DebugReportWriter *writer);
    HalRtcRead (*clock_read)(void);
} DebugRecordsEntry;

extern const DebugReportEntry DEBUG_REPORT_MODULE_ENTRY;
extern const DebugRecordsEntry DEBUG_RECORDS_MODULE_ENTRY;
