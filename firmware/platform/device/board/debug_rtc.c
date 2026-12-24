#include <stdbool.h>
#include <stdint.h>

#include "app/app.h"
#ifdef RTC_DEBUG_READER
#include "audio_dsp.h"
#include "debug_report_module.h"
#endif
#include "board.h"
#include "core/deadline.h"
#include "core/seam.h"
#include "cru.h"
#include "device/audio_math.h"
#include "device/rtc_time.h"
#include "gpio.h"
#include "hal/audio.h"
#include "hal/clock.h"
#include "hal/system.h"
#include "i2c_regs.h"
#include "registers.h"

#if BOARD_HAS_RTC || defined(RTC_DAC_PROBE)
#ifdef RTC_DAC_PROBE
#define RTC_BUS I2C0_BASE
#define RTC_SHIFT 0u
#define RTC_GROUP 0u
enum {
    RTC_GATE = 0x83,
    RTC_RESET = 0x1A,
    RTC_FUNCTION = GPIO_FUNCTION_ALTERNATE,
    I2C_BUS_KHZ = 200,
};
static const GpioPin RTC_PINS[] = {{2, 10}, {2, 11}};
#else
#define RTC_BUS I2C1_BASE
#define RTC_SHIFT 2u
#define RTC_GROUP 2u
enum {
    RTC_GATE = 0x84,
    RTC_RESET = 0x1B,
    RTC_FUNCTION = 3,
    I2C_BUS_KHZ = 100,
};
static const GpioPin RTC_PINS[] = {{2, 12}, {2, 13}};
#endif
#define I2C_CON (RTC_BUS + I2C_CON_OFFSET)
#define I2C_CLKDIV (RTC_BUS + I2C_CLKDIV_OFFSET)
#define I2C_MRXADDR (RTC_BUS + I2C_MRXADDR_OFFSET)
#define I2C_MRXRADDR (RTC_BUS + I2C_MRXRADDR_OFFSET)
#define I2C_MTXCNT (RTC_BUS + I2C_MTXCNT_OFFSET)
#define I2C_MRXCNT (RTC_BUS + I2C_MRXCNT_OFFSET)
#define I2C_IEN (RTC_BUS + I2C_IEN_OFFSET)
#define I2C_IPD (RTC_BUS + I2C_IPD_OFFSET)
#define I2C_TXDATA (RTC_BUS + I2C_TXDATA_OFFSET)
#define I2C_RXDATA (RTC_BUS + I2C_RXDATA_OFFSET)
#define RTC_FIELD 3u
#define GRF_WRITE_ENABLE_SHIFT 16u
#define CRU_GATE_BASE 0x80u
#define CRU_RESET_BASE 0xC0u

enum {
    CRU_BITS_PER_REGISTER = 16,
    RTC_ADDRESS = 0xA2,
    RTC_FIRST_REGISTER = 0x00,
    RESET_PULSE_US = 200,
    BYTES_PER_WORD = 4,
    RTC_VOLTAGE_LOW = 0x80,
    RTC_SET_SLACK_S = 2
};

typedef struct BusState {
    uint32_t functions[2];
    uint32_t group;
    bool gated;
    bool reset_held;
} BusState;

static bool cru_bit(uint32_t base, uint32_t id)
{
    uint32_t address = CRU_BASE + base + 4u * (id / CRU_BITS_PER_REGISTER);
    return (register_read(address) >> (id % CRU_BITS_PER_REGISTER) & 1u) != 0;
}

static BusState save_bus(void)
{
    return (BusState){
        .functions = {gpio_function(RTC_PINS[0]), gpio_function(RTC_PINS[1])},
        .group = register_read(GRF_PIN_GROUPS) >> RTC_SHIFT & RTC_FIELD,
        .gated = cru_bit(CRU_GATE_BASE, RTC_GATE),
        .reset_held = cru_bit(CRU_RESET_BASE, RTC_RESET),
    };
}

static void select_group(uint32_t group)
{
    uint32_t mask = RTC_FIELD << RTC_SHIFT;
    register_write(GRF_PIN_GROUPS, mask << GRF_WRITE_ENABLE_SHIFT | group << RTC_SHIFT);
}

static void open_bus(void)
{
    cru_gate(RTC_GATE, true);
    gpio_mux(RTC_PINS[0], RTC_FUNCTION);
    gpio_mux(RTC_PINS[1], RTC_FUNCTION);
    select_group(RTC_GROUP);
    cru_reset(RTC_RESET, true);
    board_delay_us(RESET_PULSE_US);
    cru_reset(RTC_RESET, false);
    register_write(I2C_CON, 0);
    register_write(I2C_CLKDIV, i2c_clock_divider(board_pclk_hz(), I2C_BUS_KHZ));
}

