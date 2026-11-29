#include "device/battery_gauge.h"

#include <stddef.h>

#include "core/deadline.h"
#include "core/seam.h"

enum {
    FULL_SCALE_MILLIVOLTS = 5000,
    ADC_STEPS = 1024,
    PERCENT_PER_POINT = 10,
    CHARGING_OFFSET_MILLIVOLTS = 50
};

static const uint16_t CURVE_MILLIVOLTS[] = {3450, 3580, 3660, 3710, 3750, 3800,
                                            3850, 3920, 4000, 4100, 4200};

uint32_t battery_millivolts(uint16_t raw)
{
    return (uint32_t)raw * FULL_SCALE_MILLIVOLTS / ADC_STEPS;
}

bool battery_boot_cutoff(uint32_t millivolts, bool usb_power)
{
    return !usb_power && millivolts < BATTERY_BOOT_CUTOFF_MILLIVOLTS;
}

uint8_t battery_percent_for(uint32_t millivolts)
{
    size_t points = sizeof CURVE_MILLIVOLTS / sizeof CURVE_MILLIVOLTS[0];
    if (millivolts <= CURVE_MILLIVOLTS[0]) {
        return 0;
    }
    for (size_t index = 1; index < points; index++) {
        uint32_t low = CURVE_MILLIVOLTS[index - 1];
        uint32_t high = CURVE_MILLIVOLTS[index];
        if (millivolts <= high) {
            uint32_t within = (millivolts - low) * PERCENT_PER_POINT / (high - low);
            return (uint8_t)((index - 1) * PERCENT_PER_POINT + within);
        }
    }
    return (uint8_t)((points - 1) * PERCENT_PER_POINT);
}

void battery_gauge_init(BatteryGauge *gauge)
{
    *gauge = (BatteryGauge){.count = 0, .next = 0};
}

void battery_gauge_add(BatteryGauge *gauge, uint16_t raw)
{
    gauge->millivolts[gauge->next] = battery_millivolts(raw);
    gauge->next = (gauge->next + 1) % BATTERY_GAUGE_READINGS;
    if (gauge->count < BATTERY_GAUGE_READINGS) {
        gauge->count++;
    }
}

void battery_gauge_restart(BatteryGauge *gauge)
{
    if (gauge->count == 0) {
        return;
    }
    uint32_t latest = (gauge->next + BATTERY_GAUGE_READINGS - 1) % BATTERY_GAUGE_READINGS;
    gauge->millivolts[0] = gauge->millivolts[latest];
    gauge->count = 1;
    gauge->next = 1;
}

bool battery_gauge_known(const BatteryGauge *gauge)
{
    return gauge->count > 0;
}

uint32_t battery_gauge_millivolts(const BatteryGauge *gauge)
{
    if (gauge->count == 0) {
        return 0;
    }
    uint32_t total = 0;
    for (uint32_t index = 0; index < gauge->count; index++) {
        total += gauge->millivolts[index];
    }
    return total / gauge->count;
}

uint32_t battery_gauge_recent_millivolts(const BatteryGauge *gauge)
{
    uint32_t count =
        gauge->count < BATTERY_RECENT_READINGS ? gauge->count : BATTERY_RECENT_READINGS;
    if (count == 0) {
        return 0;
    }
    uint32_t total = 0;
    for (uint32_t back = 1; back <= count; back++) {
        total += gauge->millivolts[(gauge->next + BATTERY_GAUGE_READINGS - back) %
                                   BATTERY_GAUGE_READINGS];
    }
    return total / count;
}

uint8_t battery_gauge_percent(const BatteryGauge *gauge, bool charging)
{
    uint32_t millivolts = battery_gauge_millivolts(gauge);
    if (!charging) {
        return battery_percent_for(millivolts);
    }
    millivolts =
        millivolts > CHARGING_OFFSET_MILLIVOLTS ? millivolts - CHARGING_OFFSET_MILLIVOLTS : 0;
    uint8_t percent = battery_percent_for(millivolts);
    return percent < BATTERY_CHARGING_MAX_PERCENT ? percent : BATTERY_CHARGING_MAX_PERCENT;
}

void battery_display_init(BatteryDisplay *display)
{
    *display = (BatteryDisplay){.shown_known = false, .shown = 0};
}

uint8_t battery_display_update(BatteryDisplay *display, uint8_t percent, bool usb_power)
{
    if (!display->shown_known) {
        *display = (BatteryDisplay){.shown_known = true, .shown = percent};
        return percent;
    }
    int change = (int)percent - display->shown;
    if (usb_power && change >= BATTERY_DISPLAY_STEP) {
        display->shown = (uint8_t)(percent - BATTERY_DISPLAY_RISE_LAG);
    } else if (change <= -(usb_power ? BATTERY_DISPLAY_REVERSE_STEP : BATTERY_DISPLAY_LOAD_STEP) ||
               (!usb_power && change >= BATTERY_DISPLAY_LOAD_STEP)) {
        display->shown = percent;
    }
    return display->shown;
}

