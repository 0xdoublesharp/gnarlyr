#include <stddef.h>

#include "board.h"
#include "core/deadline.h"
#include "core/seam.h"
#include "device/panel.h"
#include "gpio.h"
#include "hal/audio.h"
#include "hal/clock.h"
#include "panel_port.h"
#include "registers.h"

enum {
    PANEL_RD_PIN = 12,
    PANEL_CS_PIN = 15,
    PANEL_FIRST_BUS_PIN = 16,
    PANEL_LAST_BUS_PIN = 25,
    PANEL_RD = 1u << PANEL_RD_PIN,
    PANEL_WR = 1u << 24,
    PANEL_DC = 1u << 25,
    PANEL_DATA = 0xFFu << PANEL_FIRST_BUS_PIN,
    PANEL_PINS = PANEL_RD | 1u << PANEL_CS_PIN | PANEL_DATA | PANEL_WR | PANEL_DC,
    PANEL_READ_ID = 0x04,
    PANEL_ID_BYTES = 4,
    PIXELS_PER_BURST = 256
};

static const GpioPin RESET = {2, 15};
static uint32_t panel_id;

static uint32_t bus_base(void)
{
    return (register_read(GPIO0_BASE + GPIO_DATA) & ~(uint32_t)PANEL_PINS) | PANEL_RD;
}

static void strobe(volatile uint32_t *port, uint32_t word)
{
    *port = word;
    *port = word;
    *port = word | PANEL_WR;
}

static void send_byte(uint8_t byte, bool data)
{
    uint32_t value = bus_base() | (data ? PANEL_DC : 0u) | (uint32_t)byte << PANEL_FIRST_BUS_PIN;
    strobe(register_at(GPIO0_BASE + GPIO_DATA), value);
}

static void bus_command(void *context, uint8_t command)
{
    (void)context;
    send_byte(command, false);
}

static void bus_data(void *context, uint8_t value)
{
    (void)context;
    send_byte(value, true);
}

static void bus_pixels(void *context, const uint16_t *pixels, uint32_t count)
{
    (void)context;
    volatile uint32_t *port = register_at(GPIO0_BASE + GPIO_DATA);
    uint32_t value = bus_base() | PANEL_DC;
    for (uint32_t index = 0; index < count; ++index) {
        uint32_t pixel = pixels[index];
        strobe(port, value | (pixel >> 8) << PANEL_FIRST_BUS_PIN);
        strobe(port, value | (pixel & 0xFFu) << PANEL_FIRST_BUS_PIN);
    }
}

static void bus_delay(void *context, uint32_t milliseconds)
{
    (void)context;
    if (board_panic_active()) {
        board_panic_delay_ms(milliseconds);
        return;
    }
    uint32_t since = hal_clock_milliseconds();
    while (!deadline_elapsed(hal_clock_milliseconds(), since, milliseconds)) {
        hal_audio_service();
        hal_system_keep_alive();
    }
}

static void init_delay(void *context, uint32_t milliseconds)
{
    (void)context;
    if (board_panic_active()) {
        board_panic_delay_ms(milliseconds);
    } else {
        board_delay_ms(milliseconds);
    }
}

static const PanelBus BUS = {bus_command, bus_data, bus_pixels, bus_delay, NULL};
static const PanelBus INITIAL_BUS = {bus_command, bus_data, bus_pixels, init_delay, NULL};

CORE_COLD static void configure_pins(void)
{
    for (uint8_t pin = PANEL_FIRST_BUS_PIN; pin <= PANEL_LAST_BUS_PIN; ++pin) {
        gpio_mux((GpioPin){0, pin}, GPIO_FUNCTION_GPIO);
    }
    gpio_mux((GpioPin){0, PANEL_CS_PIN}, GPIO_FUNCTION_GPIO);
    gpio_mux((GpioPin){0, PANEL_RD_PIN}, GPIO_FUNCTION_GPIO);
    gpio_mux(RESET, GPIO_FUNCTION_GPIO);
    register_write(GPIO0_BASE + GPIO_DATA, bus_base() | PANEL_WR);
    register_write(GPIO0_BASE + GPIO_DIRECTION,
                   register_read(GPIO0_BASE + GPIO_DIRECTION) | PANEL_PINS);
}

CORE_COLD static void pulse_reset(uint32_t settle_ms)
{
    gpio_output(RESET, true);
    init_delay(NULL, 50);
    gpio_output(RESET, false);
    init_delay(NULL, 150);
    gpio_output(RESET, true);
    init_delay(NULL, settle_ms);
}

CORE_COLD static uint32_t read_panel_id(void)
{
    send_byte(PANEL_READ_ID, false);
    uint32_t direction = register_read(GPIO0_BASE + GPIO_DIRECTION);
    uint32_t idle = bus_base() | PANEL_WR;
    uint32_t id = 0;
    register_write(GPIO0_BASE + GPIO_DATA, idle);
    register_write(GPIO0_BASE + GPIO_DIRECTION, direction & ~(uint32_t)PANEL_DATA);
    for (int index = 0; index < PANEL_ID_BYTES; ++index) {
        register_write(GPIO0_BASE + GPIO_DATA, idle & ~(uint32_t)PANEL_RD);
        init_delay(NULL, 1);
        uint32_t byte = register_read(GPIO0_BASE + GPIO_INPUT_LEVEL) & PANEL_DATA;
        id = (id << 8) | (byte >> PANEL_FIRST_BUS_PIN);
        register_write(GPIO0_BASE + GPIO_DATA, idle);
    }
    register_write(GPIO0_BASE + GPIO_DIRECTION, direction);
    return id;
}

CORE_COLD void board_panel_start(void)
{
    configure_pins();
    pulse_reset(30);
    pulse_reset(120);
    panel_id = read_panel_id();
    panel_mini_send_init(&INITIAL_BUS, panel_id);
}

CORE_COLD void board_panel_sleep(void)
{
    panel_sleep(&BUS);
}

CORE_COLD void board_panel_wake(void)
{
    panel_wake(&BUS);
}

CORE_COLD void board_panel_set_rotation(PanelRotation rotation)
{
    panel_mini_set_rotation(&BUS, rotation);
}

void board_panel_write(PanelWindow window, const uint16_t *pixels)
{
    if (window.width <= 0 || window.height <= 0) {
        return;
    }
    panel_mini_begin_write(&BUS, window);
    uint32_t count = (uint32_t)window.width * (uint32_t)window.height;
    while (count > 0) {
        uint32_t chunk = count < PIXELS_PER_BURST ? count : PIXELS_PER_BURST;
        bus_pixels(NULL, pixels, chunk);
        if (!board_panic_active()) {
            board_audio_stream_service();
        }
        pixels += chunk;
        count -= chunk;
    }
}

CORE_COLD void board_panel_panic_reset(void)
{
    configure_pins();
    pulse_reset(120);
    panel_mini_send_init(&INITIAL_BUS, panel_id);
    panel_mini_set_rotation(&INITIAL_BUS, PANEL_LANDSCAPE);
}

void board_panel_after_clock_change(void)
{
}

uint32_t board_panel_push_fallbacks(void)
{
    return 0;
}

CORE_COLD bool board_panel_command(uint32_t command, uint32_t parameters)
{
    (void)command;
    (void)parameters;
    return false;
}
