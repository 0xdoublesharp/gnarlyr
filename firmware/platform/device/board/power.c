#include "hal/power.h"
#include "board.h"
#include "core/deadline.h"
#include "core/seam.h"
#include "debug_probe.h"
#include "gpio.h"
#include "hal/clock.h"
#include "registers.h"
#include "trial.h"
#include "usb.h"

#define GRF_PORT2_LOW_PULL (GRF_BASE + 0x50u)
#define POWER_KEY_PULL_OFF 0x00200000u

enum {
    DAC_DISCHARGE_MS = 1000,
    SD_NAND_RELEASE_SETTLE_US = 5000,
    USB_SOURCE_BATTERY = 1,
    USB_SOURCE_CABLE = 2
};

static const GpioPin POWER_KEY = {2, 5};
static const GpioPin POWER_HOLD = {2, 6};
static const GpioPin CHARGE_STATUS = {2, 3};

static bool charge_status_ready;
static HalPowerHold boot_hold;
static bool usb_start;

CORE_COLD void board_power_hold(void)
{
    boot_hold = (HalPowerHold){.function = (uint8_t)gpio_function(POWER_HOLD),
                               .output = gpio_is_output(POWER_HOLD),
                               .high = gpio_output_level(POWER_HOLD)};
    gpio_configure(POWER_HOLD, 1);
    gpio_configure(POWER_KEY, -1);
    gpio_configure(CHARGE_STATUS, -1);
    charge_status_ready = true;
    register_write(GRF_PORT2_LOW_PULL, POWER_KEY_PULL_OFF);
    boot_hold.usb_power = usb_vbus_present();
    boot_hold.key_down = gpio_read(POWER_KEY);
    bool held_by_key = boot_hold.output && boot_hold.high;
    usb_start = boot_hold.usb_power && !boot_hold.key_down && !held_by_key;
}

typedef struct PowerSupply {
    bool known;
    uint8_t on;
    uint8_t care;
    uint8_t care_saved;
    bool care_cable;
    uint8_t care_supply;
    uint16_t care_target_mv;
    uint32_t care_seen_ms;
    ChargeTracker charge;
} PowerSupply;

static PowerSupply supply;
#if BOARD_POWER_HAS_DAC_CHARGE
bool board_dac_charge_paused;
#endif

__attribute__((noinline)) CORE_COLD static void usb_supply_pins_set(uint8_t flags)
{
    PinRef pins[BOARD_POWER_PAIR_PINS];
    uint32_t count = board_power_pair(pins);
    for (uint32_t index = 0; index < count; index++) {
        gpio_configure((GpioPin){pins[index].port, pins[index].pin}, (flags & (1u << index)) != 0);
    }
}

__attribute__((noinline)) CORE_COLD static void
usb_supply_follow(bool cable, const BatteryGauge *gauge, uint32_t now_ms)
{
    PowerSupply *state = &supply;
    bool expired =
        state->care_cable && deadline_elapsed(now_ms, state->care_seen_ms, CHARGE_CABLE_HOLD_MS);
    if (cable ? (!state->care_cable || (state->on == 0 && expired)) : expired) {
        state->care_cable = cable;
        state->care_supply = BATTERY_CARE_FULL;
        state->care_target_mv = 0;
        state->care = state->care_saved;
    }
    if (cable) {
        state->care_seen_ms = now_ms;
    } else if (state->care_cable && !expired && !board_debug_usb_supply_held_off()) {
        return;
    }
    bool known = gauge->count >= BATTERY_RECENT_READINGS;
    uint16_t recent_mv = (uint16_t)battery_gauge_recent_millivolts(gauge);
    if (cable && state->care == 2 && state->care_target_mv == 0 && known) {
        state->care_target_mv =
            battery_care_clamp_target((int32_t)recent_mv - (state->on == 7 ? 50 : 0));
    }
    BatteryCareSupply next =
        battery_care_supply((BatteryCareSupply)state->care_supply,
                            (BatteryCareReading){.usb_power = cable,
                                                 .known = known,
                                                 .millivolts = recent_mv,
                                                 .target_mv = state->care_target_mv,
                                                 .mode = state->care});
    if (cable) {
        state->care_supply = (uint8_t)next;
    }
#if BOARD_POWER_HAS_DAC_CHARGE
    if (!cable || !known || recent_mv < BATTERY_CARE_USB_RESCUE_MV) {
        board_dac_charge_paused = false;
    } else if (board_dac_charge_paused) {
        next = BATTERY_CARE_OFF;
    }
#endif
    uint8_t flags = cable ? (uint8_t)(4u | (uint8_t)next) : 0u;
    if (state->known && state->on == flags) {
        return;
    }
    if ((state->on & flags & 4u) != 0 && ((state->on | flags) & 1u) != 0) {
        charge_tracker_init(&state->charge);
        state->charge.usb_power = true;
        state->charge.usb_since_ms = now_ms;
        state->charge.checked_ms = now_ms;
    }
    state->known = true;
    state->on = flags;
    usb_supply_pins_set(flags & 3u);
}

