#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct StoreCopies {
    const char *path;
    uint16_t second;
    bool first_damaged;
} StoreCopies;

bool store_copies_write(StoreCopies copies, const uint8_t *bytes, uint32_t length);
