#include <string.h>

#include "check.h"
#include "fonts/fonts.h"

extern const Font PACKED_INTER_REGULAR_16;

static void the_unpacked_built_in_font_has_the_same_pixels_and_metrics(void)
{
    const Font *plain = &FONT_INTER_REGULAR_16;
    const Font *packed = &PACKED_INTER_REGULAR_16;
    fonts_prepare();
    CHECK_EQUAL(plain->glyph_count, packed->glyph_count);
    CHECK_EQUAL(plain->bitmap_size, packed->bitmap_size);
    CHECK_EQUAL(0, memcmp(packed->bitmap, plain->bitmap, plain->bitmap_size));
    for (int at = 0; at < plain->glyph_count; at++) {
        const Glyph *want = &plain->glyphs[at];
        const Glyph *got = &packed->glyphs[at];
        CHECK_EQUAL(want->codepoint, got->codepoint);
        CHECK_EQUAL(want->bitmap_offset, got->bitmap_offset);
        CHECK_EQUAL(want->width, got->width);
        CHECK_EQUAL(want->height, got->height);
        CHECK_EQUAL(want->left, got->left);
        CHECK_EQUAL(want->top, got->top);
        CHECK_EQUAL(want->advance, got->advance);
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(the_unpacked_built_in_font_has_the_same_pixels_and_metrics),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
