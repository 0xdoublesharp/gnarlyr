#include "eq_pipe.h"

#include <stdint.h>

#include "device/clock_regs.h"
#include "device/core1_control.h"
#include "device/core1_pace.h"
#include "device/eq_pipe.h"
#include "registers.h"

#define SYSTICK_ENABLE_INTERRUPT_CORE_CLOCK 0x7u
#define UNDIVIDED_CLOCK 0x70000000u

enum {
    WAKE_US = 500
};

_Static_assert(sizeof(EqPipeControl) <= CORE1_SHARED_BYTES - 0x100, "the control block fits");
_Static_assert(EQ_PIPE_RING_WORDS * sizeof(uint32_t) <= CORE1_STREAM_RING_BYTES,
               "the pipe fits its ring");

static bool running;

bool core1_eq_pipe_tick(void)
{
    return running;
}

void core1_run_eq_pipe(void)
{
    running = true;
    register_write(CRU_CLOCK_SELECT, UNDIVIDED_CLOCK);
    __asm__ volatile("dsb\n\tisb" ::: "memory");
    register_write(SYSTICK_RELOAD, CORE1_PACE_PLL_MHZ * WAKE_US - 1u);
    register_write(SYSTICK_CURRENT, 0);
    register_write(SYSTICK_CTRL, SYSTICK_ENABLE_INTERRUPT_CORE_CLOCK);
    __asm__ volatile("cpsie i" ::: "memory");
    for (;;) {
        eq_pipe_work((EqPipeControl *)(uintptr_t)CORE1_STREAM_CONTROL,
                     (uint32_t *)(uintptr_t)CORE1_STREAM_RING);
        __asm__ volatile("wfi" ::: "memory");
    }
}
