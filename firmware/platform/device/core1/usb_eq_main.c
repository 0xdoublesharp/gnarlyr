#include "usb_eq.h"

#include <stdint.h>

#include "device/clock_regs.h"
#include "device/core1_control.h"
#include "device/core1_pace.h"
#include "device/usb_eq_control.h"
#include "registers.h"

#define SYSTICK_ENABLE_INTERRUPT_CORE_CLOCK 0x7u
#define DIVIDER_WRITE 0x70000000u
#define DIVIDER_SHIFT 12

enum {
    TICK_US = 500
};

_Static_assert(sizeof(UsbEqControl) <= CORE1_SHARED_BYTES - 0x100, "the control block fits");
_Static_assert(USB_EQ_RING_FRAMES * 8 <= CORE1_STREAM_RING_BYTES, "the stream fits its ring");

static UsbEqEngine engine;
static bool running;

static void use_divider(uint32_t divider)
{
    uint32_t primask;
    __asm__ volatile("mrs %0, primask\n\tcpsid i" : "=r"(primask)::"memory");
    register_write(CRU_CLOCK_SELECT, DIVIDER_WRITE | (divider - 1u) << DIVIDER_SHIFT);
    __asm__ volatile("dsb\n\tisb" ::: "memory");
    register_write(SYSTICK_RELOAD, CORE1_PACE_PLL_MHZ / divider * TICK_US - 1u);
    register_write(SYSTICK_CURRENT, 0);
    __asm__ volatile("msr primask, %0" ::"r"(primask) : "memory");
}

bool core1_usb_eq_tick(void)
{
    if (running) {
        usb_eq_engine_tick(&engine);
    }
    return running;
}

static void follow_curves(void)
{
    if (*(volatile uint32_t *)&engine.control->sequence == engine.control->planned) {
        return;
    }
    use_divider(1);
    while (usb_eq_engine_plan(&engine)) {
    }
    while (engine.filter.changing) {
        __asm__ volatile("wfi" ::: "memory");
    }
    use_divider(usb_eq_engine_divider(&engine));
}

void core1_run_usb_eq(void)
{
    engine.control = (volatile UsbEqControl *)(uintptr_t)CORE1_STREAM_CONTROL;
    engine.ring = (uint32_t *)(uintptr_t)CORE1_STREAM_RING;
    running = true;
    use_divider(1);
    register_write(SYSTICK_CTRL, SYSTICK_ENABLE_INTERRUPT_CORE_CLOCK);
    __asm__ volatile("cpsie i" ::: "memory");
    for (;;) {
        follow_curves();
        __asm__ volatile("wfi" ::: "memory");
    }
}
