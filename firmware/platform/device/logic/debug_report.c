#include "device/debug_report.h"

uint32_t debug_report_format(const DebugReportInput *input, char *text, uint32_t capacity)
{
    if (capacity <= DEBUG_REPORT_TAIL_BYTES) {
        return 0;
    }
    DebugReportWriter writer = debug_report_writer(text, capacity);
    debug_report_put_state(&writer, input);
    return debug_report_put_records(&writer, input, capacity);
}
