#include "device/watchdog.h"

enum {
    TOP_BASE_BITS = 16
};

_Static_assert(TOP_BASE_BITS + WATCHDOG_TOP_MAX < 32, "Watchdog ticks must fit in 32 bits");

__attribute__((noinline)) uint32_t watchdog_top_for(uint32_t pclk_hz)
{
    for (uint32_t top = 0; top < WATCHDOG_TOP_MAX; top++) {
        uint32_t ticks = UINT32_C(1) << (TOP_BASE_BITS + top);
        if (pclk_hz <= ticks / WATCHDOG_MIN_SECONDS) {
            return top;
        }
    }
    return WATCHDOG_TOP_MAX;
}
