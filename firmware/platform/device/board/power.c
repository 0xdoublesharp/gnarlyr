#include "hal/power.h"
#include "board.h"
#include "core/deadline.h"
#include "core/seam.h"
#include "dac.h"
#include "debug_probe.h"
#include "device/restart_press.h"
#include "gpio.h"
#include "hal/clock.h"
#include "registers.h"
#include "trial.h"
#include "usb.h"
#include <stddef.h>

#define GRF_PORT2_LOW_PULL (GRF_BASE + 0x50u)
#define POWER_KEY_PULL_OFF 0x00200000u

enum {
    POWER_POLL_MS = 250,
    DAC_DISCHARGE_MS = 1000,
    SD_NAND_RELEASE_SETTLE_US = 5000
};

static const GpioPin POWER_KEY = {2, 5};
static const GpioPin POWER_HOLD = {2, 6};
static const GpioPin CHARGE_STATUS = {2, 3};

static bool charge_status_ready;
static HalPowerHold boot_hold;
static bool startup_pending;

typedef struct PowerSupply {
    uint8_t on;
    uint8_t care;
    uint8_t care_saved;
    uint8_t care_supply;
    bool care_known;
    uint16_t care_target_mv;
    bool vbus;
    ChargeTracker charge;
} PowerSupply;

static PowerSupply supply;
static volatile bool power_due;
__attribute__((used)) HalBattery board_power_snapshot;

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
    startup_pending = !boot_hold.key_down;
    supply.on = UINT8_MAX;
    board_power_sample(boot_hold.usb_power);
}

__attribute__((noinline)) CORE_COLD static void usb_supply_pins_set(uint8_t flags)
{
    const PinRef *pins = board_power_pair();
    if (pins == NULL) {
        return;
    }
    for (uint32_t index = 0; index < BOARD_POWER_PAIR_PINS; index++) {
        gpio_configure((GpioPin){pins[index].port, pins[index].pin}, (flags & (1u << index)) != 0);
    }
}

__attribute__((noinline)) CORE_COLD static bool
usb_supply_follow(bool cable, bool known, uint16_t recent_mv, uint32_t now_ms)
{
    PowerSupply *state = &supply;
    if (!cable && state->charge.usb_power && !board_debug_usb_supply_held_off()) {
        return false;
    }
    if (cable && state->care == 2 && state->care_target_mv == 0 && known &&
        state->on == BATTERY_CARE_OFF) {
        state->care_target_mv = battery_care_clamp_target((int32_t)recent_mv);
    }
    BatteryCareSupply next =
        battery_care_supply((BatteryCareSupply)state->care_supply,
                            (BatteryCareReading){.usb_power = cable,
                                                 .known = known,
                                                 .held = state->care_known,
                                                 .millivolts = recent_mv,
                                                 .target_mv = state->care_target_mv,
                                                 .mode = state->care});
    if (cable) {
        state->care_supply = (uint8_t)next;
        if (known) {
            state->care_known = true;
        }
    }
    uint8_t flags = (uint8_t)next;
    if (state->on == flags) {
        return false;
    }
    bool restart = cable && battery_care_changes_lookup(state->on, flags);
    if (restart) {
        charge_tracker_init(&state->charge);
        charge_tracker_cable(&state->charge, true, now_ms);
    }
    restart |= cable && state->care == 2 && state->care_target_mv == 0 &&
               flags == BATTERY_CARE_OFF && state->on != BATTERY_CARE_OFF;
    state->on = flags;
    usb_supply_pins_set(flags);
    return restart;
}

void board_power_tick(uint32_t now_ms)
{
    static uint32_t last_ms;
    if (deadline_elapsed(now_ms, last_ms, POWER_POLL_MS)) {
        last_ms = now_ms;
        power_due = true;
    }
}

