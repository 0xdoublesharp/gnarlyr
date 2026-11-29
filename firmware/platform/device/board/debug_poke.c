#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "board.h"
#include "core/deadline.h"
#include "core/debug_script.h"
#include "dac.h"
#include "debug_probe.h"
#include "device/register_watch.h"
#include "device/vop.h"
#include "gpio.h"
#include "hal/clock.h"
#include "hal/system.h"
#include "registers.h"
#include "usb.h"

enum {
    BLOCK_BYTES = 0x400,
    WORD_BYTES = 4,
    PORT_COUNT = 3,
    PIN_MASK = 0xFF,
    VOP_BASE = 0x60070000,
    VOP_WATCHED = VOP_BASE + 0x20,
    VOP_WATCHED_STEP = 4,
    FRAME_RATE_COMMAND = 0xB1
};

static bool word_allowed(uint32_t address)
{
    static const uint32_t BLOCKS[] = {GPIO0_BASE, GPIO1_BASE, GPIO2_BASE, GRF_BASE, CRU_BASE};
    for (uint32_t block = 0; block < sizeof BLOCKS / sizeof BLOCKS[0]; block++) {
        if (address - BLOCKS[block] < BLOCK_BYTES) {
            return address % WORD_BYTES == 0;
        }
    }
    return false;
}

static void probe_word(HalProbe *probe, uint32_t address, const uint32_t *value)
{
    probe->allowed = word_allowed(address);
    if (!probe->allowed) {
        return;
    }
    probe->before = register_read(address);
    if (value != NULL) {
        register_write(address, *value);
    }
    probe->after = register_read(address);
}

static void watch_word(HalProbe *probe, uint32_t address, uint32_t mask)
{
    probe->allowed =
        word_allowed(address) || ((address - VOP_WATCHED) | VOP_WATCHED_STEP) == VOP_WATCHED_STEP;
    if (!probe->allowed) {
        return;
    }
    RegisterWatch watch = register_watch_start(mask, register_read(address));
    uint32_t start = hal_clock_milliseconds();
    while (!deadline_elapsed(hal_clock_milliseconds(), start, HAL_PROBE_WATCH_MS)) {
        register_watch_take(&watch, register_read(address));
    }
    probe->before = watch.toggled;
    probe->after = watch.changes;
}

static void send_frame_rate(HalProbe *probe, uint32_t first, uint32_t second)
{
    volatile uint32_t *vop = register_at(VOP_BASE);
    vop_command(vop, FRAME_RATE_COMMAND);
    vop[VOP_DATA] = first;
    vop[VOP_DATA] = second;
    probe->allowed = true;
}

static uint32_t pin_state(GpioPin pin)
{
    return gpio_function(pin) << DEBUG_PIN_STATE_FUNCTION_SHIFT |
           (gpio_is_output(pin) ? DEBUG_PIN_STATE_OUTPUT : 0u) | (gpio_read(pin) ? 1u : 0u);
}

static void act_on_pin(GpioPin pin, uint32_t action)
{
    uint32_t what = action & PIN_MASK;
    if (what == DEBUG_PIN_FUNCTION) {
        gpio_mux(pin, action >> DEBUG_PIN_FUNCTION_SHIFT);
    } else if (what != DEBUG_PIN_READ) {
        gpio_mux(pin, GPIO_FUNCTION_GPIO);
    }
    if (what == DEBUG_PIN_INPUT) {
        gpio_input(pin);
    } else if (what == DEBUG_PIN_LOW || what == DEBUG_PIN_HIGH) {
        gpio_output(pin, what == DEBUG_PIN_HIGH);
    }
}

static void probe_pin(HalProbe *probe, uint32_t where, uint32_t action)
{
    GpioPin pin = {(uint8_t)(where >> DEBUG_PIN_PORT_SHIFT), (uint8_t)(where & PIN_MASK)};
    probe->allowed = pin.port < PORT_COUNT && pin.pin < DEBUG_PIN_COUNT;
    if (!probe->allowed) {
        return;
    }
    probe->before = pin_state(pin);
    act_on_pin(pin, action);
    probe->after = pin_state(pin);
}

uint8_t hal_system_power_levels(void)
{
    BoardChargePin charge = board_power_charge_pin();
    return (uint8_t)((usb_vbus_present() ? HAL_PROBE_CABLE : 0) |
                     (charge.ready ? HAL_PROBE_CHARGE_KNOWN : 0) |
                     (charge.high ? HAL_PROBE_CHARGE_PIN : 0) |
                     (board_debug_usb_supply_held_off() ? HAL_PROBE_SUPPLY_OFF : 0));
}

static void probe_dac(HalProbe *probe, uint32_t map)
{
    uint8_t left = 0;
    uint8_t right = 0;
    probe->allowed = dac_path_is_up() && dac_read(NULL, DAC_LEFT_ADDRESS, map, &left) &&
                     dac_read(NULL, DAC_RIGHT_ADDRESS, map, &right);
    probe->before = left;
    probe->after = right;
}

HalProbe hal_system_probe(HalProbeKind kind, uint32_t first, uint32_t second)
{
    HalProbe probe = {.allowed = false};
    if (kind == HAL_PROBE_PIN) {
        probe_pin(&probe, first, second);
    } else if (kind == HAL_PROBE_DAC) {
        probe_dac(&probe, first);
    } else if (kind == HAL_PROBE_WATCH) {
        watch_word(&probe, first, second);
    } else if (kind == HAL_PROBE_FRAME_RATE) {
        send_frame_rate(&probe, first, second);
    } else {
        probe_word(&probe, first, kind == HAL_PROBE_POKE ? &second : NULL);
    }
    probe.levels = hal_system_power_levels();
    return probe;
}
