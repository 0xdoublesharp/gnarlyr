#include "gfx/font.h"

#include <stdbool.h>
#include <stddef.h>

#include "core/i18n.h"
#include "gfx/font_pack.h"

enum {
    LEVELS_PER_BYTE = 2,
    HIGH_NIBBLE_SHIFT = 4,
    NIBBLE_MASK = 0x0F,
    BASE_FACES = 7,
    CHINESE_FACES = 7,
    JAPANESE_FACES = 14,
    SYMBOL_FACE = 21,
    EXTRA_FACES = FONT_PACK_IMAGE_FACES,
    CJK_FIRST = 0x2E80,
    ALPHABET = 26,
    MATH_LETTERS = 13 * 2 * ALPHABET,
    MATH_DIGITS_FIRST = 0x3CE,
    MATH_DIGITS = 5 * 10
};

uint32_t font_glyph_codepoint(uint32_t codepoint)
{
    uint32_t emoji = codepoint - FONT_EMOJI_FIRST;
    if (emoji < FONT_EMOJI_COUNT) {
        return codepoint == FONT_SPEAKER_CODEPOINT ? FONT_SPEAKER_ALIAS : emoji + FONT_EMOJI_ALIAS;
    }
    return codepoint / FONT_MATH_COUNT == FONT_MATH_FIRST / FONT_MATH_COUNT
               ? codepoint - FONT_MATH_FIRST + FONT_MATH_ALIAS
               : codepoint;
}

static const Glyph *search(const Font *font, uint32_t codepoint)
{
    int low = 0;
    int high = (int)font->glyph_count - 1;
    while (low <= high) {
        int middle = low + (high - low) / 2;
        uint32_t found = font->glyphs[middle].codepoint;
        if (found == codepoint) {
            return &font->glyphs[middle];
        }
        if (found < codepoint) {
            low = middle + 1;
        } else {
            high = middle - 1;
        }
    }
    return NULL;
}

static const Glyph *language_face_glyph(uint32_t face, uint32_t codepoint)
{
    const char *language = i18n_code();
    bool japanese =
        language[0] == 'j' && language[1] == 'a' && (language[2] == '\0' || language[2] == '-');
    const Glyph *glyph =
        font_pack_find(face + (japanese ? JAPANESE_FACES : CHINESE_FACES), codepoint);
    if (glyph == NULL) {
        glyph = font_pack_find(face + (japanese ? CHINESE_FACES : JAPANESE_FACES), codepoint);
    }
    return glyph;
}

static bool only_in_fallback_faces(uint32_t face, uint32_t codepoint)
{
    return face < BASE_FACES && codepoint >= CJK_FIRST && codepoint < FONT_SPEAKER_ALIAS;
}

/* No built-in face has letters from Armenian to Greek Extended, of Korean, or of Arabic as it is
   joined, so without the Music fonts each one would read the built-in faces in vain. */
static bool only_in_music_fonts(uint32_t codepoint)
{
    return codepoint - 0x0530u < 0x1AD0u ||
           (codepoint - 0xA000u < 0x5EFFu && codepoint >> 12 != 0xEu && codepoint >> 4 != 0xFE0u);
}

static const Glyph *pack_glyph(uint32_t face, uint32_t codepoint)
{
    const Glyph *glyph =
        only_in_fallback_faces(face, codepoint) ? NULL : font_pack_find(face, codepoint);
    if (glyph == NULL && face < BASE_FACES) {
        glyph = font_pack_find(face + EXTRA_FACES, codepoint);
        if (glyph == NULL && only_in_music_fonts(codepoint)) {
            return NULL;
        }
        if (glyph == NULL) {
            glyph = language_face_glyph(face, codepoint);
        }
        if (glyph == NULL) {
            glyph = font_pack_find(SYMBOL_FACE, codepoint);
        }
    }
    return glyph;
}

static uint32_t plain_letter(uint32_t code)
{
    uint32_t index = code - FONT_MATH_ALIAS;
    if (index < MATH_LETTERS) {
        index %= 2 * ALPHABET;
        return index < ALPHABET ? 'A' + index : 'a' + index - ALPHABET;
    }
    index -= MATH_DIGITS_FIRST;
    return index < MATH_DIGITS ? '0' + index % 10 : FONT_FALLBACK_CODEPOINT;
}

const Glyph *font_find_glyph(const Font *font, uint32_t codepoint)
{
    codepoint = font_glyph_codepoint(codepoint);
    if (font->glyph_count != 0) {
        uint32_t index = codepoint - font->glyphs[0].codepoint;
        if (index < font->glyph_count && font->glyphs[index].codepoint == codepoint) {
            return &font->glyphs[index];
        }
    }
    const Glyph *glyph = search(font, codepoint);
    if (glyph == NULL && font->pack_face != 0) {
        glyph = pack_glyph(font->pack_face - 1u, codepoint);
    }
    if (glyph != NULL || codepoint == FONT_FALLBACK_CODEPOINT) {
        return glyph;
    }
    return font_find_glyph(font, plain_letter(codepoint));
}

const uint8_t *font_glyph_bitmap(const Font *font, const Glyph *glyph)
{
    const uint8_t *packed = font_pack_bitmap(glyph);
    return packed != NULL ? packed : font->bitmap + glyph->bitmap_offset;
}

uint8_t font_glyph_level(const Font *font, const Glyph *glyph, int x, int y)
{
    return font_bitmap_level(font_glyph_bitmap(font, glyph), glyph, x, y);
}

uint8_t font_bitmap_level(const uint8_t *bitmap, const Glyph *glyph, int x, int y)
{
    int index = y * glyph->width + x;
    uint8_t packed = bitmap[index / LEVELS_PER_BYTE];
    bool high_nibble = index % LEVELS_PER_BYTE == 0;
    return (uint8_t)(high_nibble ? packed >> HIGH_NIBBLE_SHIFT : packed & NIBBLE_MASK);
}

int font_line_height(const Font *font)
{
    return font->ascent + font->descent;
}
