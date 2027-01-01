#pragma once

#include <stdint.h>

#define EXTENSION_MODULE_NUMBER 8u
#define EXTENSION2_MODULE_NUMBER 27u

typedef struct ExtensionModuleHead {
    uint32_t magic;
    const void *debug;
} ExtensionModuleHead;
