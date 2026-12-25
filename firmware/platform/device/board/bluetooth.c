#include "hal/bluetooth.h"
#include "board.h"

#if BOARD_HAS_BLUETOOTH
#include "bluetooth_module.h"
#include "bluetooth_pins.h"
#include "core/deadline.h"
#include "core/seam.h"
#include "cru.h"
#include "dac.h"
#include "device/bt_module.h"
#include "dmac.h"
#include "gpio.h"
#include "hal/audio.h"
#include "hal/clock.h"
#include "registers.h"

#define UART1_BASE 0x400B0000u
#define UART_DATA 0x00u
#define UART_DIVISOR_HIGH 0x04u
#define UART_INTERRUPT_ENABLE 0x04u
#define UART_LINE_CONTROL 0x0Cu
#define UART_MODEM_CONTROL 0x10u
#define UART_LINE_STATUS 0x14u
#define UART_STATUS 0x7Cu
#define UART_RX_LEVEL 0x84u
#define UART_SOFTWARE_RESET 0x88u
#define UART_FIFO_ENABLE 0x98u
#define UART_RX_TRIGGER 0x9Cu
#define UART_TX_EMPTY_TRIGGER 0xA0u
#define UART_DMA_ACK 0xA8u
#define UART_PARAMETERS 0xF4u
#define GRF_IOMUX_CON 0xBCu
#define GRF_UART1_GROUP_A 0x02000000u
#define CRU_UART_CLOCK 0x38u
#define CRU_UART1_CRYSTAL 0x00C00040u
#define CRU_UART1_DIVIDER_ONE 0x003F0000u

enum {
    UART1_RESET = 0x08,
    UART1_GATE = 0x1D,
    UART1_BUS_GATE = 0x89,
    UART_RESET_MS = 1,
    RESET_ALL = 7,
    RESET_FIFOS = 6,
    LINE_8N1 = 3,
    DIVISOR_LATCH = 0x80,
    DIVISOR_115200 = 13,
    LINE_DATA_READY = 0x01,
    LINE_OVERRUN = 0x02,
    STATUS_TX_NOT_FULL = 0x02,
    FIFO_MODE_SHIFT = 16,
    FIFO_MODE_UNIT = 16,
    TX_WAIT_POLLS = 100000,
    RX_BYTES_PER_DRAIN = 64,
    RX_RING_BYTES = 256,
    ROUTE_SETTLE_MS = 500
};

#ifndef BOARD_BLUETOOTH_ROUTE_PIN
static const GpioPin WIRED_OUTPUT = {2, 14};
static bool matched_stock;
#endif

static BtModule module;
static volatile bool powered;
static uint8_t rx_ring[RX_RING_BYTES];
static volatile uint8_t rx_head;
static volatile uint8_t rx_tail;
static bool routed;
static uint32_t rerouted_ms;

static void uart_write(uint32_t offset, uint32_t value)
{
    register_write(UART1_BASE + offset, value);
}

static uint32_t uart_read(uint32_t offset)
{
    return register_read(UART1_BASE + offset);
}

#ifndef ECHO_DEVICE_MODULE
CORE_COLD void board_bluetooth_off(void)
{
    pins_off();
#ifdef BOARD_BLUETOOTH_ROUTE_PIN
    gpio_configure(BT_OUTPUT, 0);
#endif
}
#endif

CORE_COLD static void uart_clock(bool on)
{
    cru_gate(UART1_GATE, on);
    cru_gate(UART1_BUS_GATE, on);
}

CORE_COLD static void uart_clock_on(void)
{
    uart_clock(true);
    cru_reset(UART1_RESET, true);
    uint32_t start = hal_clock_milliseconds();
    while (!deadline_elapsed(hal_clock_milliseconds(), start, UART_RESET_MS)) {
        hal_audio_service();
    }
    cru_reset(UART1_RESET, false);
    cru_write(CRU_UART_CLOCK, CRU_UART1_CRYSTAL);
    cru_write(CRU_UART_CLOCK, CRU_UART1_DIVIDER_ONE);
}

CORE_COLD static void uart_configure(void)
{
    static const struct {
        uint8_t offset;
        uint8_t value;
    } WRITES[] = {
        {UART_SOFTWARE_RESET, RESET_ALL},
        {UART_INTERRUPT_ENABLE, 0},
        {UART_DMA_ACK, 1},
        {UART_MODEM_CONTROL, 0},
        {UART_FIFO_ENABLE, 1},
        {UART_RX_TRIGGER, 0},
        {UART_TX_EMPTY_TRIGGER, 0},
        {UART_LINE_CONTROL, LINE_8N1},
        {UART_LINE_CONTROL, LINE_8N1 | DIVISOR_LATCH},
        {UART_DATA, DIVISOR_115200},
        {UART_DIVISOR_HIGH, 0},
        {UART_LINE_CONTROL, LINE_8N1},
        {UART_SOFTWARE_RESET, RESET_FIFOS},
    };
    for (uint32_t index = 0; index < sizeof WRITES / sizeof WRITES[0]; index++) {
        uart_write(WRITES[index].offset, WRITES[index].value);
    }
}

