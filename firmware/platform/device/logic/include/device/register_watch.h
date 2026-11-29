#pragma once

#include <stdint.h>

typedef struct RegisterWatch {
    uint32_t mask;
    uint32_t last;
    uint32_t toggled;
    uint32_t changes;
} RegisterWatch;

static inline RegisterWatch register_watch_start(uint32_t mask, uint32_t value)
{
    return (RegisterWatch){.mask = mask, .last = value & mask};
}

static inline void register_watch_take(RegisterWatch *watch, uint32_t value)
{
    uint32_t changed = (value & watch->mask) ^ watch->last;
    if (changed != 0) {
        watch->changes++;
        watch->toggled |= changed;
        watch->last ^= changed;
    }
}
