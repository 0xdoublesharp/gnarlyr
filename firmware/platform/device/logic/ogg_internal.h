#pragma once

#include <stdbool.h>
#include <stdint.h>

static inline bool ogg_signed_as(const uint8_t *bytes, const char *signature)
{
    for (uint32_t index = 0; signature[index] != '\0'; index++) {
        if (bytes[index] != (uint8_t)signature[index]) {
            return false;
        }
    }
    return true;
}
