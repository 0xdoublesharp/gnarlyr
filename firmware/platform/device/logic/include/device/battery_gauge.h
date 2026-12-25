#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "hal/board_caps.h"

enum {
    BATTERY_GAUGE_READINGS = 64,
    BATTERY_DISPLAY_STEP = 2,
    BATTERY_DISPLAY_RISE_LAG = 1,
    BATTERY_DISPLAY_REVERSE_STEP = 10,
    BATTERY_DISPLAY_LOAD_STEP = 3,
    BATTERY_BOOT_CUTOFF_MILLIVOLTS = 3400,
    BATTERY_CHARGING_MAX_PERCENT = 99,
    BATTERY_FULL_PERCENT = 100,
    BATTERY_RECENT_READINGS = 8,
    BATTERY_SLOW_OFFSET_MILLIVOLTS = BOARD_BATTERY_SLOW_OFFSET_MV,
    CHARGE_SETTLE_MS = 5000,
    CHARGE_CABLE_HOLD_MS = 2000,
    CHARGE_ACTIVE_HOLD_MS = 2000,
    CHARGE_FULL_HOLD_MS = 2000,
    CHARGE_FULL_MIN_MILLIVOLTS = 4050,
    CHARGE_FULL_RAIL_MILLIVOLTS = 4300,
    CHARGE_FULL_CELL_MILLIVOLTS = 4100,
    CHARGE_IDLE_MS = BOARD_BATTERY_IDLE_FULL_MS,
    CHARGE_ATTACH_SETTLE_MS = 60000,
    CHARGE_SETTLE_STEP_MS = 80000,
    BATTERY_FULL_STEP_MS = 3000
};

typedef struct BatteryGauge {
    uint32_t millivolts[BATTERY_GAUGE_READINGS];
    uint32_t count;
    uint32_t next;
} BatteryGauge;

uint32_t battery_millivolts(uint16_t raw);
uint8_t battery_percent_for(uint32_t millivolts);
bool battery_boot_cutoff(uint32_t millivolts, bool usb_power);
void battery_gauge_init(BatteryGauge *gauge);
void battery_gauge_add(BatteryGauge *gauge, uint16_t raw);
void battery_gauge_restart(BatteryGauge *gauge);
bool battery_gauge_known(const BatteryGauge *gauge);
uint32_t battery_gauge_millivolts(const BatteryGauge *gauge);
uint32_t battery_gauge_recent_millivolts(const BatteryGauge *gauge);
uint8_t battery_gauge_percent(const BatteryGauge *gauge, bool charging);

typedef struct BatteryDisplay {
    bool shown_known;
    uint8_t shown;
    bool settling;
    uint8_t settle_target;
    uint32_t settled_ms;
} BatteryDisplay;

void battery_display_init(BatteryDisplay *display);
uint8_t battery_display_update(BatteryDisplay *display, uint8_t percent, bool usb_power);

typedef enum ChargeState {
    CHARGE_ON_BATTERY,
    CHARGE_CHARGING,
    CHARGE_IDLE,
    CHARGE_FULL
} ChargeState;

typedef struct ChargeReading {
    bool usb_power;
    bool status_high;
    uint32_t millivolts;
    uint32_t now_ms;
} ChargeReading;

typedef struct ChargeTracker {
    bool usb_power;
    bool changing;
    bool full;
    uint32_t usb_since_ms;
    uint32_t change_since_ms;
    uint32_t full_since_ms;
    uint32_t cell_millivolts;
    uint32_t checked_ms;
    uint32_t pin_since_ms;
    bool pin_low_seen;
    bool pin_low;
    bool active_confirmed;
    bool idle;
    bool cable_missing;
} ChargeTracker;

void charge_tracker_init(ChargeTracker *tracker);
bool charge_tracker_cable(ChargeTracker *tracker, bool cable, uint32_t now_ms);
ChargeState charge_tracker_pin(ChargeTracker *tracker, ChargeReading reading);

static inline ChargeState charge_tracker_update(ChargeTracker *tracker, ChargeReading reading)
{
    charge_tracker_cable(tracker, reading.usb_power, reading.now_ms);
    return charge_tracker_pin(tracker, reading);
}

uint8_t battery_shown_percent(BatteryDisplay *display, const BatteryGauge *gauge,
                              const ChargeTracker *tracker, ChargeState state);
static inline ChargeState battery_shown_state(ChargeState state, uint8_t percent, bool disabled)
{
    if (disabled) {
        return CHARGE_ON_BATTERY;
    }
    return state == CHARGE_FULL && percent < BATTERY_FULL_PERCENT ? CHARGE_IDLE : state;
}

enum {
    BATTERY_CARE_USB_RESCUE_MV = 3600,
    BATTERY_CARE_USB_MIN_MV = 3660,
    BATTERY_CARE_USB_RESCUE_EXIT_MV = 3760,
    BATTERY_CARE_USB_MAX_MV = 4120,
    BATTERY_CARE_HOLD_HALF_BAND_MV = 30,
    BATTERY_CARE_80_RESCUE_MV = 3850,
    BATTERY_CARE_80_LOW_MV = 3950,
    BATTERY_CARE_80_SLOW_HIGH_MV = 4020,
    BATTERY_CARE_80_HIGH_MV = 4050
};

typedef enum BatteryCareSupply {
    BATTERY_CARE_OFF = 0,
    BATTERY_CARE_SLOW = 2,
    BATTERY_CARE_FULL = 3
} BatteryCareSupply;

static inline bool battery_care_changes_lookup(uint8_t before, uint8_t after)
{
    return (before == BATTERY_CARE_FULL) != (after == BATTERY_CARE_FULL);
}

typedef struct BatteryCareReading {
    bool usb_power;
    bool known;
    bool held;
    uint16_t millivolts;
    uint16_t target_mv;
    uint8_t mode;
} BatteryCareReading;

uint16_t battery_care_clamp_target(int32_t millivolts);
BatteryCareSupply battery_care_supply(BatteryCareSupply current, BatteryCareReading reading);