static void restore_bus(const BusState *state)
{
    register_write(I2C_IPD, I2C_ALL_PENDING);
    register_write(I2C_CON, 0);
    cru_reset(RTC_RESET, state->reset_held);
    select_group(state->group);
    gpio_mux(RTC_PINS[0], state->functions[0]);
    gpio_mux(RTC_PINS[1], state->functions[1]);
    cru_gate(RTC_GATE, !state->gated);
}

static HalRtcStatus wait_pending(uint32_t bits)
{
    uint32_t start = hal_clock_milliseconds();
    while ((register_read(I2C_IPD) & bits) == 0) {
#ifndef RTC_DAC_PROBE
        hal_audio_service();
#endif
        if (deadline_elapsed(hal_clock_milliseconds(), start, I2C_TIMEOUT_MS)) {
            return HAL_RTC_TIMEOUT;
        }
    }
    return HAL_RTC_OK;
}

static HalRtcStatus bus_start(uint32_t mode)
{
    register_write(I2C_IPD, I2C_ALL_PENDING);
    register_write(I2C_CON, I2C_ENABLE | mode | I2C_START);
    HalRtcStatus status = wait_pending(I2C_START_DONE);
    register_write(I2C_IPD, I2C_START_DONE);
    register_write(I2C_CON, I2C_ENABLE | mode);
    return status;
}

static HalRtcStatus bus_stop(HalRtcStatus status)
{
    register_write(I2C_IPD, I2C_ALL_PENDING);
    register_write(I2C_CON, I2C_ENABLE | I2C_STOP);
    HalRtcStatus stopped = wait_pending(I2C_STOP_DONE);
    register_write(I2C_IPD, I2C_ALL_PENDING);
    register_write(I2C_CON, 0);
    return status != HAL_RTC_OK ? status : stopped;
}

static HalRtcStatus send(const uint8_t *bytes, uint32_t count)
{
    HalRtcStatus status = bus_start(0);
    if (status != HAL_RTC_OK) {
        return bus_stop(status);
    }
    for (uint32_t word = 0; word * BYTES_PER_WORD < count; word++) {
        uint32_t value = 0;
        for (uint32_t byte = 0; byte < BYTES_PER_WORD && word * BYTES_PER_WORD + byte < count;
             byte++) {
            value |= (uint32_t)bytes[word * BYTES_PER_WORD + byte] << (8 * byte);
        }
        register_write(I2C_TXDATA + BYTES_PER_WORD * word, value);
    }
    register_write(I2C_IPD, I2C_ALL_PENDING);
    register_write(I2C_MTXCNT, count);
    status = wait_pending(I2C_TX_DONE | I2C_NAK);
    if (status == HAL_RTC_OK && (register_read(I2C_IPD) & I2C_NAK) != 0) {
        status = HAL_RTC_NO_ACK;
    }
    return bus_stop(status);
}

static HalRtcStatus point_at_first_register(void)
{
    static const uint8_t FRAME[] = {RTC_ADDRESS, RTC_FIRST_REGISTER};
    return send(FRAME, sizeof FRAME);
}

#if BOARD_HAS_RTC
static HalRtcStatus write_time(const uint8_t *registers)
{
    uint8_t frame[2 + RTC_TIME_REGISTERS - RTC_REGISTER_SECONDS] = {RTC_ADDRESS,
                                                                    RTC_REGISTER_SECONDS};
    for (int index = RTC_REGISTER_SECONDS; index < RTC_TIME_REGISTERS; index++) {
        frame[2 + index - RTC_REGISTER_SECONDS] = registers[index];
    }
    return send(frame, sizeof frame);
}
#endif

static void take_bytes(uint8_t *registers)
{
    for (uint32_t word = 0; word < HAL_RTC_REGISTERS / BYTES_PER_WORD; word++) {
        uint32_t value = register_read(I2C_RXDATA + BYTES_PER_WORD * word);
        for (uint32_t byte = 0; byte < BYTES_PER_WORD; byte++) {
            registers[word * BYTES_PER_WORD + byte] = (uint8_t)(value >> (8 * byte));
        }
    }
}

