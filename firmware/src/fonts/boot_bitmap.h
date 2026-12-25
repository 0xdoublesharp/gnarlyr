#pragma once

#include <stdint.h>

#include "gfx/font.h"

#ifdef __ELF__
#define GLYPH_RAM __attribute__((section(".glyph_ram"), aligned(4)))
#else
#define GLYPH_RAM
#endif

enum {
    BOOT_FIRST_CODEPOINT = 32,
    BOOT_METRICS_PER_GLYPH = 5
};

_Static_assert(sizeof(Glyph) == 10, "font_build.py reserves ten bytes for each glyph");

typedef struct BootGlyphs {
    const uint16_t *others;
    unsigned other_count;
    unsigned bitmap_size;
} BootGlyphs;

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

static inline void boot_glyphs_decode(Glyph *glyphs, unsigned count, const uint8_t *source,
                                      BootGlyphs set)
{
    uint8_t *metrics = (uint8_t *)glyphs;
    boot_bitmap_decode(metrics, count * BOOT_METRICS_PER_GLYPH, source);
    unsigned run = count - set.other_count;
    unsigned offset = set.bitmap_size;
    for (unsigned at = count; at-- > 0;) {
        const uint8_t *from = metrics + at * BOOT_METRICS_PER_GLYPH;
        Glyph glyph = {.width = from[0],
                       .height = from[1],
                       .left = (int8_t)from[2],
                       .top = (int8_t)from[3],
                       .advance = from[4]};
        offset -= (glyph.width * glyph.height + 1u) / 2;
        glyph.bitmap_offset = (uint16_t)offset;
        glyph.codepoint = at < run ? (uint16_t)(BOOT_FIRST_CODEPOINT + at) : set.others[at - run];
        glyphs[at] = glyph;
    }
}
