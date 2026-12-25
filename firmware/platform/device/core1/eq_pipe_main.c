#include "eq_pipe.h"

#include <stdint.h>

#include "device/clock_regs.h"
#include "device/core1_control.h"
#include "device/core1_pace.h"
#include "device/eq_pipe.h"
#include "registers.h"

#define SYSTICK_ENABLE_INTERRUPT_CORE_CLOCK 0x7u
#define DIVIDER_WRITE 0x70000000u
#define DIVIDER_SHIFT 12

enum {
    WAKE_US = 500,
    WORK_DIVIDER = 1,
    REST_DIVIDER = 8
};

_Static_assert(sizeof(EqPipeControl) <= CORE1_SHARED_BYTES - 0x100, "the control block fits");
_Static_assert(EQ_PIPE_RING_WORDS * sizeof(uint32_t) <= CORE1_STREAM_RING_BYTES,
               "the pipe fits its ring");

static bool running;

bool core1_eq_pipe_tick(void)
{
    return running;
}

static void use_divider(uint32_t divider)
{
    uint32_t primask;
    __asm__ volatile("mrs %0, primask\n\tcpsid i" : "=r"(primask)::"memory");
    register_write(CRU_CLOCK_SELECT, DIVIDER_WRITE | (divider - 1u) << DIVIDER_SHIFT);
    __asm__ volatile("dsb\n\tisb" ::: "memory");
    register_write(SYSTICK_RELOAD, CORE1_PACE_PLL_MHZ / divider * WAKE_US - 1u);
    register_write(SYSTICK_CURRENT, 0);
    __asm__ volatile("msr primask, %0" ::"r"(primask) : "memory");
}

// Runs at full clock only while music waits, so a pause or a caught-up pipe rests at 25 MHz.
void core1_run_eq_pipe(void)
{
    EqPipeControl *control = (EqPipeControl *)(uintptr_t)CORE1_STREAM_CONTROL;
    running = true;
    use_divider(REST_DIVIDER);
    register_write(SYSTICK_CTRL, SYSTICK_ENABLE_INTERRUPT_CORE_CLOCK);
    __asm__ volatile("cpsie i" ::: "memory");
    for (;;) {
        if (control->written != control->done) {
            use_divider(WORK_DIVIDER);
            eq_pipe_work(control, (uint32_t *)(uintptr_t)CORE1_STREAM_RING);
            use_divider(REST_DIVIDER);
        }
        __asm__ volatile("wfi" ::: "memory");
    }
}
