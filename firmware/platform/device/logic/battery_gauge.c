#include "device/battery_gauge.h"

#include <stddef.h>

#include "core/deadline.h"
#include "core/seam.h"

enum {
    FULL_SCALE_MILLIVOLTS = 5000,
    ADC_STEPS = 1024,
    PERCENT_PER_POINT = 10,
    CHARGING_OFFSET_MILLIVOLTS = 50,
    SETTLE_NEAR_TOP_MILLIVOLTS = CHARGE_FULL_MIN_MILLIVOLTS - CHARGING_OFFSET_MILLIVOLTS
};

static const uint16_t CURVE_MILLIVOLTS[] = {
    3450, 3580, 3660, 3710, 3750, 3800, 3850, 3920, 4000, 4100, BOARD_BATTERY_TOP_MV};

uint32_t battery_millivolts(uint16_t raw)
{
    return (uint32_t)raw * FULL_SCALE_MILLIVOLTS / ADC_STEPS;
}

bool battery_boot_cutoff(uint32_t millivolts, bool usb_power)
{
    return !usb_power && millivolts < BATTERY_BOOT_CUTOFF_MILLIVOLTS;
}

CORE_COLD uint8_t battery_percent_for(uint32_t millivolts)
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

__attribute__((noinline)) CORE_COLD void battery_gauge_restart(BatteryGauge *gauge)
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

CORE_COLD uint8_t battery_gauge_percent(const BatteryGauge *gauge, bool charging)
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

