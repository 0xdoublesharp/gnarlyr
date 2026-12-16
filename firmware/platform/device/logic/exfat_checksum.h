#pragma once

#include <stdbool.h>
#include <stdint.h>

static inline uint16_t exfat_checksum_entry(uint16_t checksum, const uint8_t *entry, bool primary)
{
    for (uint32_t index = 0; index < 32; index++) {
        if (!primary || (index != 2 && index != 3)) {
            checksum = (uint16_t)((checksum >> 1) + ((uint32_t)checksum << 15) + entry[index]);
        }
    }
    return checksum;
}