uint8_t battery_display_rise_to_full(BatteryDisplay *display, uint32_t now_ms)
{
    if (!display->shown_known) {
        *display = (BatteryDisplay){.shown_known = true, .shown = BATTERY_FULL_PERCENT};
    } else if (display->shown < BATTERY_FULL_PERCENT &&
               deadline_elapsed(now_ms, display->stepped_ms, BATTERY_FULL_STEP_MS)) {
        display->shown++;
        display->stepped_ms = now_ms;
    }
    return display->shown;
}

void charge_tracker_init(ChargeTracker *tracker)
{
    *tracker = (ChargeTracker){.usb_power = false};
}

static void follow_plateau(ChargeTracker *tracker, ChargeReading reading)
{
    uint32_t level = tracker->plateau_millivolts;
    uint32_t drift =
        reading.millivolts > level ? reading.millivolts - level : level - reading.millivolts;
    if (drift > CHARGE_PLATEAU_BAND_MILLIVOLTS || reading.millivolts < CHARGE_FULL_MIN_MILLIVOLTS) {
        tracker->plateau_millivolts = reading.millivolts;
        tracker->plateau_since_ms = reading.now_ms;
    } else if (!tracker->topping &&
               deadline_elapsed(reading.now_ms, tracker->plateau_since_ms, CHARGE_PLATEAU_MS)) {
        tracker->topping = true;
        tracker->lifted_ms = reading.now_ms;
    }
    if (tracker->topping && !reading.status_high &&
        deadline_elapsed(reading.now_ms, tracker->lifted_ms, CHARGE_TOPPING_STEP_MS)) {
        tracker->lift++;
        tracker->lifted_ms = reading.now_ms;
    }
}

ChargeState charge_tracker_update(ChargeTracker *tracker, ChargeReading reading)
{
    if (!reading.usb_power) {
        charge_tracker_init(tracker);
        return CHARGE_ON_BATTERY;
    }
    if (!tracker->usb_power) {
        *tracker = (ChargeTracker){.usb_power = true, .usb_since_ms = reading.now_ms};
    }
    if (tracker->full) {
        return CHARGE_FULL;
    }
    tracker->pin_low_seen |= !reading.status_high;
    follow_plateau(tracker, reading);
    bool settled = deadline_elapsed(reading.now_ms, tracker->usb_since_ms, CHARGE_SETTLE_MS);
    bool rail_full = reading.millivolts >= CHARGE_FULL_RAIL_MILLIVOLTS;
    if (!rail_full) {
        tracker->cell_millivolts = reading.millivolts;
    }
    bool charged = tracker->cell_millivolts >= CHARGE_FULL_CELL_MILLIVOLTS;
    bool near_full = charged || tracker->topping;
    bool looks_full =
        settled &&
        (reading.status_high ? reading.millivolts >= CHARGE_FULL_MIN_MILLIVOLTS && near_full
                             : rail_full && charged);
    if (!looks_full) {
        tracker->high_seen = false;
        return CHARGE_CHARGING;
    }
    if (!tracker->high_seen) {
        tracker->high_seen = true;
        tracker->high_since_ms = reading.now_ms;
    }
    if (!deadline_elapsed(reading.now_ms, tracker->high_since_ms, CHARGE_FULL_HOLD_MS)) {
        return CHARGE_CHARGING;
    }
    tracker->full = true;
    return CHARGE_FULL;
}

uint8_t battery_shown_percent(BatteryDisplay *display, const BatteryGauge *gauge,
                              const ChargeTracker *tracker, BatteryShowing showing)
{
    if (showing.state == CHARGE_FULL && !showing.disabled) {
        return battery_display_rise_to_full(display, showing.now_ms);
    }
    bool charging = showing.state == CHARGE_CHARGING && !showing.disabled;
    bool flowing = charging && (!showing.status_high || tracker->pin_low_seen);
    uint32_t percent = battery_gauge_percent(gauge, flowing);
    if (charging) {
        percent += tracker->lift;
        percent = percent < BATTERY_CHARGING_MAX_PERCENT ? percent : BATTERY_CHARGING_MAX_PERCENT;
    }
    return battery_display_update(display, (uint8_t)percent, showing.usb_power);
}

CORE_COLD bool battery_care_charge(bool charging, BatteryCareReading reading)
{
    if (!reading.usb_power) {
        return false;
    }
    uint8_t mode = reading.mode;
    if ((mode != 2 && mode != 3) || !reading.known) {
        return true;
    }
    uint16_t low = mode == 3 ? 3950 : 3600;
    uint16_t high = mode == 3 ? 4050 : 3800;
    return reading.millivolts < low ? true : reading.millivolts >= high ? false : charging;
}
