#include "device/battery_gauge.h"

#include <stddef.h>

#include "core/deadline.h"
#include "core/seam.h"

enum {
    FULL_SCALE_MILLIVOLTS = 5000,
    ADC_STEPS = 1024,
    PERCENT_PER_POINT = 10,
    CURVE_FULL_MILLIVOLTS = 4200,
    CHARGING_OFFSET_MILLIVOLTS = 50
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
    if (reading.status_high) {
        tracker->pin_low = false;
    } else if (!tracker->pin_low) {
        tracker->pin_low = true;
        tracker->pin_low_seen = true;
        tracker->low_since_ms = reading.now_ms;
        tracker->plateau_since_ms = reading.now_ms;
    } else if (deadline_elapsed(reading.now_ms, tracker->low_since_ms, CHARGE_ACTIVE_HOLD_MS)) {
        tracker->active_confirmed = true;
        if (deadline_elapsed(reading.now_ms, tracker->low_since_ms, CHARGE_PLATEAU_MS)) {
            tracker->sustained_charge = true;
        }
    }
}

CORE_COLD static void follow_plateau(ChargeTracker *tracker, ChargeReading reading, bool high_rail)
{
    uint32_t millivolts = reading.millivolts;
    uint32_t drift = millivolts - tracker->plateau_millivolts + CHARGE_PLATEAU_BAND_MILLIVOLTS;
    if (high_rail) {
        return;
    }
    if (drift > 2 * CHARGE_PLATEAU_BAND_MILLIVOLTS || millivolts < CHARGE_FULL_MIN_MILLIVOLTS) {
        tracker->plateau_millivolts = millivolts;
        tracker->plateau_since_ms = reading.now_ms;
        if (millivolts < CHARGE_FULL_MIN_MILLIVOLTS - CHARGING_OFFSET_MILLIVOLTS) {
            tracker->topping_since_ms = 0;
        }
    } else if (tracker->sustained_charge && tracker->pin_low && tracker->topping_since_ms == 0 &&
               deadline_elapsed(reading.now_ms, tracker->plateau_since_ms, CHARGE_PLATEAU_MS)) {
        tracker->topping_since_ms = (reading.now_ms - 1u) | 1u;
    }
}

CORE_COLD static bool charge_near_full(const ChargeTracker *tracker, ChargeReading reading)
{
    uint32_t cell = tracker->plateau_millivolts;
    if (tracker->active_confirmed) {
        bool at_top = reading.millivolts >= CURVE_FULL_MILLIVOLTS || tracker->sustained_charge;
        return (at_top && cell >= CHARGE_FULL_CELL_MILLIVOLTS) || tracker->topping_since_ms != 0;
    }
    return reading.status_high && reading.millivolts >= CURVE_FULL_MILLIVOLTS &&
           ((cell == 0 && !tracker->pin_low_seen) || cell >= CHARGE_FULL_CELL_MILLIVOLTS) &&
           deadline_elapsed(reading.now_ms, tracker->usb_since_ms, CHARGE_IDLE_MS);
}

CORE_COLD void charge_tracker_cable(ChargeTracker *tracker, bool cable, uint32_t now_ms)
{
    if (cable) {
        if (!tracker->usb_power) {
            tracker->usb_power = true;
            tracker->usb_since_ms = now_ms;
        }
        tracker->checked_ms = now_ms;
    } else if (tracker->usb_power) {
        tracker->pin_low = false;
        tracker->high_seen = false;
        if (deadline_elapsed(now_ms, tracker->checked_ms, CHARGE_CABLE_HOLD_MS)) {
            charge_tracker_init(tracker);
        }
    }
}

CORE_COLD ChargeState charge_tracker_update(ChargeTracker *tracker, ChargeReading reading)
{
    charge_tracker_cable(tracker, reading.usb_power, reading.now_ms);
    if (!tracker->usb_power) {
        return CHARGE_ON_BATTERY;
    }
    if (tracker->full) {
        return CHARGE_FULL;
    }
    if (!reading.usb_power) {
        return CHARGE_CHARGING;
    }
    follow_charge_pin(tracker, reading);
    bool high_rail = reading.millivolts >= CHARGE_FULL_RAIL_MILLIVOLTS;
    follow_plateau(tracker, reading, high_rail);
    bool settled = deadline_elapsed(reading.now_ms, tracker->usb_since_ms, CHARGE_SETTLE_MS);
    bool looks_full =
        settled && charge_near_full(tracker, reading) && (reading.status_high || high_rail);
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

CORE_COLD uint8_t battery_shown_percent(BatteryDisplay *display, const BatteryGauge *gauge,
                                        const ChargeTracker *tracker, ChargeState state)
{
    bool full = state == CHARGE_FULL;
    bool charging = state == CHARGE_CHARGING;
    uint32_t now_ms = tracker->checked_ms;
    uint32_t percent = battery_gauge_percent(gauge, full || (charging && tracker->pin_low_seen));
    if ((full || charging) && tracker->topping_since_ms != 0) {
        percent += (now_ms - tracker->topping_since_ms) / CHARGE_TOPPING_STEP_MS;
    }
    if (!full) {
        percent = percent < BATTERY_CHARGING_MAX_PERCENT || !charging
                      ? percent
                      : BATTERY_CHARGING_MAX_PERCENT;
        return battery_display_update(display, (uint8_t)percent, charging);
    }
    percent += 1 + (now_ms - tracker->high_since_ms) / BATTERY_FULL_STEP_MS;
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