CORE_COLD static void uart_open(void)
{
    register_write(GRF_BASE + GRF_IOMUX_CON, GRF_UART1_GROUP_A);
    uart_clock_on();
    uart_configure();
    gpio_mux(UART_PIN_A, GPIO_FUNCTION_ALTERNATE);
    gpio_mux(UART_PIN_B, GPIO_FUNCTION_ALTERNATE);
}

CORE_COLD static uint16_t fifo_depth(void)
{
    return (uint16_t)((uart_read(UART_PARAMETERS) >> FIFO_MODE_SHIFT & 0xFFu) * FIFO_MODE_UNIT);
}

CORE_COLD static void power_on(void)
{
    pins_off();
    uart_open();
    gpio_output(MODULE_POWER, true);
    bt_module_power_on(&module, hal_clock_milliseconds());
    module.status.link.fifo_depth = fifo_depth();
    rx_tail = rx_head;
    powered = true;
}

#ifdef BOARD_BLUETOOTH_ROUTE_PIN
static void select_output(bool to_module)
{
    gpio_output(BT_OUTPUT, to_module);
}

#ifndef ECHO_DEVICE_MODULE
bool board_bluetooth_pin(bool mute_pin, bool level)
{
    (void)mute_pin;
    return level;
}
#endif
#else
CORE_COLD static void match_stock_housekeeping(void)
{
    static const struct {
        uint32_t address;
        uint32_t value;
    } WRITES[] = {
        {GRF_BASE + 0xC4u, 0x00010000u}, {CRU_BASE + 0x84u, 0x00920092u},
        {CRU_BASE + 0xA0u, 0x00020002u}, {CRU_BASE + 0xC0u, 0x00680068u},
        {GRF_BASE + 0x14u, 0x00200020u}, {GRF_BASE + 0x54u, 0x00010001u},
    };
    for (uint32_t index = 0; index < sizeof WRITES / sizeof WRITES[0]; index++) {
        register_write(WRITES[index].address, WRITES[index].value);
    }
    matched_stock = true;
}

static void select_output(bool to_module)
{
    if (to_module && !matched_stock) {
        match_stock_housekeeping();
    }
    PinRef mute_pin = board_dac_pin(DAC_PIN_MUTE);
    bool mute_high = to_module || !dac_path_is_up() || dac_path_is_muted() || dac_path_is_guarded();
    gpio_output((GpioPin){mute_pin.port, mute_pin.pin}, mute_high);
    gpio_output(WIRED_OUTPUT, !to_module);
}

bool board_bluetooth_pin(bool mute_pin, bool level)
{
    return routed ? mute_pin : level;
}
#endif

CORE_COLD static void route_to_module(bool to_module)
{
    bool changed = routed != to_module;
    if (changed) {
        rerouted_ms = hal_clock_milliseconds();
    }
    routed = to_module;
    if (!to_module && changed) {
        dac_path_guard(true);
    }
    select_output(to_module);
    board_audio_output_changed();
    if (to_module) {
        dac_path_guard(false);
    }
}

bool board_bluetooth_routed(void)
{
    return routed;
}

bool board_bluetooth_settling(void)
{
    return rerouted_ms != 0 &&
           !deadline_elapsed(hal_clock_milliseconds(), rerouted_ms, ROUTE_SETTLE_MS);
}