__attribute__((noinline)) CORE_COLD void board_power_usb_supply_follow(bool cable)
{
    BatteryGauge gauge = board_battery_gauge();
    usb_supply_follow(cable, &gauge, hal_clock_milliseconds());
}

void hal_power_set_battery_care(uint8_t mode)
{
    if (!BOARD_POWER_HAS_USB_SUPPLY_CONTROL) {
        return;
    }
    if (mode != supply.care_saved) {
        supply.care_saved = mode;
        hal_power_use_battery_care(mode);
    }
}

void hal_power_use_battery_care(uint8_t mode)
{
    if (BOARD_POWER_HAS_USB_SUPPLY_CONTROL && mode != supply.care) {
        supply.care = mode;
        supply.care_supply = BATTERY_CARE_FULL;
        supply.care_target_mv = 0;
    }
}

uint8_t hal_power_battery_care(void)
{
    return supply.care;
}

HalPowerHold hal_power_boot_hold(void)
{
    return boot_hold;
}

bool hal_power_cable(void)
{
    return usb_vbus_present();
}

bool hal_power_take_usb_start(void)
{
    bool started = usb_start;
    usb_start = false;
    return started;
}
BatteryDisplay board_power_display;
static uint8_t usb_last;

CORE_COLD HalBattery hal_power_battery(void)
{
    bool cable = usb_vbus_present() && !board_debug_usb_supply_held_off();
    BatteryGauge gauge = board_battery_gauge();
    uint32_t now_ms = hal_clock_milliseconds();
    usb_supply_follow(cable, &gauge, now_ms);
    bool status_high = gpio_read(CHARGE_STATUS);
    uint32_t recent = battery_gauge_recent_millivolts(&gauge);
    ChargeState state =
        charge_tracker_update(&supply.charge, (ChargeReading){.usb_power = cable,
                                                              .status_high = status_high,
                                                              .millivolts = recent,
                                                              .now_ms = now_ms});
    bool usb_power = state != CHARGE_ON_BATTERY;
    uint8_t source = usb_power ? USB_SOURCE_CABLE : USB_SOURCE_BATTERY;
    if (usb_last != 0 && usb_last != source) {
        board_battery_restart();
        battery_gauge_restart(&gauge);
    }
    usb_last = source;
    bool disabled = usb_power && supply.care_supply != BATTERY_CARE_FULL;
#if BOARD_POWER_HAS_DAC_CHARGE
    disabled = disabled || (usb_power && board_dac_charge_paused);
#endif
    bool charging = !disabled && state == CHARGE_CHARGING;
    if (!battery_gauge_known(&gauge)) {
        return (HalBattery){.known = false, .usb_power = usb_power, .charging = charging};
    }
    uint8_t percent = battery_shown_percent(&board_power_display, &gauge, &supply.charge,
                                            disabled ? CHARGE_ON_BATTERY : state);
    return (HalBattery){.known = true,
                        .percent = percent,
                        .charge_disabled = disabled,
                        .charging = battery_shown_charging(state, percent, disabled),
                        .usb_power = usb_power,
                        .millivolts = (uint16_t)recent};
}

CORE_COLD BoardChargePin board_power_charge_pin(void)
{
    return (BoardChargePin){.ready = charge_status_ready,
                            .high = charge_status_ready && gpio_read(CHARGE_STATUS)};
}

CORE_SEAM CORE_COLD void board_power_cut(void)
{
    board_backlight_off();
    board_bluetooth_off();
    if (BOARD_POWER_SD_NAND_SHUTDOWN) {
        GpioPin serial_out = {0, 14};
        PinRef reset_pin = board_dac_pin(DAC_PIN_RESET);
        GpioPin dac_reset = {reset_pin.port, reset_pin.pin};
        gpio_mux(serial_out, GPIO_FUNCTION_GPIO);
        gpio_output(serial_out, false);
        gpio_mux(dac_reset, GPIO_FUNCTION_GPIO);
        gpio_output(dac_reset, false);
        board_delay_us(SD_NAND_RELEASE_SETTLE_US);
    }
    __asm__ volatile("cpsid i" ::: "memory");
    board_start_record_power_off();
    usb_supply_pins_set(false);
    gpio_configure(POWER_HOLD, 0);
    for (;;) {
        board_watchdog_kick();
    }
}

__attribute__((noinline)) bool board_power_key_down(void)
{
    return gpio_read(POWER_KEY);
}

CORE_SEAM CORE_COLD void hal_power_off(bool battery_empty)
{
    board_stall_pause(true);
    board_audio_shut_down();
    board_debug_power_off();
    board_delay_ms(DAC_DISCHARGE_MS);
    while (board_power_key_down()) {
    }
    if (!battery_empty) {
        board_trial_end();
    }
    board_power_cut();
}
