#include "sim_power.h"

#include "device/battery_gauge.h"
#include "hal/power.h"

typedef struct SimPower {
    HalBattery battery;
    bool off_requested;
    bool usb_host;
    uint8_t care;
    uint8_t care_saved;
} SimPower;

enum {
    EMPTY_MILLIVOLTS = 3450,
    MILLIVOLTS_PER_PERCENT_TENFOLD = 75
};

static SimPower power;

void sim_power_configure(uint8_t battery_percent, bool charging)
{
    uint32_t millivolts = EMPTY_MILLIVOLTS + battery_percent * MILLIVOLTS_PER_PERCENT_TENFOLD / 10;
    power = (SimPower){
        .battery = {.known = true,
                    .percent = battery_percent,
                    .charging = charging,
                    .usb_power = charging,
                    .millivolts = (uint16_t)millivolts},
        .off_requested = false,
    };
}

bool sim_power_off_requested(void)
{
    return power.off_requested;
}

HalBattery hal_power_battery(void)
{
    return power.battery;
}

void hal_power_off(bool battery_empty)
{
    (void)battery_empty;
    power.off_requested = true;
}

HalPowerHold hal_power_boot_hold(void)
{
    return (HalPowerHold){.function = 0, .output = true, .high = true};
}

bool hal_power_take_usb_start(void)
{
    return false;
}

bool hal_power_cable(void)
{
    return power.battery.usb_power || power.usb_host;
}

bool hal_power_usb_host(void)
{
    return power.usb_host;
}

void sim_power_note_usb_host(void)
{
    power.usb_host = true;
}

uint8_t hal_power_battery_care(void)
{
    return power.care;
}

void hal_power_set_battery_care(uint8_t mode)
{
    if (mode != power.care_saved) {
        power.care_saved = mode;
        hal_power_use_battery_care(mode);
    }
}

void hal_power_use_battery_care(uint8_t mode)
{
    power.care = mode;
    HalBattery *battery = &power.battery;
    BatteryCareSupply supply = battery_care_supply(
        BATTERY_CARE_FULL,
        (BatteryCareReading){.mode = mode,
                             .usb_power = battery->usb_power,
                             .known = battery->known,
                             .millivolts = battery->millivolts,
                             .target_mv = battery_care_clamp_target(battery->millivolts)});
    bool charging = supply == BATTERY_CARE_FULL;
    battery->charging = charging;
    battery->charge_disabled = battery->usb_power && !charging;
}
