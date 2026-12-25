#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "core/deadline.h"

enum {
    MODULE_RETRY_MS = 10000
};

typedef struct ModuleRetry {
    uint32_t failed;
    uint32_t failed_ms;
} ModuleRetry;

static inline bool module_retry_waits(const ModuleRetry *retry, uint32_t module, uint32_t now_ms)
{
    return (retry->failed >> module & 1u) != 0 &&
           !deadline_elapsed(now_ms, retry->failed_ms, MODULE_RETRY_MS);
}

static inline void module_retry_note(ModuleRetry *retry, uint32_t module, bool loaded,
                                     uint32_t now_ms)
{
    uint32_t bit = 1u << module;
    retry->failed &= ~bit;
    if (!loaded) {
        retry->failed |= bit;
        retry->failed_ms = now_ms;
    }
}
