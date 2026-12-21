#pragma once

#include <stddef.h>
#include <stdint.h>

#include "device/flac_accel.h"
#include "registers.h"

static uint32_t core1_accel_read(void *context, uint32_t address)
{
    (void)context;
    return register_read(address);
}

static void core1_accel_write(void *context, uint32_t address, uint32_t value)
{
    (void)context;
    register_write(address, value);
}

static const AccelBus CORE1_ACCEL_BUS = {core1_accel_read, core1_accel_write, NULL};