CORE_COLD uint8_t battery_display_update(BatteryDisplay *display, uint8_t percent, bool usb_power)
{
    if (!display->shown_known) {
        display->shown_known = true;
        display->shown = percent;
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

void charge_tracker_init(ChargeTracker *tracker)
{
    *tracker = (ChargeTracker){.usb_power = false};
}

CORE_COLD static void follow_charge_pin(ChargeTracker *tracker, ChargeReading reading)
{
    bool active = !reading.status_high;
    if (tracker->pin_low != active) {
        tracker->pin_low = active;
        tracker->pin_since_ms = reading.now_ms;
    }
    if (tracker->pin_low) {
        tracker->pin_low_seen = true;
        tracker->idle = false;
        if (deadline_elapsed(reading.now_ms, tracker->pin_since_ms, CHARGE_ACTIVE_HOLD_MS)) {
            tracker->active_confirmed = true;
        }
    } else if (deadline_elapsed(reading.now_ms, tracker->pin_since_ms, CHARGE_ACTIVE_HOLD_MS)) {
        tracker->idle = true;
    }
}

CORE_COLD static bool charge_near_full(const ChargeTracker *tracker, ChargeReading reading)
{
    uint32_t cell = tracker->cell_millivolts;
    if (tracker->active_confirmed) {
        return cell >= CHARGE_FULL_CELL_MILLIVOLTS && reading.millivolts >= BOARD_BATTERY_DONE_MV;
    }
    return reading.status_high && reading.millivolts >= BOARD_BATTERY_DONE_MV &&
           ((cell == 0 && !tracker->pin_low_seen) || cell >= CHARGE_FULL_CELL_MILLIVOLTS) &&
           deadline_elapsed(reading.now_ms, tracker->usb_since_ms, BOARD_BATTERY_IDLE_FULL_MS);
}

CORE_COLD bool charge_tracker_cable(ChargeTracker *tracker, bool cable, uint32_t now_ms)
{
    bool expired = tracker->cable_missing &&
                   deadline_elapsed(now_ms, tracker->checked_ms, CHARGE_CABLE_HOLD_MS);
    if (expired) {
        charge_tracker_init(tracker);
    }
    bool attached = cable && !tracker->usb_power;
    if (attached) {
        tracker->usb_power = true;
        tracker->usb_since_ms = now_ms;
        tracker->pin_since_ms = now_ms;
    }
    if (!tracker->cable_missing || cable) {
        tracker->checked_ms = now_ms;
    }
    tracker->cable_missing = !cable && tracker->usb_power;
    if (tracker->cable_missing) {
        tracker->pin_low = false;
        tracker->changing = false;
        tracker->pin_since_ms = now_ms;
    }
    return expired || attached;
}

CORE_COLD static void follow_full(ChargeTracker *tracker, ChargeReading reading, bool high_rail)
{
    bool at_top = tracker->full ? reading.millivolts >= CHARGE_FULL_CELL_MILLIVOLTS
                                : charge_near_full(tracker, reading);
    bool candidate = (reading.status_high || high_rail) && at_top &&
                     deadline_elapsed(reading.now_ms, tracker->usb_since_ms, CHARGE_SETTLE_MS);
    if (candidate == tracker->full) {
        tracker->changing = false;
        return;
    }
    if (!tracker->changing) {
        tracker->changing = true;
        tracker->change_since_ms = reading.now_ms;
    }
    if (deadline_elapsed(reading.now_ms, tracker->change_since_ms, CHARGE_FULL_HOLD_MS)) {
        tracker->changing = false;
        tracker->full = candidate;
        tracker->full_since_ms = tracker->change_since_ms;
    }
}

CORE_COLD ChargeState charge_tracker_pin(ChargeTracker *tracker, ChargeReading reading)
{
    if (!tracker->usb_power) {
        return CHARGE_ON_BATTERY;
    }
    if (reading.usb_power) {
        bool high_rail = reading.millivolts >= CHARGE_FULL_RAIL_MILLIVOLTS;
        follow_charge_pin(tracker, reading);
        if (!high_rail && !tracker->full) {
            tracker->cell_millivolts = reading.millivolts;
        }
        follow_full(tracker, reading, high_rail);
    }
    if (tracker->full) {
        return CHARGE_FULL;
    }
    return tracker->idle ? CHARGE_IDLE : CHARGE_CHARGING;
}

CORE_COLD static bool should_settle_down(const BatteryDisplay *display,
                                         const ChargeTracker *tracker, uint32_t percent, bool idle,
                                         bool finished)
{
    if (percent >= display->shown) {
        return false;
    }
    // Finish a correction begun at attach, but respond promptly to a new large sag.
    if (display->settling && percent + BATTERY_DISPLAY_REVERSE_STEP > display->settle_target) {
        return true;
    }
    bool near_top =
        tracker->cell_millivolts >= SETTLE_NEAR_TOP_MILLIVOLTS ||
        !deadline_elapsed(tracker->checked_ms, tracker->usb_since_ms, CHARGE_ATTACH_SETTLE_MS);
    if (!near_top && (!idle || display->shown >= percent + BATTERY_DISPLAY_REVERSE_STEP)) {
        return false;
    }
    uint32_t reverse = idle ? BATTERY_DISPLAY_LOAD_STEP : BATTERY_DISPLAY_REVERSE_STEP;
    return finished || display->settling || display->shown >= percent + reverse;
}

CORE_COLD uint8_t battery_shown_percent(BatteryDisplay *display, const BatteryGauge *gauge,
                                        const ChargeTracker *tracker, ChargeState state)
{
    bool full = state == CHARGE_FULL;
    bool charging = state != CHARGE_ON_BATTERY;
    bool on_usb = charging || tracker->usb_power;
    bool idle = state == CHARGE_IDLE || !charging;
    uint32_t now_ms = tracker->checked_ms;
    if (display->shown_known && !full &&
        (tracker->cable_missing || gauge->count < BATTERY_RECENT_READINGS)) {
        return display->shown;
    }
    uint32_t offset =
        !charging ? 0
        : tracker->pin_low_seen && (state == CHARGE_CHARGING || (full && tracker->active_confirmed))
            ? CHARGING_OFFSET_MILLIVOLTS
            : BOARD_BATTERY_SLOW_OFFSET_MV;
    uint32_t millivolts = battery_gauge_millivolts(gauge);
    uint32_t percent = battery_percent_for(millivolts > offset ? millivolts - offset : 0);
    if (charging && percent > BATTERY_CHARGING_MAX_PERCENT) {
        percent = BATTERY_CHARGING_MAX_PERCENT;
    }
    if (!full) {
        if (on_usb) {
            bool finished = charging && display->shown == BATTERY_FULL_PERCENT;
            if (finished) {
                display->shown = BATTERY_CHARGING_MAX_PERCENT;
            }
            if (should_settle_down(display, tracker, percent, idle, finished)) {
                if (!display->settling) {
                    display->settling = true;
                    display->settle_target = (uint8_t)percent;
                    display->settled_ms = now_ms;
                } else if (deadline_elapsed(now_ms, display->settled_ms, CHARGE_SETTLE_STEP_MS)) {
                    display->settled_ms = now_ms;
                    display->shown--;
                }
                return display->shown;
            }
        }
        display->settling = false;
        return battery_display_update(display, (uint8_t)percent, on_usb);
    }
    percent += 1 + (now_ms - tracker->full_since_ms) / BATTERY_FULL_STEP_MS;
    percent = percent < BATTERY_FULL_PERCENT ? percent : BATTERY_FULL_PERCENT;
    if (!display->shown_known || percent > display->shown) {
        display->shown_known = true;
        display->shown = (uint8_t)percent;
        display->settling = false;
    }
    return display->shown;
}

CORE_COLD uint16_t battery_care_clamp_target(int32_t millivolts)
{
    if (millivolts < BATTERY_CARE_USB_MIN_MV) {
        return BATTERY_CARE_USB_MIN_MV;
    }
    return millivolts > BATTERY_CARE_USB_MAX_MV ? BATTERY_CARE_USB_MAX_MV : (uint16_t)millivolts;
}

CORE_COLD static BatteryCareSupply care_80_supply(BatteryCareSupply current, uint16_t mv)
{
    uint16_t stop =
        current == BATTERY_CARE_SLOW ? BATTERY_CARE_80_SLOW_HIGH_MV : BATTERY_CARE_80_HIGH_MV;
    if (mv >= stop) {
        return BATTERY_CARE_OFF;
    }
    if (current == BATTERY_CARE_FULL) {
        return BATTERY_CARE_FULL;
    }
    return mv < BATTERY_CARE_80_LOW_MV ? BATTERY_CARE_SLOW : current;
}

CORE_COLD BatteryCareSupply battery_care_supply(BatteryCareSupply current,
                                                BatteryCareReading reading)
{
    if (!reading.usb_power) {
        return BATTERY_CARE_OFF;
    }
    uint8_t mode = reading.mode;
    if (mode < 2) {
        return BATTERY_CARE_FULL;
    }
    bool care80 = mode == 3;
    uint16_t rescue = care80 ? BATTERY_CARE_80_RESCUE_MV : BATTERY_CARE_USB_RESCUE_MV;
    uint16_t mv = reading.millivolts;
    if (!reading.known) {
        if (!reading.held) {
            return BATTERY_CARE_FULL;
        }
        return mv != 0 && mv < rescue ? BATTERY_CARE_FULL : current;
    }
    if (mv < rescue) {
        return BATTERY_CARE_FULL;
    }
    if (care80) {
        return care_80_supply(current, mv);
    }
    if (current == BATTERY_CARE_FULL) {
        return mv >= BATTERY_CARE_USB_RESCUE_EXIT_MV ? BATTERY_CARE_OFF : BATTERY_CARE_FULL;
    }
    if (reading.target_mv == 0 || mv >= reading.target_mv + BATTERY_CARE_HOLD_HALF_BAND_MV) {
        return BATTERY_CARE_OFF;
    }
    return mv < reading.target_mv - BATTERY_CARE_HOLD_HALF_BAND_MV ? BATTERY_CARE_SLOW : current;
}
