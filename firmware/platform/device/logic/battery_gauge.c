#include "device/battery_gauge.h"

#include <stddef.h>

#include "core/deadline.h"
#include "core/seam.h"

enum {
    FULL_SCALE_MILLIVOLTS = 5000,
    ADC_STEPS = 1024,
    PERCENT_PER_POINT = 10,
    CURVE_FULL_MILLIVOLTS = 4200,
    CHARGING_OFFSET_MILLIVOLTS = 50,
    TOPPING_RESET_MILLIVOLTS = CHARGE_FULL_MIN_MILLIVOLTS - CHARGING_OFFSET_MILLIVOLTS,
    TOPPING_MAX_MS = BATTERY_FULL_PERCENT * CHARGE_TOPPING_STEP_MS,
    TOPPING_MAX_GAP_MS = 1000
};

static const uint16_t CURVE_MILLIVOLTS[] = {
    3450, 3580, 3660, 3710, 3750, 3800, 3850, 3920, 4000, 4100, CURVE_FULL_MILLIVOLTS};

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
        tracker->plateau_since_ms = reading.now_ms;
    }
    if (tracker->pin_low) {
        tracker->pin_low_seen = true;
        if (deadline_elapsed(reading.now_ms, tracker->pin_since_ms, CHARGE_ACTIVE_HOLD_MS)) {
            tracker->active_confirmed = true;
        }
    }
}

CORE_COLD static void clear_topping(ChargeTracker *tracker)
{
    tracker->topping = false;
    tracker->topping_ms = 0;
    tracker->topped = false;
}

CORE_COLD static void follow_topping(ChargeTracker *tracker, ChargeReading reading)
{
    if (!tracker->pin_low) {
        if (reading.millivolts < CHARGE_FULL_CELL_MILLIVOLTS &&
            deadline_elapsed(reading.now_ms, tracker->pin_since_ms, CHARGE_ACTIVE_HOLD_MS)) {
            clear_topping(tracker);
        } else if (deadline_elapsed(reading.now_ms, tracker->pin_since_ms, CHARGE_PLATEAU_MS)) {
            tracker->topping = false;
            tracker->topped = false;
        }
        return;
    }
    if (reading.millivolts < CHARGE_FULL_MIN_MILLIVOLTS) {
        return;
    }
    if (!tracker->topping) {
        tracker->topping =
            deadline_elapsed(reading.now_ms, tracker->plateau_since_ms, CHARGE_PLATEAU_MS);
        return;
    }
    uint32_t elapsed = reading.now_ms - tracker->sampled_ms;
    if (reading.now_ms != tracker->pin_since_ms && elapsed <= TOPPING_MAX_GAP_MS &&
        tracker->topping_ms < TOPPING_MAX_MS) {
        tracker->topping_ms += elapsed;
    }
    uint32_t base = battery_percent_for(reading.millivolts - CHARGING_OFFSET_MILLIVOLTS);
    tracker->topped = base + tracker->topping_ms / CHARGE_TOPPING_STEP_MS >=
                      BATTERY_CHARGING_MAX_PERCENT - BATTERY_DISPLAY_RISE_LAG;
}

CORE_COLD static void follow_plateau(ChargeTracker *tracker, ChargeReading reading)
{
    uint32_t millivolts = reading.millivolts;
    uint32_t drift = millivolts - tracker->plateau_millivolts + CHARGE_PLATEAU_BAND_MILLIVOLTS;
    if (drift > 2 * CHARGE_PLATEAU_BAND_MILLIVOLTS || millivolts < CHARGE_FULL_MIN_MILLIVOLTS) {
        tracker->plateau_millivolts = millivolts;
        tracker->plateau_since_ms = reading.now_ms;
        if (millivolts < TOPPING_RESET_MILLIVOLTS) {
            clear_topping(tracker);
        }
    }
    follow_topping(tracker, reading);
}

