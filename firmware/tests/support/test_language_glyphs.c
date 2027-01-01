#include "test_language_glyphs.h"

#include <string.h>

#include "fonts/fonts.h"
#include "gfx/font_pack.h"
#include "test_glyph_face.h"

/* Stands in for the Music fonts, which no build has: every letter the built-in faces lack is
   blank but as wide as in Noto Sans and Inter, so that a text measures as it does on a player. */
enum {
    FIRST = 0x01A0,
    END = 0xFFF0,
    SECTOR = FONT_PACK_SECTOR_BYTES,
    PER_SECTOR = FONT_PACK_ENTRIES_PER_SECTOR,
    ADVANCE_FIELD = 6,
    MEASURED_SIZE = 26,
    VIETNAMESE_FIRST = 0x1EA0,
    FILE_BYTES = 8 << 20
};

typedef struct MeasuredRange {
    uint32_t first;
    uint32_t count;
    const uint8_t *advances;
} MeasuredRange;

static const uint8_t HEBREW[] = {15, 15, 11, 13, 15, 8,  8,  15, 15, 8,  13, 14, 13, 15,
                                 15, 8,  9,  16, 14, 15, 15, 13, 13, 15, 13, 18, 16};
static const uint8_t THAI[] = {15, 17, 17, 16, 16, 17, 12, 14, 17, 17, 18, 21, 22, 16, 16, 14,
                               20, 21, 23, 16, 16, 15, 17, 14, 17, 16, 16, 16, 16, 18, 18, 16,
                               15, 15, 13, 15, 15, 16, 14, 15, 17, 15, 17, 18, 15, 15, 13, 12,
                               0,  13, 13, 0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  18, 8,
                               15, 12, 13, 13, 13, 13, 0,  0,  0,  0,  0,  0,  0,  0};
static const uint8_t ARABIC_FORMS[] = {
    14, 6,  7,  6,  7,  12, 12, 6,  7,  19, 21, 7,  6,  6,  7,  20, 20, 7,  6,  13, 12,
    20, 20, 7,  6,  20, 20, 7,  6,  14, 17, 17, 17, 14, 17, 17, 17, 14, 17, 17, 17, 11,
    12, 11, 12, 11, 11, 11, 11, 31, 31, 20, 20, 31, 31, 20, 20, 34, 34, 21, 21, 34, 34,
    21, 21, 22, 22, 19, 19, 22, 22, 19, 19, 15, 14, 15, 14, 15, 14, 15, 14, 25, 23, 12,
    12, 21, 21, 12, 12, 20, 19, 11, 14, 17, 18, 7,  6,  15, 17, 12, 14, 18, 19, 7,  6,
    13, 12, 18, 11, 12, 12, 19, 21, 19, 21, 7,  6,  14, 16, 14, 16, 14, 16, 14, 16};
static const uint8_t ARABIC_MARKS[] = {7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, 14};
static const MeasuredRange MEASURED[] = {
    {0x05D0, sizeof HEBREW, HEBREW},
    {0x060C, sizeof ARABIC_MARKS, ARABIC_MARKS},
    {0x0E01, sizeof THAI, THAI},
    {0xFE80, sizeof ARABIC_FORMS, ARABIC_FORMS},
};
static const char VIETNAMESE[] =
    "AaAaAaAaAaAaAaAaAaAaAaAaEeEeEeEeEeEeEeEeIiIiOoOoOoOoOoOoOoOoOoOoOoOo"
    "UuUuUuUuUuUuUuYyYyYyYy";
static const struct {
    const Font *latin;
    uint32_t size;
} FACES[FONT_PACK_EXTRA_FACES] = {
    {&FONT_INTER_REGULAR_16, 16},  {&FONT_INTER_REGULAR_22, 22},  {&FONT_INTER_SEMIBOLD_22, 22},
    {&FONT_INTER_REGULAR_18, 18},  {&FONT_INTER_SEMIBOLD_18, 18}, {&FONT_INTER_REGULAR_26, 26},
    {&FONT_INTER_SEMIBOLD_26, 26},
};
static uint8_t file[FILE_BYTES];
static uint32_t file_size;

static uint32_t base_letter(uint32_t codepoint)
{
    uint32_t index = codepoint - VIETNAMESE_FIRST;
    if (index < sizeof VIETNAMESE - 1) {
        return (uint32_t)VIETNAMESE[index];
    }
    return codepoint == 0x01A0   ? 'O'
           : codepoint == 0x01A1 ? 'o'
           : codepoint == 0x01AF ? 'U'
           : codepoint == 0x01B0 ? 'u'
                                 : 0;
}

static uint32_t advance_of(uint32_t face, uint32_t codepoint)
{
    uint32_t size = FACES[face].size;
    uint32_t letter = base_letter(codepoint);
    if (letter != 0) {
        return font_find_glyph(FACES[face].latin, letter)->advance;
    }
    for (size_t index = 0; index < sizeof MEASURED / sizeof MEASURED[0]; index++) {
        const MeasuredRange *range = &MEASURED[index];
        if (codepoint - range->first < range->count) {
            uint32_t advance = range->advances[codepoint - range->first];
            return (advance * size + MEASURED_SIZE - 1) / MEASURED_SIZE;
        }
    }
    return size;
}

static void set_advances(uint8_t *out, uint32_t face, TestGlyphFace shape)
{
    uint32_t index = 1 + test_glyph_face_roots(shape);
    for (uint32_t glyph = 0; glyph < shape.count; glyph++) {
        uint32_t sector = index + glyph / PER_SECTOR;
        uint8_t *entry =
            out + sector * SECTOR + (glyph % PER_SECTOR) * FONT_PACK_ENTRY_BYTES + ADVANCE_FIELD;
        *entry = (uint8_t)advance_of(face, test_glyph_face_codepoint(shape, glyph));
    }
    for (uint32_t sector = 0; sector < test_glyph_face_index_sectors(shape); sector++) {
        test_glyph_face_seal_sector(out, index + sector);
    }
}

static bool read_file(void *context, uint32_t face, uint32_t offset, void *buffer, uint32_t length)
{
    (void)context;
    (void)face;
    if (offset > file_size || length > file_size - offset) {
        return false;
    }
    memcpy(buffer, file + offset, length);
    return true;
}

bool test_language_glyphs_attach(void)
{
    TestExtraFont font = {.languages = NULL};
    for (uint32_t face = 0; face < FONT_PACK_EXTRA_FACES; face++) {
        font.faces[face] = (TestGlyphFace){END - FIRST, FIRST, 1, 1, 1};
    }
    file_size = test_extra_font_build(file, sizeof file, &font);
    for (uint32_t face = 0; face < FONT_PACK_EXTRA_FACES; face++) {
        set_advances(file + test_extra_font_face_offset(file, face), face, font.faces[face]);
    }
    return font_pack_attach_extra((FontPackReader){read_file, NULL}, file_size);
}