static HalRtcStatus receive_registers(uint8_t *registers)
{
    register_write(I2C_IPD, I2C_ALL_PENDING);
    register_write(I2C_IEN, 0);
    register_write(I2C_MRXADDR, I2C_MRXADDR_VALID | (RTC_ADDRESS + 1u));
    register_write(I2C_MRXRADDR, 0);
    HalRtcStatus status = bus_start(I2C_MODE_RECEIVE);
    if (status != HAL_RTC_OK) {
        return bus_stop(status);
    }
    register_write(I2C_IPD, I2C_ALL_PENDING);
    register_write(I2C_CON, register_read(I2C_CON) | I2C_NAK_LAST);
    register_write(I2C_MRXCNT, HAL_RTC_REGISTERS);
    status = wait_pending(I2C_RX_DONE | I2C_NAK);
    if (status == HAL_RTC_OK && (register_read(I2C_IPD) & I2C_NAK) != 0) {
        status = HAL_RTC_NO_ACK;
    }
    if (status == HAL_RTC_OK) {
        take_bytes(registers);
    }
    return bus_stop(status);
}

static HalRtcRead read_registers(void)
{
    HalRtcRead read = {.status = point_at_first_register()};
    if (read.status == HAL_RTC_OK) {
        read.status = receive_registers(read.registers);
    }
    return read;
}

CORE_SEAM HalRtcRead hal_system_rtc_read(void)
{
    BusState state = save_bus();
#ifdef RTC_DAC_PROBE
    cru_gate(RTC_GATE, true);
    uint32_t divider = register_read(I2C_CLKDIV);
#endif
    open_bus();
    HalRtcRead read = read_registers();
#ifdef RTC_DAC_PROBE
    register_write(I2C_CLKDIV, divider);
#endif
    restore_bus(&state);
    hal_system_keep_alive();
    return read;
}

#if BOARD_HAS_RTC
static bool reads_back(uint32_t utc_s, const uint8_t *registers)
{
    uint32_t found = 0;
    return (registers[RTC_REGISTER_SECONDS] & RTC_VOLTAGE_LOW) == 0 &&
           rtc_time_utc(registers, &found) && found - utc_s <= RTC_SET_SLACK_S;
}

HalRtcRead hal_system_rtc_set(uint32_t utc_s)
{
    uint8_t wanted[RTC_TIME_REGISTERS];
    if (!rtc_time_registers(utc_s, wanted)) {
        return (HalRtcRead){.status = HAL_RTC_NO_TIME};
    }
    BusState state = save_bus();
    open_bus();
    HalRtcRead read = {.status = write_time(wanted)};
    if (read.status == HAL_RTC_OK) {
        read = read_registers();
    }
    restore_bus(&state);
    hal_system_keep_alive();
    if (read.status == HAL_RTC_OK && !reads_back(utc_s, read.registers)) {
        read.status = HAL_RTC_MISMATCH;
    }
    return read;
}

bool hal_clock_set_wall(HalWallTime time)
{
    if (hal_system_rtc_set(time.utc_s).status != HAL_RTC_OK ||
        !app_store_clock_offset(time.offset_minutes, false)) {
        return false;
    }
    board_wall_time_set(time);
    return true;
}

CORE_SEAM bool hal_clock_restore_wall(int16_t offset_minutes)
{
    HalRtcRead read = hal_system_rtc_read();
    uint32_t utc = 0;
    if (read.status != HAL_RTC_OK || !rtc_time_trusted(read.registers, &utc)) {
        return false;
    }
    board_wall_time_set((HalWallTime){utc, offset_minutes, HAL_WALL_PLAYER});
    return true;
}
#endif
#else
CORE_SEAM HalRtcRead hal_system_rtc_read(void)
{
#ifdef RTC_DEBUG_READER
    if (!hal_audio_status().idle) {
        return (HalRtcRead){.status = HAL_RTC_TIMEOUT};
    }
    uint8_t previous;
    const DebugRecordsEntry *entry = board_audio_dsp_borrow(DEBUG_RECORDS_MODULE_NUMBER, &previous);
    HalRtcRead read = entry ? entry->clock_read() : (HalRtcRead){.status = HAL_RTC_NO_ACK};
    board_audio_dsp_return(previous);
    return read;
#else
    return (HalRtcRead){.status = HAL_RTC_NO_ACK};
#endif
}

HalRtcRead hal_system_rtc_set(uint32_t utc_s)
{
    (void)utc_s;
    return (HalRtcRead){.status = HAL_RTC_NO_ACK};
}

bool hal_clock_set_wall(HalWallTime time)
{
    if (!app_store_clock_offset(time.offset_minutes, false)) {
        return false;
    }
    board_wall_time_set(time);
    return true;
}

CORE_SEAM bool hal_clock_restore_wall(int16_t offset_minutes)
{
    (void)offset_minutes;
    return false;
}
#endif
