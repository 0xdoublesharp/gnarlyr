#pragma once

#include <stdint.h>

static inline void boot_bitmap_decode(uint8_t *out, unsigned length, const uint8_t *source)
{
    unsigned flags = 0;
    for (unsigned at = 0; at < length; flags >>= 1) {
        if (flags < 2) {
            flags = 256u | *source++;
        }
        unsigned value = *source++;
        if ((flags & 1u) == 0) {
            out[at++] = (uint8_t)value;
        } else {
            value |= (unsigned)*source++ << 8;
            unsigned from = at - (value & 4095u) - 1;
            for (unsigned count = (value >> 12) + 3u; count > 0; --count) {
                out[at++] = out[from++];
            }
        }
    }
}
