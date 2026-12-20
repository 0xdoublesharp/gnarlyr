#include <stdint.h>

#include "app/app.h"
#include "app/debug_loop.h"
#include "board.h"
#include "core/seam.h"
#include "dac.h"
#include "debug_probe.h"
#include "hal/clock.h"
#include "hal/power.h"
#include "hal/storage.h"
#include "hal/system.h"
#include "sd.h"
#include "usb.h"
#include "usb_registers.h"
#include "usb_session.h"

enum {
    SLOT_DIGIT = sizeof "/" FIRMWARE_DATA_DIRECTORY "/debug/report" - 1,
    MICROSECONDS_PER_MILLISECOND = 1000
};

static const char REPORT_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/debug/report0.txt";

typedef struct ReportPath {
    char text[sizeof REPORT_PATH];
} ReportPath;

static ReportPath slot_path(uint32_t slot)
{
    ReportPath path;
    for (uint32_t index = 0; index < sizeof REPORT_PATH; index++) {
        path.text[index] = REPORT_PATH[index];
    }
    path.text[SLOT_DIGIT] = (char)('0' + slot);
    return path;
}

static DebugReportPlace place_for(char *head, bool cold_start)
{
    DebugReportSlot slots[DEBUG_REPORT_SLOTS];
    for (uint32_t slot = 0; slot < DEBUG_REPORT_SLOTS; slot++) {
        ReportPath path = slot_path(slot);
        bool read = hal_internal_file_read(path.text, head, DEBUG_REPORT_HEAD_BYTES);
        slots[slot] = read ? debug_report_read_head(head, DEBUG_REPORT_HEAD_BYTES)
                           : (DebugReportSlot){.valid = false};
    }
    return debug_report_place(slots, cold_start);
}

static uint8_t gauge_percent(const BatteryGauge *gauge, HalBattery battery, bool pin_high)
{
    if (!battery.usb_power || battery.charge_disabled) {
        return battery_gauge_percent(gauge, false);
    }
    if (battery.charging && !pin_high) {
        return battery_gauge_percent(gauge, true);
    }
    uint32_t millivolts = battery_gauge_millivolts(gauge);
    millivolts = millivolts > BATTERY_SLOW_OFFSET_MILLIVOLTS
                     ? millivolts - BATTERY_SLOW_OFFSET_MILLIVOLTS
                     : 0;
    uint8_t percent = battery_percent_for(millivolts);
    return percent < BATTERY_CHARGING_MAX_PERCENT ? percent : BATTERY_CHARGING_MAX_PERCENT;
}

static DebugReportPower power_now(HalBattery battery)
{
    BatteryGauge gauge = board_battery_gauge();
    BoardChargePin pin = board_power_charge_pin();
    BoardBatteryReading reading = board_debug_battery_raw();
    BatteryDisplay shown = board_power_shown();
    uint32_t millivolts = battery_gauge_millivolts(&gauge);
    return (DebugReportPower){.vbus = usb_vbus_present(),
                              .usb_powered = board_usb_core_powered(),
                              .usb_kept_on = board_debug_usb_kept_on(),
                              .pin_known = pin.ready,
                              .pin_high = pin.high,
                              .adc_known = reading.known,
                              .adc_from_gauge = gauge.count != 0,
                              .adc_raw = reading.raw,
                              .gauge_readings = gauge.count,
                              .gauge_millivolts = millivolts,
                              .percent_plain = battery_percent_for(millivolts),
                              .percent_gauge = gauge_percent(&gauge, battery, pin.high),
                              .shown_known = shown.shown_known,
                              .percent_shown = shown.shown,
                              .history = board_debug_power_history()};
}

static DebugReportUsbWords usb_words_now(void)
{
    DebugReportUsbWords words = {.grf_start = board_debug_grf_start(),
                                 .core_known = board_usb_core_powered()};
    board_debug_read_grf(words.grf);
    if (words.core_known) {
        words.gotgctl = read_register(GOTGCTL);
    }
    return words;
}

static uint64_t wide_clock_us(uint32_t uptime_ms, uint32_t low_us)
{
    uint64_t base = (uint64_t)uptime_ms * MICROSECONDS_PER_MILLISECOND;
    int64_t absolute = (int64_t)base + (int32_t)(low_us - (uint32_t)base);
    return absolute < 0 ? 0 : (uint64_t)absolute;
}

static void expand_boot_times(uint64_t *boot_us)
{
    const DebugBootMarks *marks = debug_loop_boot_times();
    for (int index = 0; index < DEBUG_BOOT_COUNT; index++) {
        boot_us[index] = (marks->recorded & (1u << index)) != 0
                             ? wide_clock_us(marks->ms[index], marks->us[index]) + 1u
                             : 0;
    }
}

static void gather(DebugReportInput *input, const UsbShared *shared, uint32_t reason,
                   uint64_t *boot_us)
{
    HalBattery battery = hal_power_battery();
    uint32_t uptime_ms = hal_clock_milliseconds();
    uint32_t low_us = hal_clock_microseconds();
    expand_boot_times(boot_us);
    input->reason = (DebugReportReason)reason;
    input->name = FIRMWARE_NAME;
    input->version = hal_system_version();
    input->uptime_ms = uptime_ms;
    input->standby = *app_standby();
    input->clock_mhz = hal_system_clock_mhz();
    input->clock_us = wide_clock_us(uptime_ms, low_us);
    input->idle_us = board_idle_microseconds();
    input->battery = battery;
    input->battery_estimate = app_battery_estimate();
    input->power = power_now(battery);
    input->start = hal_system_start_info();
    input->usb = shared->last_session;
    input->usb_words = usb_words_now();
    input->audio = *board_debug_audio();
    input->bluetooth = &hal_bluetooth_status()->link;
    input->dac = dac_path_diagnostics();
    input->frames = app_debug_frames();
    input->loop = board_debug_loop();
    input->card = sd_start_log();
    input->script = debug_runner_script();
    input->interrupted_line = board_debug_interrupted_line();
    input->log = debug_loop_log();
    input->refusals = *debug_loop_refusals();
    input->boot_us = boot_us;
    input->profile = board_profile();
}

static bool reserved(const char *path)
{
    HalReserveResult result = hal_internal_file_reserve(path, DEBUG_REPORT_BYTES);
    return result == HAL_RESERVE_EXISTS || result == HAL_RESERVE_CREATED;
}

CORE_SEAM void debug_report_write(const UsbShared *shared, uint32_t reason)
{
    char *text = (char *)usb_session_buffer();
    uint64_t boot_us[DEBUG_BOOT_COUNT];
    DebugReportInput input;
    gather(&input, shared, reason, boot_us);
    bool cold_start = debug_report_cold_start(&input.start, input.uptime_ms);
    DebugReportPlace place = place_for(text, cold_start);
    ReportPath path = slot_path(place.slot);
    input.sequence = place.sequence;
    board_profile_hold(true);
    debug_report_format(&input, text, DEBUG_REPORT_BYTES);
    board_profile_hold(false);
    if (reserved(path.text)) {
        hal_internal_file_write(path.text, text, DEBUG_REPORT_BYTES);
    }
}