void board_power_poll(void)
{
    bool vbus = usb_vbus_present();
    if (power_due || vbus != supply.vbus) {
        power_due = false;
        board_power_sample(vbus);
    }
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
    if ((BOARD_POWER_HAS_USB_SUPPLY_CONTROL || BOARD_POWER_HAS_DAC_CHARGE) && mode != supply.care) {
        supply.care = mode;
        supply.care_supply = mode == HAL_POWER_CARE_OFF ? BATTERY_CARE_OFF : BATTERY_CARE_FULL;
        supply.care_known = false;
        supply.care_target_mv = 0;
        power_due = true;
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
    board_power_sample(usb_vbus_present());
    bool pending = startup_pending;
    startup_pending = false;
    return pending && (!(boot_hold.output && boot_hold.high) || board_start_after_charge()) &&
           supply.charge.usb_power;
}
BatteryDisplay board_power_display;

CORE_COLD void board_power_sample(bool vbus)
{
    bool cable = vbus && !board_debug_usb_supply_held_off();
    BatteryGauge gauge = board_battery_gauge();
    uint32_t now_ms = hal_clock_milliseconds();
    supply.vbus = vbus;
    bool changed = charge_tracker_cable(&supply.charge, cable, now_ms);
    uint16_t recent = (uint16_t)battery_gauge_recent_millivolts(&gauge);
    bool gauge_ready = gauge.count >= BATTERY_RECENT_READINGS;
    if (changed) {
        supply.care = supply.care_saved;
        supply.care_known = false;
        supply.care_target_mv = 0;
        supply.care_supply =
            cable && supply.care == 2 && gauge_ready && recent >= BATTERY_CARE_USB_MIN_MV
                ? BATTERY_CARE_OFF
                : BATTERY_CARE_FULL;
    }
    bool restarted = usb_supply_follow(cable, gauge_ready, recent, now_ms);
    bool status_high = gpio_read(CHARGE_STATUS);
    ChargeState state =
        charge_tracker_pin(&supply.charge, (ChargeReading){.usb_power = cable,
                                                           .status_high = status_high,
                                                           .millivolts = recent,
                                                           .now_ms = now_ms});
    bool usb_power = state != CHARGE_ON_BATTERY;
    bool known = battery_gauge_known(&gauge);
    if ((changed || restarted) && known) {
        board_battery_restart();
        battery_gauge_restart(&gauge);
    }
    bool disabled = usb_power && supply.care_supply != BATTERY_CARE_FULL;
    uint8_t percent = known ? battery_shown_percent(&board_power_display, &gauge, &supply.charge,
                                                    disabled ? CHARGE_ON_BATTERY : state)
                            : 0;
    ChargeState shown = battery_shown_state(state, percent, disabled);
    board_power_snapshot = (HalBattery){.known = known,
                                        .percent = percent,
                                        .charge_disabled = disabled,
                                        .charge_idle = shown == CHARGE_IDLE,
                                        .charging = shown == CHARGE_CHARGING,
                                        .usb_power = usb_power,
                                        .millivolts = recent};
    board_debug_power_levels(vbus, status_high, now_ms, &gauge);
}

CORE_SEAM HalBattery hal_power_battery(void)
{
    return board_power_snapshot;
}

CORE_COLD BoardChargePin board_power_charge_pin(void)
{
    return (BoardChargePin){.ready = charge_status_ready,
                            .high = charge_status_ready && gpio_read(CHARGE_STATUS)};
}

CORE_COLD static void wait_for_restart_press(void)
{
    RestartPress press = {0};
    while (!restart_press_update(&press, board_power_key_down())) {
        board_watchdog_kick();
        board_panic_delay_ms(RESTART_PRESS_POLL_MS);
    }
    board_restart();
}

PROOF_SEAM CORE_COLD void board_power_cut(void)
{
    board_backlight_off();
    board_bluetooth_off();
    if (BOARD_POWER_SD_NAND_SHUTDOWN) {
        if (BOARD_POWER_HAS_POWER_PAIR) {
            usb_supply_pins_set(0);
        } else {
            GpioPin serial_out = {0, 14};
            PinRef reset_pin = board_dac_pin(DAC_PIN_RESET);
            GpioPin dac_reset = {reset_pin.port, reset_pin.pin};
            gpio_mux(serial_out, GPIO_FUNCTION_GPIO);
            gpio_output(serial_out, false);
            if (reset_pin.present) {
                gpio_mux(dac_reset, GPIO_FUNCTION_GPIO);
                gpio_output(dac_reset, false);
            }
        }
        board_delay_us(SD_NAND_RELEASE_SETTLE_US);
    }
    __asm__ volatile("cpsid i" ::: "memory");
    board_start_record_power_off();
    usb_supply_pins_set(false);
    gpio_configure(POWER_HOLD, 0);
    wait_for_restart_press();
}

__attribute__((noinline)) bool board_power_key_down(void)
{
    return gpio_read(POWER_KEY);
}

CORE_SEAM CORE_COLD void hal_power_off(bool battery_empty)
{
    board_stall_pause(true);
    board_backlight_off();
    board_audio_shut_down();
    board_debug_power_off();
    uint32_t wait_ms = dac_path_discharge_remaining_ms(DAC_DISCHARGE_MS);
    if (wait_ms > 0) {
        board_delay_ms(wait_ms);
    }
    while (board_power_key_down()) {
    }
    if (!battery_empty) {
        board_trial_end();
        if (usb_vbus_present() && !hal_system_restart_pending()) {
            board_start_record_step(HAL_START_STEP_CHARGE);
            board_restart_clean();
        }
    }
    board_power_cut();
}
