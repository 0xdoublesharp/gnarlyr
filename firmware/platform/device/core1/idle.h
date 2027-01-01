#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "device/core1_control.h"
#include "device/core1_stream.h"
#include "registers.h"

static inline void core1_signal_ready(void)
{
    register_write(CORE1_SHARED_READY, CORE1_READY_MAGIC);
    __asm__ volatile("dsb" ::: "memory");
    register_write(CORE1_MAILBOX_B2A_COMMAND, CORE1_READY_COMMAND);
    register_write(CORE1_MAILBOX_B2A_DATA, 0);
}

static inline bool core1_ready_for_stream(void)
{
    core1_signal_ready();
    return register_read(CORE1_SHARED_COMMAND) == CORE1_COMMAND_STREAM;
}

void core1_idle_start(void);
void core1_idle(const Core1Stream *stream);
void core1_request_clock(uint32_t mhz);
void core1_serve(Core1Stream *stream);
