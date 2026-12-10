#include "dac_i2c.h"

#include <stddef.h>

#include "board.h"
#include "core/seam.h"
#include "cru.h"
#include "device/audio_math.h"
#include "gpio.h"
#include "hal/clock.h"
#include "registers.h"

#define I2C0_BASE 0x40040000u

#define I2C_CON (I2C0_BASE + 0x00u)
#define I2C_CLKDIV (I2C0_BASE + 0x04u)
#define I2C_MRXADDR (I2C0_BASE + 0x08u)
#define I2C_MRXRADDR (I2C0_BASE + 0x0Cu)
#define I2C_MTXCNT (I2C0_BASE + 0x10u)
#define I2C_MRXCNT (I2C0_BASE + 0x14u)
#define I2C_IEN (I2C0_BASE + 0x18u)
#define I2C_IPD (I2C0_BASE + 0x1Cu)
#define I2C_TXDATA (I2C0_BASE + 0x100u)
#define I2C_RXDATA (I2C0_BASE + 0x200u)

#define GRF_PIN_GROUPS (GRF_BASE + 0xBCu)
#define GRF_I2C0_GROUP_A 0x00030000u
#define I2C_MRXADDR_VALID 0x01000000u
#define DAC_REGISTER_MAP_MASK 0x00FFFFFFu

enum {
    RESET_I2C0 = 0x1A,
    I2C_ENABLE = 0x01,
    I2C_MODE_RECEIVE = 0x02,
    I2C_START = 0x08,
    I2C_STOP = 0x10,
    I2C_NAK_LAST = 0x20,
    I2C_ALL_PENDING = 0x7F,
    I2C_TX_DONE = 0x04,
    I2C_RX_DONE = 0x08,
    I2C_START_DONE = 0x10,
    I2C_STOP_DONE = 0x20,
    I2C_NAK = 0x40,
    I2C_TIMEOUT_MS = 10,
    I2C_BUS_KHZ = 300,
    I2C_AUTO_INCREMENT = 0x01,
    I2C_MAP_BYTES = 5,
    I2C_WRITE_BYTES = 6
};

typedef enum I2cStage {
    I2C_STAGE_NONE,
    I2C_STAGE_START,
    I2C_STAGE_SEND,
    I2C_STAGE_NAK,
    I2C_STAGE_STOP,
    I2C_STAGE_RECEIVE
} I2cStage;

static const GpioPin I2C_PINS[] = {{2, 10}, {2, 11}};
static HalToneDetail detail;

CORE_COLD static void note_failure(I2cStage stage)
{
    if (detail.stage == 0) {
        detail =
            (HalToneDetail){.stage = (uint8_t)stage, .pending = (uint8_t)register_read(I2C_IPD)};
    }
}

CORE_COLD static bool wait_pending(uint32_t bits, I2cStage stage)
{
    uint32_t start = hal_clock_milliseconds();
    while ((register_read(I2C_IPD) & bits) == 0) {
        board_audio_stream_service();
        if (hal_clock_milliseconds() - start >= I2C_TIMEOUT_MS) {
            note_failure(stage);
            return false;
        }
    }
    return true;
}

CORE_COLD HalToneDetail hal_audio_tone_detail(void)
{
    return detail;
}

CORE_COLD void dac_i2c_reset_detail(void)
{
    detail = (HalToneDetail){.stage = I2C_STAGE_NONE, .pending = 0};
}

CORE_COLD HalToneDetail dac_i2c_detail(void)
{
    return detail;
}

CORE_COLD void dac_i2c_restore_detail(HalToneDetail kept)
{
    detail = kept;
}

CORE_COLD static bool i2c_start(uint32_t mode)
{
    register_write(I2C_IPD, I2C_ALL_PENDING);
    register_write(I2C_CON, I2C_ENABLE | mode | I2C_START);
    if (!wait_pending(I2C_START_DONE, I2C_STAGE_START)) {
        return false;
    }
    register_write(I2C_IPD, I2C_START_DONE);
    register_write(I2C_CON, I2C_ENABLE | mode);
    return true;
}

CORE_COLD static bool i2c_stop(void)
{
    register_write(I2C_IPD, I2C_ALL_PENDING);
    register_write(I2C_CON, I2C_ENABLE | I2C_STOP);
    bool stopped = wait_pending(I2C_STOP_DONE, I2C_STAGE_STOP);
    register_write(I2C_IPD, I2C_ALL_PENDING);
    register_write(I2C_CON, 0);
    return stopped;
}

CORE_COLD static bool i2c_send(uint8_t address, uint32_t map, uint8_t value, uint32_t count)
{
    if (!i2c_start(0)) {
        i2c_stop();
        return false;
    }
    register_write(I2C_TXDATA, __builtin_bswap32(map & DAC_REGISTER_MAP_MASK) | address);
    register_write(I2C_TXDATA + 4, I2C_AUTO_INCREMENT | (uint32_t)value << 8);
    register_write(I2C_IPD, I2C_ALL_PENDING);
    register_write(I2C_MTXCNT, count);
    bool sent = wait_pending(I2C_TX_DONE | I2C_NAK, I2C_STAGE_SEND);
    if (sent && (register_read(I2C_IPD) & I2C_NAK) != 0) {
        note_failure(I2C_STAGE_NAK);
        sent = false;
    }
    return i2c_stop() && sent;
}

CORE_COLD void dac_i2c_start(void (*delay_us)(void *context, uint32_t microseconds))
{
    gpio_mux(I2C_PINS[0], GPIO_FUNCTION_ALTERNATE);
    gpio_mux(I2C_PINS[1], GPIO_FUNCTION_ALTERNATE);
    register_write(GRF_PIN_GROUPS, GRF_I2C0_GROUP_A);
    cru_reset(RESET_I2C0, true);
    delay_us(NULL, 200);
    cru_reset(RESET_I2C0, false);
    register_write(I2C_CON, 0);
    register_write(I2C_CLKDIV, i2c_clock_divider(board_pclk_hz(), I2C_BUS_KHZ));
}

CORE_COLD bool dac_i2c_write(uint8_t address, uint32_t map, uint8_t value)
{
    return i2c_send(address, map, value, I2C_WRITE_BYTES);
}

CORE_COLD bool dac_i2c_read(uint8_t address, uint32_t map, uint8_t *value)
{
    if (!i2c_send(address, map, 0, I2C_MAP_BYTES)) {
        return false;
    }
    register_write(I2C_IPD, I2C_ALL_PENDING);
    register_write(I2C_IEN, 0);
    register_write(I2C_MRXADDR, I2C_MRXADDR_VALID + address + 1u);
    register_write(I2C_MRXRADDR, 0);
    if (!i2c_start(I2C_MODE_RECEIVE)) {
        i2c_stop();
        return false;
    }
    register_write(I2C_IPD, I2C_ALL_PENDING);
    register_write(I2C_CON, register_read(I2C_CON) | I2C_NAK_LAST);
    register_write(I2C_MRXCNT, 1);
    bool received = wait_pending(I2C_RX_DONE, I2C_STAGE_RECEIVE);
    *value = (uint8_t)register_read(I2C_RXDATA);
    return i2c_stop() && received;
}
