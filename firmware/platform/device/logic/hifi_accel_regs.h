#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "device/flac_accel.h"

#define HIFI_CRU_GATES_3 0x4018008Cu
#define HIFI_ACCEL_GATE (1u << 9)
#define HIFI_ACCEL_CONFIG (FLAC_ACCEL_BASE + 0x00u)
#define HIFI_ACCEL_CONTROL (FLAC_ACCEL_BASE + 0x04u)
#define HIFI_ACCEL_STATUS (FLAC_ACCEL_BASE + 0x08u)
#define HIFI_ACCEL_JOB (FLAC_ACCEL_BASE + 0x0Cu)
#define HIFI_ACCEL_MODE (FLAC_ACCEL_BASE + 0x10u)
#define HIFI_ACCEL_INPUT (FLAC_ACCEL_BASE + 0x40u)
#define HIFI_ACCEL_OUTPUT (FLAC_ACCEL_BASE + 0xA0u)
#define HIFI_CONTROL_RUN (1u << 15)
#define HIFI_STATUS_DONE (1u << 15)
#define HIFI_JOB_START 3u

#define HIFI_DMAC_CHANNEL_STRIDE 0x58u
#define HIFI_DMAC_SAR 0x00u
#define HIFI_DMAC_DAR 0x08u
#define HIFI_DMAC_LLP 0x10u
#define HIFI_DMAC_CTL_LOW 0x18u
#define HIFI_DMAC_CTL_HIGH 0x1Cu
#define HIFI_DMAC_CFG_LOW 0x40u
#define HIFI_DMAC_CFG_HIGH 0x44u
#define HIFI_DMAC_RAW_TFR (FLAC_ACCEL_DMAC + 0x2C0u)
#define HIFI_DMAC_RAW_ERROR (FLAC_ACCEL_DMAC + 0x2E0u)
#define HIFI_DMAC_CLEAR_TFR (FLAC_ACCEL_DMAC + 0x338u)
#define HIFI_DMAC_CLEAR_BLOCK (FLAC_ACCEL_DMAC + 0x340u)
#define HIFI_DMAC_CLEAR_SOURCE (FLAC_ACCEL_DMAC + 0x348u)
#define HIFI_DMAC_CLEAR_DESTINATION (FLAC_ACCEL_DMAC + 0x350u)
#define HIFI_DMAC_CLEAR_ERROR (FLAC_ACCEL_DMAC + 0x358u)
#define HIFI_DMAC_CONFIG (FLAC_ACCEL_DMAC + 0x398u)
#define HIFI_DMAC_ENABLE (FLAC_ACCEL_DMAC + 0x3A0u)
#define HIFI_DMAC_INPUT_CTL_LOW 0x02109125u
#define HIFI_DMAC_OUTPUT_CTL_LOW 0x00A09425u
#define HIFI_DMAC_INPUT_CFG_LOW 0x00000800u
#define HIFI_DMAC_INPUT_CFG_HIGH 0x00000807u
#define HIFI_DMAC_OUTPUT_CFG_LOW 0x00000400u
#define HIFI_DMAC_OUTPUT_CFG_HIGH 0x00000007u

enum {
    HIFI_DMAC_OUTPUT_CHANNEL = 0,
    HIFI_DMAC_INPUT_CHANNEL = 1,
    HIFI_DMAC_BOTH_CHANNELS = 3,
    HIFI_DMAC_INPUT_ON = 0x202,
    HIFI_DMAC_OUTPUT_ON = 0x101,
    HIFI_DMAC_BOTH_OFF = 0x300,
    HIFI_JOB_LENGTH_SHIFT = 15,
    HIFI_SETTLE_READS = 4000,
    HIFI_POLL_LIMIT = 400000
};

/* Write these while HIFI_ACCEL_JOB selects the function that needs them: the APE filters don't see
   what was written for FLAC. */
static inline void hifi_accel_set_up(const AccelBus *bus)
{
    bus->write(bus->context, HIFI_ACCEL_MODE, 3u);
    bus->write(bus->context, HIFI_ACCEL_CONFIG, 0x01080108u);
    bus->write(bus->context, HIFI_ACCEL_CONTROL, 0x00830083u);
}

static inline void hifi_accel_settle(const AccelBus *bus)
{
    for (int index = 0; index < HIFI_SETTLE_READS; index++) {
        (void)bus->read(bus->context, HIFI_ACCEL_STATUS);
    }
}

static inline bool hifi_accel_clock_available(const AccelBus *bus)
{
    bus->write(bus->context, HIFI_CRU_GATES_3, HIFI_ACCEL_GATE << 16);
    bus->write(bus->context, HIFI_CRU_GATES_3, HIFI_ACCEL_GATE);
    return (bus->read(bus->context, HIFI_CRU_GATES_3) & HIFI_ACCEL_GATE) == 0;
}
