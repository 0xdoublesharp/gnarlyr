#pragma once

#include <stdint.h>

static inline void boot_bitmap_decode(uint8_t *out, unsigned length, const uint8_t *source)
{
    unsigned bit = 0;
    for (unsigned at = 0; at < 2 * length;) {
        uint32_t token;
        __builtin_memcpy(&token, source + bit / 8, sizeof token);
        token >>= bit % 8;
        unsigned level = (token & 1u) ? (token >> 1) & 15u : 0;
        unsigned count = 1;
        unsigned distance = 0;
        bit += (token & 1u) ? 5u : 1u;
        if ((token & 31u) == 1u) {
            unsigned wide = token & 32u;
            distance = 1 + ((token >> 6) & (wide ? 8191u : 63u));
            count = 3 + ((token >> (wide ? 19 : 12)) & (wide ? 31u : 7u));
            bit += wide ? 19u : 10u;
        }
        for (; count > 0; count--, at++) {
            if (distance) {
                unsigned from = at - distance;
                level = (out[from / 2] >> ((from & 1u) ? 0 : 4)) & 15u;
            }
            uint8_t *byte = &out[at / 2];
            *byte = (uint8_t)((at & 1u) ? *byte | level : level << 4);
        }
    }
}