CORE_COLD static bool charge_near_full(const ChargeTracker *tracker, ChargeReading reading)
{
    uint32_t cell = tracker->plateau_millivolts;
    if (tracker->active_confirmed) {
        return cell >= CHARGE_FULL_CELL_MILLIVOLTS &&
               (reading.millivolts >= CURVE_FULL_MILLIVOLTS ||
                (tracker->topped && reading.millivolts >= CHARGE_FULL_CELL_MILLIVOLTS));
    }
    return reading.status_high && reading.millivolts >= CURVE_FULL_MILLIVOLTS &&
           ((cell == 0 && !tracker->pin_low_seen) || cell >= CHARGE_FULL_CELL_MILLIVOLTS) &&
           deadline_elapsed(reading.now_ms, tracker->usb_since_ms, CHARGE_IDLE_MS);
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
    uint32_t hold = candidate && reading.millivolts < CURVE_FULL_MILLIVOLTS ? CHARGE_PLATEAU_HOLD_MS
                                                                            : CHARGE_FULL_HOLD_MS;
    if (deadline_elapsed(reading.now_ms, tracker->change_since_ms, hold)) {
        tracker->changing = false;
        tracker->full = candidate;
        tracker->full_since_ms = tracker->change_since_ms;
        if (!candidate) {
            clear_topping(tracker);
        }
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
            follow_plateau(tracker, reading);
        }
        tracker->sampled_ms = reading.now_ms;
        follow_full(tracker, reading, high_rail);
    }
    if (tracker->full) {
        return CHARGE_FULL;
    }
    bool idle = reading.usb_power && reading.status_high &&
                deadline_elapsed(reading.now_ms, tracker->pin_since_ms, CHARGE_ACTIVE_HOLD_MS);
    return idle ? CHARGE_IDLE : CHARGE_CHARGING;
}

CORE_COLD uint8_t battery_shown_percent(BatteryDisplay *display, const BatteryGauge *gauge,
                                        const ChargeTracker *tracker, ChargeState state)
{
    bool full = state == CHARGE_FULL;
    bool on_usb = state != CHARGE_ON_BATTERY;
    uint32_t now_ms = tracker->checked_ms;
    uint32_t percent =
        battery_gauge_percent(gauge, full || (state == CHARGE_CHARGING && tracker->pin_low_seen));
    if (on_usb && state != CHARGE_IDLE) {
        percent += tracker->topping_ms / CHARGE_TOPPING_STEP_MS;
    }
    if (!full) {
        if (on_usb) {
            bool finished = display->shown == BATTERY_FULL_PERCENT;
            if (finished) {
                display->shown = BATTERY_CHARGING_MAX_PERCENT;
            }
            if (tracker->plateau_millivolts >= TOPPING_RESET_MILLIVOLTS &&
                percent < display->shown &&
                (finished || display->settling ||
                 display->shown >= percent + BATTERY_DISPLAY_REVERSE_STEP)) {
                if (!display->settling) {
                    display->settling = true;
                    display->settled_ms = now_ms;
                } else if (deadline_elapsed(now_ms, display->settled_ms, CHARGE_TOPPING_STEP_MS)) {
                    display->settled_ms = now_ms;
                    display->shown--;
                }
                return display->shown;
            }
            if (state == CHARGE_IDLE && display->shown_known && percent > display->shown) {
                percent = display->shown;
            }
            if (percent > BATTERY_CHARGING_MAX_PERCENT) {
                percent = BATTERY_CHARGING_MAX_PERCENT;
            }
        }
        display->settling = false;
        return battery_display_update(display, (uint8_t)percent, on_usb);
    }
    percent += 1 + (now_ms - tracker->full_since_ms) / BATTERY_FULL_STEP_MS;
    percent = percent < BATTERY_FULL_PERCENT ? percent : BATTERY_FULL_PERCENT;
    if (!display->shown_known || percent > display->shown) {
        *display = (BatteryDisplay){.shown_known = true, .shown = (uint8_t)percent};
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

CORE_COLD BatteryCareSupply battery_care_supply(BatteryCareSupply current,
                                                BatteryCareReading reading)
{
    if (!reading.usb_power) {
        return BATTERY_CARE_OFF;
    }
    uint8_t mode = reading.mode;
    if ((mode != 2 && mode != 3) || !reading.known) {
        return BATTERY_CARE_FULL;
    }
    bool care80 = mode == 3;
    uint16_t target = care80 ? 4000 : reading.target_mv;
    uint16_t half = care80 ? 50 : BATTERY_CARE_HOLD_HALF_BAND_MV;
    uint16_t mv = reading.millivolts;
    if (mv < (care80 ? BATTERY_CARE_80_RESCUE_MV : BATTERY_CARE_USB_RESCUE_MV)) {
        return BATTERY_CARE_FULL;
    }
    if (mv >= target + half) {
        return BATTERY_CARE_OFF;
    }
    if (current == BATTERY_CARE_FULL) {
        return !care80 && mv >= BATTERY_CARE_USB_MIN_MV ? BATTERY_CARE_OFF : BATTERY_CARE_FULL;
    }
    return mv < target - half ? BATTERY_CARE_SLOW : current;
}
