#include <stddef.h>
#include <stdint.h>

#include "audio_dsp.h"
#include "core/seam.h"
#include "debug_probe.h"
#include "debug_report_module.h"
#include "hal/storage.h"
#include "usb_session.h"

enum {
    SLOT_DIGIT = sizeof "/" FIRMWARE_DATA_DIRECTORY "/debug/report" - 1
};

static const char REPORT_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/debug/report0.txt";

typedef struct ReportPath {
    char text[sizeof REPORT_PATH];
} ReportPath;

_Static_assert((int)DEBUG_REPORT_BYTES <= (int)USB_SESSION_BUFFER_BYTES,
               "the session buffer holds a report");

static ReportPath slot_path(uint32_t slot)
{
    ReportPath path;
    for (uint32_t index = 0; index < sizeof REPORT_PATH; index++) {
        path.text[index] = REPORT_PATH[index];
    }
    path.text[SLOT_DIGIT] = (char)('0' + slot);
    return path;
}

static uint32_t read_heads(char *text)
{
    uint32_t readable = 0;
    for (uint32_t slot = 0; slot < DEBUG_REPORT_SLOTS; slot++) {
        ReportPath path = slot_path(slot);
        if (hal_internal_file_read(path.text, text + slot * DEBUG_REPORT_HEAD_BYTES,
                                   DEBUG_REPORT_HEAD_BYTES)) {
            readable |= 1u << slot;
        }
    }
    return readable;
}

static uint32_t begin_report(const UsbShared *shared, uint32_t reason, DebugReportWriter *writer)
{
    uint32_t readable = read_heads(writer->text.buffer);
    uint8_t previous;
    const DebugReportEntry *entry = board_audio_dsp_borrow(DEBUG_REPORT_MODULE_NUMBER, &previous);
    uint32_t slot =
        entry != NULL ? entry->begin(shared, reason, readable, writer) : DEBUG_REPORT_SLOTS;
    board_audio_dsp_return(previous);
    return slot;
}

static bool finish_report(DebugReportWriter *writer)
{
    uint8_t previous;
    const DebugRecordsEntry *entry = board_audio_dsp_borrow(DEBUG_RECORDS_MODULE_NUMBER, &previous);
    if (entry != NULL) {
        entry->finish(writer);
    }
    board_audio_dsp_return(previous);
    return entry != NULL;
}

static bool reserved(const char *path)
{
    HalReserveResult result = hal_internal_file_reserve(path, DEBUG_REPORT_BYTES);
    return result == HAL_RESERVE_EXISTS || result == HAL_RESERVE_CREATED;
}

CORE_SEAM void debug_report_write(const UsbShared *shared, uint32_t reason)
{
    char *text = (char *)usb_session_buffer();
    DebugReportWriter writer = debug_report_writer(text, DEBUG_REPORT_BYTES);
    uint32_t slot = begin_report(shared, reason, &writer);
    if (slot >= DEBUG_REPORT_SLOTS || !finish_report(&writer)) {
        return;
    }
    ReportPath path = slot_path(slot);
    if (reserved(path.text)) {
        hal_internal_file_write(path.text, text, DEBUG_REPORT_BYTES);
    }
}
