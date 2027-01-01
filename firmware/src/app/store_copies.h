#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Where the second copy starts, and whether the first one could not be read. */
static inline uint32_t store_copies_place(uint32_t second, bool first_damaged)
{
    return second | (uint32_t)first_damaged << 31;
}

bool store_copies_write(const char *path, uint32_t place, const uint8_t *bytes, uint32_t length);
