#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct FileSource {
    bool (*read)(void *context, void *bytes, uint32_t length);
    void *context;
} FileSource;
