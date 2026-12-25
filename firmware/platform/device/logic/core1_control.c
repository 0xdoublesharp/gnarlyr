#include "device/core1_control.h"
#include "core/seam.h"
#include "device/clock_regs.h"

#include <stdbool.h>

#define PMU_POWER 0x5002000Cu
#define PMU_STATUS 0x50020010u
#define PMU_CORE1_DOMAIN 0x2u
#define CRU_GATES_00 0x40180080u
#define CRU_GATES_30 0x4018008Cu
#define CRU_GATES_40 0x40180090u
#define CRU_GATES_90 0x401800A4u
#define CRU_RESETS_10 0x401800C4u
#define CRU_RESETS_20 0x401800C8u
#define CRU_RESETS_30 0x401800CCu
#define MAILBOX_A2B_STATUS 0x40110004u
#define MAILBOX_B2A_ENABLE 0x40110028u
#define MAILBOX_B2A_STATUS 0x4011002Cu
#define MAILBOX_ALL_CHANNELS 0xFu
#define MAILBOX_CHANNEL_0 0x1u
#define CORE1_HOLD 0x00040004u
#define CORE1_RUN 0x00040000u
#define CORE1_CLOCK_SELECT 0xF7000000u

enum {
    MAX_CORE1_MHZ = 100,
    FAST_BUS_MHZ = 200,
    CORE1_DIVIDER_SHIFT = 12,
    MAX_DIVIDER = 8,
    REPLY_TIMEOUT_MS = 200,
    WORD_BYTES = 4,
    BITS_PER_BYTE = 8
};

typedef struct Write {
    uint32_t address;
    uint32_t value;
} Write;

__attribute__((noinline)) uint32_t core1_divider_for(uint32_t pll_mhz)
{
    uint32_t divider = 1;
    while (divider < MAX_DIVIDER && pll_mhz / divider > MAX_CORE1_MHZ) {
        divider++;
    }
    return divider;
}

static void write_then_wait(const Core1Bus *bus, uint32_t address, uint32_t value)
{
    bus->write(bus->context, address, value);
    bus->delay_ms(bus->context, CORE1_POWER_STEP_MS);
}

static void write_all(const Core1Bus *bus, const Write *writes, uint32_t count)
{
    for (uint32_t index = 0; index < count; index++) {
        write_then_wait(bus, writes[index].address, writes[index].value);
    }
}

bool core1_powered(const Core1Bus *bus)
{
    return (bus->read(bus->context, PMU_STATUS) & PMU_CORE1_DOMAIN) == 0;
}

static bool wait_for_domain(const Core1Bus *bus, bool powered)
{
    uint32_t start = bus->now_ms(bus->context);
    while (core1_powered(bus) != powered) {
        if (bus->now_ms(bus->context) - start >= CORE1_POWER_TIMEOUT_MS) {
            return false;
        }
    }
    return true;
}

static void set_domain_power(const Core1Bus *bus, bool off)
{
    uint32_t power = bus->read(bus->context, PMU_POWER) & ~PMU_CORE1_DOMAIN;
    bus->write(bus->context, PMU_POWER, off ? power | PMU_CORE1_DOMAIN : power);
}

static bool power_write(const Core1Bus *bus, uint32_t pll_mhz, uint32_t divider, uint32_t index)
{
    bool fast = divider != 0 && pll_mhz / divider >= FAST_BUS_MHZ;
    const Write writes[] = {
        {CRU_GATES_90, 0x00040000u},
        {CRU_GATES_40, 0x170F0000u},
        {CRU_GATES_30, 0x01FF0000u},
        {CRU_RESETS_30, CORE1_HOLD},
        {GRF_SPEED, fast ? BUS_SPEED_FAST : BUS_SPEED_SLOW},
        {CRU_CLOCK_SELECT, CORE1_CLOCK_SELECT | (divider - 1u) << CORE1_DIVIDER_SHIFT},
        {CRU_GATES_00, 0x00040000u},
        {CRU_RESETS_10, 0x40000000u},
        {CRU_RESETS_30, 0x00400000u},
        {CRU_RESETS_20, 0x00070000u},
        {MAILBOX_B2A_STATUS, MAILBOX_ALL_CHANNELS},
        {MAILBOX_B2A_ENABLE, MAILBOX_ALL_CHANNELS},
    };
    if (index >= sizeof writes / sizeof writes[0]) {
        return false;
    }
    bus->write(bus->context, writes[index].address, writes[index].value);
    return true;
}

bool core1_power_step(const Core1Bus *bus, uint32_t pll_mhz, uint32_t divider, uint32_t step)
{
    if (step == 0) {
        set_domain_power(bus, false);
        return true;
    }
    return power_write(bus, pll_mhz, divider, step - 1);
}

CORE_SEAM Core1Result core1_power_up(const Core1Bus *bus, uint32_t pll_mhz, uint32_t divider)
{
    set_domain_power(bus, false);
    if (!wait_for_domain(bus, true)) {
        return CORE1_NO_POWER;
    }
    for (uint32_t index = 0; power_write(bus, pll_mhz, divider, index); index++) {
        bus->delay_ms(bus->context, CORE1_POWER_STEP_MS);
    }
    return CORE1_OK;
}

