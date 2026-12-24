#include "app/debug_loop.h"
#include "debug_probe.h"
#include "debug_report_module.h"

static void finish_report(DebugReportWriter *writer)
{
    DebugReportInput input = {.script = debug_runner_script(),
                              .interrupted_line = board_debug_interrupted_line(),
                              .log = debug_loop_log(),
                              .profile = board_profile(),
                              .power = {.history = &board_debug_history}};
    board_profile_held = true;
    (void)debug_report_put_records(writer, &input, DEBUG_REPORT_BYTES);
    board_profile_held = false;
}

const DebugRecordsEntry DEBUG_RECORDS_MODULE_ENTRY = {
    .magic = DEBUG_RECORDS_MODULE_MAGIC,
    .finish = finish_report,
#ifdef RTC_DAC_PROBE
    .clock_read = hal_system_rtc_read,
#endif
};