CORE_COLD static void follow_stream(void)
{
#ifdef BOARD_BLUETOOTH_ROUTE_PIN
    if (module.status.streaming != routed) {
#else
    if (module.status.streaming || routed) {
#endif
        route_to_module(module.status.streaming);
    }
}

CORE_COLD static void power_off(void)
{
    pins_off();
    powered = false;
    uart_clock(false);
    if (routed) {
        route_to_module(false);
    }
}

CORE_COLD void hal_bluetooth_set_power(bool on)
{
    if (on) {
        power_on();
        return;
    }
    power_off();
    bt_module_power_off(&module);
}

CORE_COLD static void send(const BtModuleFrame *frame)
{
    bool starting = frame->bytes[1] == 'Y' && frame->bytes[3] != 0;
    if (starting) {
        route_to_module(true);
        if (!board_audio_bluetooth_start()) {
            module.status.streaming = false;
            route_to_module(false);
            return;
        }
        dmac_suspend();
        module.status.link.timeline.stream_ms = hal_clock_milliseconds();
    }
    for (uint8_t index = 0; index < frame->length; index++) {
        uint32_t polls = 0;
        while ((uart_read(UART_STATUS) & STATUS_TX_NOT_FULL) == 0 && polls < TX_WAIT_POLLS) {
            polls++;
        }
        uart_write(UART_DATA, frame->bytes[index]);
    }
    if (starting) {
        board_audio_resume_transfer();
        module.status.link.timeline.first_audio_ms = hal_clock_milliseconds();
        dac_path_set_muted(false);
    }
}

CORE_COLD void hal_bluetooth_scan(void)
{
    BtModuleFrame frame;
    if (powered && bt_module_scan(&module, hal_clock_milliseconds(), &frame)) {
        send(&frame);
    }
}

CORE_COLD void hal_bluetooth_stop_scan(void)
{
    BtModuleFrame frame;
    if (powered && bt_module_stop_scan(&module, hal_clock_milliseconds(), &frame)) {
        send(&frame);
    }
}

CORE_COLD void hal_bluetooth_connect(const HalBluetoothDevice *device)
{
    BtModuleFrame frame;
    if (powered && bt_module_connect(&module, device, hal_clock_milliseconds(), &frame)) {
        send(&frame);
    }
}

CORE_COLD void hal_bluetooth_disconnect(void)
{
    BtModuleFrame frame;
    if (powered && bt_module_disconnect(&module, hal_clock_milliseconds(), &frame)) {
        send(&frame);
    }
}

static void note_fifo_level(void)
{
    uint16_t level = (uint16_t)uart_read(UART_RX_LEVEL);
    if (level > module.status.link.fifo_peak) {
        module.status.link.fifo_peak = level;
    }
}

bool board_bluetooth_powered(void)
{
    return powered;
}

void board_bluetooth_drain(void)
{
    if (!powered) {
        return;
    }
    note_fifo_level();
    for (int count = 0; count < RX_BYTES_PER_DRAIN; count++) {
        uint32_t line = uart_read(UART_LINE_STATUS);
        if ((line & LINE_DATA_READY) == 0) {
            return;
        }
        uint8_t byte = (uint8_t)uart_read(UART_DATA);
        if ((line & LINE_OVERRUN) != 0 || (uint8_t)(rx_head + 1u) == rx_tail) {
            module.status.link.overruns++;
        }
        if ((uint8_t)(rx_head + 1u) != rx_tail) {
            rx_ring[rx_head] = byte;
            rx_head++;
        }
    }
}

CORE_COLD static void receive(uint32_t now_ms)
{
    for (int remaining = RX_BYTES_PER_DRAIN; remaining > 0 && rx_tail != rx_head; remaining--) {
        bt_module_receive(&module, rx_ring[rx_tail], now_ms);
        rx_tail++;
    }
}

void hal_bluetooth_service(void)
{
    if (!powered) {
        return;
    }
    uint32_t now_ms = hal_clock_milliseconds();
    receive(now_ms);
    BtModuleFrame frame;
    if (bt_module_poll(&module, now_ms, &frame)) {
        send(&frame);
    }
    follow_stream();
    if (module.status.state == HAL_BLUETOOTH_NO_REPLY) {
        power_off();
    }
}

const HalBluetoothStatus *hal_bluetooth_status(void)
{
    return &module.status;
}

CORE_COLD void hal_bluetooth_forget_found(void)
{
    module.status.device_count = 0;
}

CORE_COLD void hal_bluetooth_set_stream(bool on)
{
    BtModuleFrame frame;
    if (powered && bt_module_set_stream(&module, on, hal_clock_milliseconds(), &frame)) {
        if (on) {
            dac_path_set_muted(true);
        }
        send(&frame);
    }
}

#ifdef ECHO_DEVICE_MODULE
const BluetoothModuleEntry BLUETOOTH_MODULE_ENTRY = {
    .magic = BLUETOOTH_MODULE_MAGIC,
    .routed = board_bluetooth_routed,
    .settling = board_bluetooth_settling,
    .powered = board_bluetooth_powered,
    .drain = board_bluetooth_drain,
    .power = hal_bluetooth_set_power,
    .scan = hal_bluetooth_scan,
    .stop_scan = hal_bluetooth_stop_scan,
    .connect = hal_bluetooth_connect,
    .disconnect = hal_bluetooth_disconnect,
    .service = hal_bluetooth_service,
    .forget_found = hal_bluetooth_forget_found,
    .stream = hal_bluetooth_set_stream,
    .status = hal_bluetooth_status,
};
#endif
#else
void board_bluetooth_off(void)
{
}

bool board_bluetooth_pin(bool mute_pin, bool level)
{
    (void)mute_pin;
    return level;
}

bool board_bluetooth_routed(void)
{
    return false;
}

bool board_bluetooth_settling(void)
{
    return false;
}

bool board_bluetooth_powered(void)
{
    return false;
}

void board_bluetooth_drain(void)
{
}

void hal_bluetooth_set_power(bool on)
{
    (void)on;
}

void hal_bluetooth_scan(void)
{
}

void hal_bluetooth_stop_scan(void)
{
}

void hal_bluetooth_connect(const HalBluetoothDevice *device)
{
    (void)device;
}

void hal_bluetooth_disconnect(void)
{
}

void hal_bluetooth_service(void)
{
}

void hal_bluetooth_forget_found(void)
{
}

void hal_bluetooth_set_stream(bool on)
{
    (void)on;
}

const HalBluetoothStatus *hal_bluetooth_status(void)
{
    static const HalBluetoothStatus status = {.state = HAL_BLUETOOTH_OFF};
    return &status;
}
#endif