CORE_SEAM void core1_warm_reset(const Core1Bus *bus, uint32_t pll_mhz, uint32_t divider)
{
    bool fast = divider != 0 && pll_mhz / divider >= FAST_BUS_MHZ;
    const Write assert_writes[] = {
        {CRU_RESETS_30, CORE1_HOLD},
        {CRU_RESETS_20, 0x00070007u},
        {CRU_RESETS_10, 0x40004000u},
        {GRF_SPEED, fast ? BUS_SPEED_FAST : BUS_SPEED_SLOW},
        {CRU_CLOCK_SELECT, CORE1_CLOCK_SELECT | (divider - 1u) << CORE1_DIVIDER_SHIFT},
    };
    for (uint32_t index = 0; index < sizeof assert_writes / sizeof assert_writes[0]; index++) {
        bus->write(bus->context, assert_writes[index].address, assert_writes[index].value);
    }
    (void)bus->read(bus->context, CRU_CLOCK_SELECT);
    const Write release_writes[] = {
        {CRU_RESETS_10, 0x40000000u},
        {CRU_RESETS_20, 0x00070000u},
        {MAILBOX_B2A_STATUS, MAILBOX_ALL_CHANNELS},
        {MAILBOX_B2A_ENABLE, MAILBOX_ALL_CHANNELS},
    };
    for (uint32_t index = 0; index < sizeof release_writes / sizeof release_writes[0]; index++) {
        bus->write(bus->context, release_writes[index].address, release_writes[index].value);
    }
}

static uint32_t image_word(const uint8_t *image, uint32_t length, uint32_t offset)
{
    uint32_t word = 0;
    for (uint32_t byte = 0; byte < WORD_BYTES && offset + byte < length; byte++) {
        word |= (uint32_t)image[offset + byte] << (BITS_PER_BYTE * byte);
    }
    return word;
}

static void copy_image(const Core1Bus *bus, const uint8_t *image, uint32_t length)
{
    for (uint32_t offset = 0; offset < length; offset += WORD_BYTES) {
        bus->write(bus->context, CORE1_CODE_BASE + offset, image_word(image, length, offset));
    }
}

static void clear_shared(const Core1Bus *bus)
{
    for (uint32_t offset = 0; offset < CORE1_SHARED_BYTES; offset += WORD_BYTES) {
        bus->write(bus->context, CORE1_SHARED_BASE + offset, 0);
    }
}

CORE_SEAM void core1_hold(const Core1Bus *bus)
{
    bus->write(bus->context, CRU_RESETS_30, CORE1_HOLD);
}

CORE_SEAM void core1_prepare(const Core1Bus *bus)
{
    clear_shared(bus);
    bus->write(bus->context, MAILBOX_B2A_STATUS, MAILBOX_ALL_CHANNELS);
    bus->write(bus->context, MAILBOX_A2B_STATUS, MAILBOX_ALL_CHANNELS);
}

Core1Result core1_load(const Core1Bus *bus, const uint8_t *image, uint32_t length)
{
    if (length > CORE1_CODE_BYTES) {
        return CORE1_TOO_BIG;
    }
    core1_hold(bus);
    copy_image(bus, image, length);
    core1_prepare(bus);
    return CORE1_OK;
}

CORE_SEAM void core1_release(const Core1Bus *bus)
{
    bus->write(bus->context, CRU_RESETS_30, CORE1_RUN);
}

CORE_SEAM Core1Result core1_reply(const Core1Bus *bus)
{
    if ((bus->read(bus->context, MAILBOX_B2A_STATUS) & MAILBOX_CHANNEL_0) == 0) {
        return CORE1_NO_REPLY;
    }
    bus->write(bus->context, MAILBOX_B2A_STATUS, MAILBOX_CHANNEL_0);
    bool ready = bus->read(bus->context, CORE1_MAILBOX_B2A_COMMAND) == CORE1_READY_COMMAND &&
                 bus->read(bus->context, CORE1_SHARED_READY) == CORE1_READY_MAGIC;
    return ready ? CORE1_OK : CORE1_BAD_REPLY;
}

CORE_SEAM Core1Result core1_run(const Core1Bus *bus, uint32_t timeout_ms)
{
    core1_release(bus);
    uint32_t start = bus->now_ms(bus->context);
    Core1Result result = core1_reply(bus);
    while (result == CORE1_NO_REPLY && bus->now_ms(bus->context) - start < timeout_ms) {
        result = core1_reply(bus);
    }
    return result;
}

Core1Result core1_start(const Core1Bus *bus, const uint8_t *image, uint32_t length)
{
    Core1Result loaded = core1_load(bus, image, length);
    return loaded == CORE1_OK ? core1_run(bus, REPLY_TIMEOUT_MS) : loaded;
}

void core1_park(const Core1Bus *bus)
{
    const Write writes[] = {
        {CRU_RESETS_30, CORE1_HOLD}, {CRU_RESETS_20, 0x00070007u}, {CRU_RESETS_10, 0x40004000u},
        {CRU_GATES_30, 0x03FF03FFu}, {CRU_GATES_40, 0x1F0F1F0Fu},  {CRU_GATES_00, 0x00040004u},
        {CRU_GATES_90, 0x00040004u},
    };
    write_all(bus, writes, sizeof writes / sizeof writes[0]);
}

CORE_SEAM Core1Result core1_stop(const Core1Bus *bus)
{
    core1_park(bus);
    bus->write(bus->context, GRF_SPEED, BUS_SPEED_SLOW);
    set_domain_power(bus, true);
    return wait_for_domain(bus, false) ? CORE1_OK : CORE1_NO_STOP;
}
