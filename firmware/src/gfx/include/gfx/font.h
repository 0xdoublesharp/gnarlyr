#pragma once

#include <stdint.h>

typedef struct Glyph {
    uint16_t codepoint;
    uint16_t bitmap_offset;
    uint8_t width;
    uint8_t height;
    int8_t left;
    int8_t top;
    uint8_t advance;
} Glyph;

typedef struct Font {
    const Glyph *glyphs;
    const uint8_t *bitmap;
    uint16_t glyph_count;
    uint16_t bitmap_size;
    uint8_t ascent;
    uint8_t descent;
    uint8_t pack_face;
} Font;

enum {
    FONT_FALLBACK_CODEPOINT = '?',
    FONT_SPEAKER_CODEPOINT = 0x1F508u,
    FONT_SPEAKER_ALIAS = 0xE001u,
    FONT_EMOJI_FIRST = 0x1F000u,
    FONT_EMOJI_COUNT = 0xB00u,
    FONT_EMOJI_ALIAS = 0xE300u,
    FONT_MATH_FIRST = 0x1D400u,
    FONT_MATH_COUNT = 0x400u,
    FONT_MATH_ALIAS = 0xF200u
};

uint32_t font_glyph_codepoint(uint32_t codepoint);
const Glyph *font_find_glyph(const Font *font, uint32_t codepoint);
const uint8_t *font_glyph_bitmap(const Font *font, const Glyph *glyph);
uint8_t font_bitmap_level(const uint8_t *bitmap, const Glyph *glyph, int x, int y);
uint8_t font_glyph_level(const Font *font, const Glyph *glyph, int x, int y);
int font_line_height(const Font *font);
