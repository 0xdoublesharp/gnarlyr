#include "check.h"
#include "gfx/text.h"
#include "gfx/text_bidi.h"

#include <stdio.h>
#include <string.h>

static void check_codepoints(const uint32_t *expected, size_t expected_count,
                             const uint32_t *actual, size_t actual_count)
{
    CHECK_EQUAL(expected_count, actual_count);
    for (size_t i = 0; i < expected_count && i < actual_count; i++) {
        CHECK_EQUAL(expected[i], actual[i]);
    }
}

static void ltr_bypass_skips_non_rtl_scripts_and_detects_rtl_ranges(void)
{
    CHECK(!text_bidi_has_rtl(NULL, 10));
    CHECK(!text_bidi_has_rtl("", 0));
    CHECK(!text_bidi_has_rtl("Hello, World! 123", 17));
    CHECK(!text_bidi_has_rtl("Caf\xC3\xA9 \xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82", 19));
    CHECK(!text_bidi_has_rtl("\xE0\xB8\x81\xE0\xBA\x81\xE1\x83\x90\xE1\x88\x80", 12));
    CHECK(!text_bidi_has_rtl("\xE4\xB8\xAD\xE6\x96\x87\xEF\xBC\x81\xEF\xBF\xBD", 12));
    CHECK(!text_bidi_has_rtl("\xF0\x9F\x8E\xB5 Track", 10));

    CHECK(text_bidi_has_rtl("\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D", 8));
    CHECK(text_bidi_has_rtl("Track \xD8\xB3\xD9\x84\xD8\xA7\xD9\x85", 14));
    CHECK(text_bidi_has_rtl("\xEF\xBB\xBB", 3));
    CHECK(text_bidi_has_rtl("\xEF\xAD\x96", 3));
    CHECK(text_bidi_has_rtl("\xE0\xA0\x80", 3));
    CHECK(!text_bidi_has_rtl("A\0\xD7\xA9", 4));
    CHECK(!text_bidi_has_rtl("\xEF", 1));
}

static void first_strong_direction_detects_rtl_ltr_and_neutral_fallbacks(void)
{
    const char *hebrew = "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D";
    const char *arabic = "\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85";
    CHECK(text_bidi_is_rtl(hebrew, strlen(hebrew), false));
    CHECK(text_bidi_is_rtl(arabic, strlen(arabic), false));
    CHECK(!text_bidi_is_rtl("Hello", 5, true));
    CHECK(text_bidi_is_rtl("123 - \xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D", 14, false));
    CHECK(!text_bidi_is_rtl("123 - Track", 11, true));
    CHECK(text_bidi_is_rtl("\xC2\xAB\xD9\x85\xD8\xB1\xD8\xAD\xD8\xA8\xD8\xA7\xC2\xBB", 14, false));
    CHECK(text_bidi_is_rtl("\xF0\x9F\x8E\xB5 \xD8\xB3\xD9\x84\xD8\xA7\xD9\x85", 13, false));
    CHECK(!text_bidi_is_rtl("Hello \xD8\xB3\xD9\x84\xD8\xA7\xD9\x85", 14, true));
    CHECK(text_bidi_is_rtl("\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85 Hello", 14, false));

    CHECK(!text_bidi_is_rtl("01:23", 5, false));
    CHECK(text_bidi_is_rtl("01:23", 5, true));
    CHECK(!text_bidi_is_rtl("\xD9\xA1\xD9\xA2\xD9\xA3", 6, false));
    CHECK(text_bidi_is_rtl("\xD9\xA1\xD9\xA2\xD9\xA3", 6, true));
    CHECK(!text_bidi_is_rtl(NULL, 0, false));
    CHECK(text_bidi_is_rtl(NULL, 0, true));
    CHECK(text_bidi_is_rtl("", 0, true));
}

static void hebrew_reorders_words_mixed_english_numbers_and_brackets(void)
{
    uint32_t out[TEXT_BIDI_MAX];

    const char *phrase = "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D \xD7\xA2\xD7\x95\xD7\x9C\xD7\x9D";
    static const uint32_t phrase_expected[] = {0x05DD, 0x05DC, 0x05D5, 0x05E2, ' ',
                                               0x05DD, 0x05D5, 0x05DC, 0x05E9};
    check_codepoints(phrase_expected, sizeof phrase_expected / sizeof phrase_expected[0], out,
                     text_bidi_visual(phrase, strlen(phrase), true, out, TEXT_BIDI_MAX));

    const char *parens = "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D (\xD7\xA2\xD7\x95\xD7\x9C\xD7\x9D)";
    static const uint32_t parens_expected[] = {'(', 0x05DD, 0x05DC, 0x05D5, 0x05E2, ')',
                                               ' ', 0x05DD, 0x05D5, 0x05DC, 0x05E9};
    check_codepoints(parens_expected, sizeof parens_expected / sizeof parens_expected[0], out,
                     text_bidi_visual(parens, strlen(parens), true, out, TEXT_BIDI_MAX));

    const char *guillemets = "\xC2\xAB\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D\xC2\xBB";
    static const uint32_t guillemets_expected[] = {0x00AB, 0x05DD, 0x05D5, 0x05DC, 0x05E9, 0x00BB};
    check_codepoints(guillemets_expected,
                     sizeof guillemets_expected / sizeof guillemets_expected[0], out,
                     text_bidi_visual(guillemets, strlen(guillemets), true, out, TEXT_BIDI_MAX));

    const char *mixed = "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D Track 12";
    static const uint32_t mixed_expected[] = {'T', 'r', 'a',    'c',    'k',    ' ',   '1',
                                              '2', ' ', 0x05DD, 0x05D5, 0x05DC, 0x05E9};
    check_codepoints(mixed_expected, sizeof mixed_expected / sizeof mixed_expected[0], out,
                     text_bidi_visual(mixed, strlen(mixed), true, out, TEXT_BIDI_MAX));

    const char *time_rtl = "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D 03:45";
    static const uint32_t time_expected[] = {'0', '3',    ':',    '4',    '5',
                                             ' ', 0x05DD, 0x05D5, 0x05DC, 0x05E9};
    check_codepoints(time_expected, sizeof time_expected / sizeof time_expected[0], out,
                     text_bidi_visual(time_rtl, strlen(time_rtl), true, out, TEXT_BIDI_MAX));

    const char *ltr_embedded = "Hi (\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D)";
    static const uint32_t ltr_expected[] = {'H',    'i',    ' ',    '(', 0x05DD,
                                            0x05D5, 0x05DC, 0x05E9, ')'};
    check_codepoints(
        ltr_expected, sizeof ltr_expected / sizeof ltr_expected[0], out,
        text_bidi_visual(ltr_embedded, strlen(ltr_embedded), false, out, TEXT_BIDI_MAX));

    const char *rtl_in_ltr_parens =
        "Hi \xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D (\xD7\xA2\xD7\x95\xD7\x9C\xD7\x9D)";
    static const uint32_t rtl_in_ltr_expected[] = {'H',    'i',    ' ',    '(',   0x05DD,
                                                   0x05DC, 0x05D5, 0x05E2, ')',   ' ',
                                                   0x05DD, 0x05D5, 0x05DC, 0x05E9};
    check_codepoints(
        rtl_in_ltr_expected, sizeof rtl_in_ltr_expected / sizeof rtl_in_ltr_expected[0], out,
        text_bidi_visual(rtl_in_ltr_parens, strlen(rtl_in_ltr_parens), false, out, TEXT_BIDI_MAX));

    const char *ltr_parens_in_rtl = "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D Track (1)";
    static const uint32_t ltr_parens_expected[] = {'T', 'r', 'a', 'c',    'k',    ' ',    '(',
                                                   '1', ')', ' ', 0x05DD, 0x05D5, 0x05DC, 0x05E9};
    check_codepoints(
        ltr_parens_expected, sizeof ltr_parens_expected / sizeof ltr_parens_expected[0], out,
        text_bidi_visual(ltr_parens_in_rtl, strlen(ltr_parens_in_rtl), true, out, TEXT_BIDI_MAX));
}

static void arabic_contextual_shaping_covers_all_four_forms_and_tatweel(void)
{
    uint32_t out[TEXT_BIDI_MAX];

    const char *iso = "\xD8\xA8";
    static const uint32_t iso_expected[] = {0xFE8F};
    check_codepoints(iso_expected, 1, out, text_bidi_shape(iso, strlen(iso), out, TEXT_BIDI_MAX));

    const char *triple_beh = "\xD8\xA8\xD8\xA8\xD8\xA8";
    static const uint32_t triple_expected[] = {0xFE91, 0xFE92, 0xFE90};
    check_codepoints(triple_expected, 3, out,
                     text_bidi_shape(triple_beh, strlen(triple_beh), out, TEXT_BIDI_MAX));

    const char *marhaba = "\xD9\x85\xD8\xB1\xD8\xAD\xD8\xA8\xD8\xA7";
    static const uint32_t marhaba_expected[] = {0xFEE3, 0xFEAE, 0xFEA3, 0xFE92, 0xFE8E};
    check_codepoints(marhaba_expected, 5, out,
                     text_bidi_shape(marhaba, strlen(marhaba), out, TEXT_BIDI_MAX));

    const char *hamza = "\xD8\xA8\xD8\xA1\xD8\xA8";
    static const uint32_t hamza_expected[] = {0xFE8F, 0x0621, 0xFE8F};
    check_codepoints(hamza_expected, 3, out,
                     text_bidi_shape(hamza, strlen(hamza), out, TEXT_BIDI_MAX));

    const char *tatweel = "\xD8\xB3\xD9\x80\xD9\x85";
    static const uint32_t tatweel_expected[] = {0xFEB3, 0x0640, 0xFEE2};
    check_codepoints(tatweel_expected, 3, out,
                     text_bidi_shape(tatweel, strlen(tatweel), out, TEXT_BIDI_MAX));
}

static void arabic_lam_alef_ligatures_handle_all_variants_and_harakat(void)
{
    uint32_t out[TEXT_BIDI_MAX];

    const char *isolated_all =
        "\xD9\x84\xD8\xA2 \xD9\x84\xD8\xA3 \xD9\x84\xD8\xA5 \xD9\x84\xD8\xA7";
    static const uint32_t isolated_expected[] = {0xFEF5, ' ', 0xFEF7, ' ', 0xFEF9, ' ', 0xFEFB};
    check_codepoints(isolated_expected, 7, out,
                     text_bidi_shape(isolated_all, strlen(isolated_all), out, TEXT_BIDI_MAX));

    const char *joined_all = "\xD8\xA8\xD9\x84\xD8\xA2 \xD8\xA8\xD9\x84\xD8\xA3 "
                             "\xD8\xA8\xD9\x84\xD8\xA5 \xD8\xA8\xD9\x84\xD8\xA7";
    static const uint32_t joined_expected[] = {0xFE91, 0xFEF6, ' ', 0xFE91, 0xFEF8, ' ',
                                               0xFE91, 0xFEFA, ' ', 0xFE91, 0xFEFC};
    check_codepoints(joined_expected, 11, out,
                     text_bidi_shape(joined_all, strlen(joined_all), out, TEXT_BIDI_MAX));

    const char *salam_marks = "\xD8\xB3\xD9\x8E\xD9\x84\xD9\x8E\xD8\xA7\xD9\x85";
    static const uint32_t salam_expected[] = {0xFEB3, 0x064E, 0xFEFC, 0x064E, 0xFEE1};
    check_codepoints(salam_expected, 5, out,
                     text_bidi_shape(salam_marks, strlen(salam_marks), out, TEXT_BIDI_MAX));
}

static void zwj_and_zwnj_control_joining_and_are_stripped(void)
{
    uint32_t out[TEXT_BIDI_MAX];

    const char *persian_zwnj =
        "\xD9\x85\xDB\x8C\xE2\x80\x8C\xD8\xAE\xD9\x88\xD8\xA7\xD9\x87\xD9\x85";
    static const uint32_t zwnj_expected[] = {0xFEE3, 0xFBFD, 0xFEA7, 0xFEEE,
                                             0xFE8D, 0xFEEB, 0xFEE2};
    check_codepoints(zwnj_expected, 7, out,
                     text_bidi_shape(persian_zwnj, strlen(persian_zwnj), out, TEXT_BIDI_MAX));

    const char *zwj_forms =
        "\xD8\xA8\xE2\x80\x8D \xE2\x80\x8D\xD8\xA8 \xE2\x80\x8D\xD8\xA8\xE2\x80\x8D";
    static const uint32_t zwj_expected[] = {0xFE91, ' ', 0xFE90, ' ', 0xFE92};
    check_codepoints(zwj_expected, 5, out,
                     text_bidi_shape(zwj_forms, strlen(zwj_forms), out, TEXT_BIDI_MAX));
}

static void persian_and_urdu_letters_shape_to_presentation_forms(void)
{
    uint32_t out[TEXT_BIDI_MAX];

    const char *persian = "\xD9\xBE\xDA\x86\xDA\x98 \xDA\xA9\xDA\xAF\xDB\x8C";
    static const uint32_t persian_expected[] = {0xFB58, 0xFB7D, 0xFB8B, ' ',
                                                0xFB90, 0xFB95, 0xFBFD};
    check_codepoints(persian_expected, 7, out,
                     text_bidi_shape(persian, strlen(persian), out, TEXT_BIDI_MAX));

    const char *urdu = "\xD9\xBE\xDB\x81\xDB\x92 \xD8\xA8\xDA\xBE\xDB\x80 "
                       "\xD9\xB9\xDA\x88\xDA\x91\xDA\xBA\xDB\x93";
    static const uint32_t urdu_expected[] = {0xFB58, 0xFBA9, 0xFBAF, ' ',    0xFE91, 0xFBAD, 0xFBA5,
                                             ' ',    0xFB68, 0xFB89, 0xFB8C, 0xFB9E, 0xFBB0};
    check_codepoints(urdu_expected, 13, out,
                     text_bidi_shape(urdu, strlen(urdu), out, TEXT_BIDI_MAX));
}

static void mixed_arabic_english_and_numbers_reorder_visually(void)
{
    uint32_t out[TEXT_BIDI_MAX];

    const char *arabic_num = "\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85 123 \xD8\xA8";
    static const uint32_t arabic_num_expected[] = {0xFE8F, ' ',    '1',    '2',   '3',
                                                   ' ',    0xFEE1, 0xFEFC, 0xFEB3};
    check_codepoints(arabic_num_expected, 9, out,
                     text_bidi_visual(arabic_num, strlen(arabic_num), true, out, TEXT_BIDI_MAX));

    const char *arabic_paren_en = "\xD8\xA8 (Track 1)";
    static const uint32_t arabic_paren_expected[] = {'(', 'T', 'r', 'a', 'c',   'k',
                                                     ' ', '1', ')', ' ', 0xFE8F};
    check_codepoints(
        arabic_paren_expected, 11, out,
        text_bidi_visual(arabic_paren_en, strlen(arabic_paren_en), true, out, TEXT_BIDI_MAX));

    const char *arabic_indic = "\xD8\xA8 \xD9\xA0\xD9\xA3:\xD9\xA4\xD9\xA5";
    static const uint32_t arabic_indic_expected[] = {0x0660, 0x0663, ':',   0x0664,
                                                     0x0665, ' ',    0xFE8F};
    check_codepoints(
        arabic_indic_expected, 7, out,
        text_bidi_visual(arabic_indic, strlen(arabic_indic), true, out, TEXT_BIDI_MAX));

    const char *ltr_with_rtl_num = "A \xD8\xA8 42 B";
    static const uint32_t ltr_with_rtl_expected[] = {'A', ' ', '4', '2', ' ', 0xFE8F, ' ', 'B'};
    check_codepoints(
        ltr_with_rtl_expected, 8, out,
        text_bidi_visual(ltr_with_rtl_num, strlen(ltr_with_rtl_num), false, out, TEXT_BIDI_MAX));
}

static void combining_marks_stay_after_base_glyph_after_reversal(void)
{
    uint32_t out[TEXT_BIDI_MAX];

    const char *hebrew_niqqud = "\xD7\xA9\xD6\xB8\xD7\x81\xD7\x9C\xD7\x95\xD6\xB9\xD7\x9D";
    static const uint32_t hebrew_expected[] = {0x05DD, 0x05D5, 0x05B9, 0x05DC,
                                               0x05E9, 0x05B8, 0x05C1};
    check_codepoints(
        hebrew_expected, 7, out,
        text_bidi_visual(hebrew_niqqud, strlen(hebrew_niqqud), true, out, TEXT_BIDI_MAX));

    const char *arabic_marks = "\xD8\xB3\xD9\x8E\xD9\x84\xD9\x8E\xD8\xA7\xD9\x85";
    static const uint32_t arabic_expected[] = {0xFEE1, 0xFEFC, 0x064E, 0xFEB3, 0x064E};
    check_codepoints(
        arabic_expected, 5, out,
        text_bidi_visual(arabic_marks, strlen(arabic_marks), true, out, TEXT_BIDI_MAX));

    const char *latin_mark_in_rtl = "\xD7\xA9\xD7\x9C a\xCC\x81"
                                    "b";
    static const uint32_t latin_expected[] = {'a', 0x0301, 'b', ' ', 0x05DC, 0x05E9};
    check_codepoints(
        latin_expected, 6, out,
        text_bidi_visual(latin_mark_in_rtl, strlen(latin_mark_in_rtl), true, out, TEXT_BIDI_MAX));
}

static void long_inputs_non_bmp_and_truncated_utf8_stay_bounded(void)
{
    char long_arabic[400];
    size_t pos = 0;
    for (int i = 0; i < 160; i++) {
        long_arabic[pos++] = (char)0xD8;
        long_arabic[pos++] = (char)0xA8;
    }
    long_arabic[pos] = '\0';

    uint32_t out[TEXT_BIDI_MAX + 16];
    size_t shaped = text_bidi_shape(long_arabic, pos, out, TEXT_BIDI_MAX);
    CHECK_EQUAL(TEXT_BIDI_MAX, shaped);
    CHECK_EQUAL(0xFE91, out[0]);
    CHECK_EQUAL(0xFE92, out[1]);
    CHECK_EQUAL(0xFE90, out[TEXT_BIDI_MAX - 1]);

    size_t visual = text_bidi_visual(long_arabic, pos, true, out, TEXT_BIDI_MAX + 16);
    CHECK_EQUAL(TEXT_BIDI_MAX, visual);
    CHECK_EQUAL(0xFE90, out[0]);
    CHECK_EQUAL(0xFE91, out[TEXT_BIDI_MAX - 1]);

    const char *emoji_rtl = "\xF0\x9F\x8E\xB5 \xD7\xA9\xD7\x9C";
    static const uint32_t emoji_expected[] = {0x05DC, 0x05E9, ' ', 0x1F3B5};
    check_codepoints(emoji_expected, 4, out,
                     text_bidi_visual(emoji_rtl, strlen(emoji_rtl), true, out, TEXT_BIDI_MAX));

    const char *truncated = "\xD7\xA9\xD7";
    static const uint32_t trunc_expected[] = {0xFFFD, 0x05E9};
    check_codepoints(trunc_expected, 2, out,
                     text_bidi_visual(truncated, 3, true, out, TEXT_BIDI_MAX));
}

enum {
    CANVAS_W = 48,
    CANVAS_H = 12,
    BG = 0x0000,
    FG = 0xFFFF
};

static Color test_pixels[CANVAS_W * CANVAS_H];

static const uint8_t BIDI_BITMAP[] = {
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
};

static const Glyph BIDI_GLYPHS[] = {
    {' ', 0, 0, 0, 0, 0, 2},    {'(', 0, 1, 2, 0, 4, 3},    {')', 0, 1, 4, 0, 4, 3},
    {'1', 0, 1, 2, 0, 4, 2},    {'2', 0, 1, 3, 0, 4, 4},    {'?', 0, 1, 1, 0, 1, 2},
    {0x05DC, 0, 1, 4, 0, 4, 4}, {0x05E9, 0, 2, 2, 0, 2, 6}, {0x064E, 0, 2, 1, 0, 8, 0},
    {0x2026, 0, 1, 1, 0, 1, 3}, {0xFEB3, 0, 2, 2, 0, 2, 5}, {0xFEE1, 0, 1, 3, 0, 3, 7},
    {0xFEFC, 0, 2, 4, 0, 4, 8},
};

static const Font BIDI_FONT = {
    .glyphs = BIDI_GLYPHS,
    .bitmap = BIDI_BITMAP,
    .glyph_count = sizeof BIDI_GLYPHS / sizeof BIDI_GLYPHS[0],
    .bitmap_size = sizeof BIDI_BITMAP,
    .ascent = 10,
    .descent = 2,
};

static unsigned service_calls;

static void count_service(void)
{
    service_calls++;
}

static void text_width_draw_dir_and_service_work_with_bidi(void)
{
    const char *salam = "\xD8\xB3\xD9\x8E\xD9\x84\xD9\x8E\xD8\xA7\xD9\x85";
    CHECK_EQUAL(20, text_width(&BIDI_FONT, salam));
    CHECK_EQUAL(20, text_style_width((TextStyle){&BIDI_FONT, FG, false}, salam));
    CHECK_EQUAL(20, text_width_until(&BIDI_FONT, salam, salam + strlen(salam)));

    const char *arabic_digits = "\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85 1";
    CHECK_EQUAL(24, text_style_width((TextStyle){&BIDI_FONT, FG, false}, arabic_digits));
    CHECK_EQUAL(26, text_style_width((TextStyle){&BIDI_FONT, FG, true}, arabic_digits));

    Canvas canvas = canvas_make(test_pixels, (Rect){0, 0, CANVAS_W, CANVAS_H});
    canvas_clear(&canvas, BG);
    TextStyle style = {&BIDI_FONT, FG, false};
    service_calls = 0;
    const char *hebrew_pair = "\xD7\xA9\xD7\x9C";
    int end_x =
        text_draw_span_serviced(&canvas, style, (Point){2, 10},
                                (TextSpan){hebrew_pair, strlen(hebrew_pair)}, count_service);
    CHECK_EQUAL(12, end_x);
    CHECK_EQUAL(1, service_calls);
    CHECK_EQUAL(FG, canvas_pixel_at(&canvas, 2, 6));
    CHECK_EQUAL(BG, canvas_pixel_at(&canvas, 3, 6));
    CHECK_EQUAL(FG, canvas_pixel_at(&canvas, 6, 8));
    CHECK_EQUAL(FG, canvas_pixel_at(&canvas, 7, 8));

    canvas_clear(&canvas, BG);
    service_calls = 0;
    end_x = text_draw_span_serviced(&canvas, style, (Point){2, 10},
                                    (TextSpan){salam, strlen(salam)}, count_service);
    CHECK_EQUAL(22, end_x);
    CHECK_EQUAL(2, service_calls);
    CHECK_EQUAL(FG, canvas_pixel_at(&canvas, 2, 7));
    CHECK_EQUAL(FG, canvas_pixel_at(&canvas, 9, 6));
    CHECK_EQUAL(FG, canvas_pixel_at(&canvas, 17, 8));

    canvas_clear(&canvas, BG);
    const char *paren_num = "(12)";
    end_x = text_draw_span_dir(&canvas, style, (Point){2, 10},
                               (TextSpan){paren_num, strlen(paren_num)}, true);
    CHECK_EQUAL(14, end_x);
    CHECK_EQUAL(FG, canvas_pixel_at(&canvas, 2, 6));
    CHECK_EQUAL(BG, canvas_pixel_at(&canvas, 2, 9));
    CHECK_EQUAL(FG, canvas_pixel_at(&canvas, 11, 9));
}

static void hebrew_punctuation_and_arabic_number_separators_stay_ordered(void)
{
    uint32_t out[TEXT_BIDI_MAX];

    const char *tel_aviv = "\xD7\xAA\xD7\x9C\xD6\xBE\xD7\x90\xD7\x91\xD7\x99\xD7\x91";
    static const uint32_t tel_aviv_expected[] = {0x05D1, 0x05D9, 0x05D1, 0x05D0,
                                                 0x05BE, 0x05DC, 0x05EA};
    check_codepoints(tel_aviv_expected, 7, out,
                     text_bidi_visual(tel_aviv, strlen(tel_aviv), true, out, TEXT_BIDI_MAX));

    const char *hebrew_punct = "\xD7\x90\xD7\x80\xD7\x91\xD7\x83\xD7\x90\xD7\x86\xD7\x91";
    static const uint32_t hebrew_punct_expected[] = {0x05D1, 0x05C6, 0x05D0, 0x05C3,
                                                     0x05D1, 0x05C0, 0x05D0};
    check_codepoints(
        hebrew_punct_expected, 7, out,
        text_bidi_visual(hebrew_punct, strlen(hebrew_punct), true, out, TEXT_BIDI_MAX));

    const char *arabic_sep = "\xD8\xA8 \xD9\xA1\xD9\xAC\xD9\xA2\xD9\xA3\xD9\xA4\xD9\xAB\xD9\xA5";
    static const uint32_t arabic_sep_expected[] = {0x0661, 0x066C, 0x0662, 0x0663, 0x0664,
                                                   0x066B, 0x0665, ' ',    0xFE8F};
    check_codepoints(arabic_sep_expected, 9, out,
                     text_bidi_visual(arabic_sep, strlen(arabic_sep), true, out, TEXT_BIDI_MAX));

    const char *euro_sep = "\xD8\xA8 1\xD9\xAB"
                           "5";
    static const uint32_t euro_sep_expected[] = {'1', 0x066B, '5', ' ', 0xFE8F};
    check_codepoints(euro_sep_expected, 5, out,
                     text_bidi_visual(euro_sep, strlen(euro_sep), true, out, TEXT_BIDI_MAX));
}

static void a_mark_at_the_end_follows_the_direction_of_the_line(void)
{
    uint32_t out[TEXT_BIDI_MAX];
    const char *hebrew_last = "A אב!";
    static const uint32_t to_the_right[] = {'A', ' ', 0x05D1, 0x05D0, '!'};
    check_codepoints(to_the_right, 5, out,
                     text_bidi_visual(hebrew_last, strlen(hebrew_last), false, out, TEXT_BIDI_MAX));
    const char *latin_last = "אב A!";
    static const uint32_t to_the_left[] = {'!', 'A', ' ', 0x05D1, 0x05D0};
    check_codepoints(to_the_left, 5, out,
                     text_bidi_visual(latin_last, strlen(latin_last), true, out, TEXT_BIDI_MAX));
}

static void money_signs_stay_on_their_side_of_a_number(void)
{
    static const char *const signs[] = {"$", "£", "€", "₪"};
    static const uint32_t codepoints[] = {'$', 0x00A3, 0x20AC, 0x20AA};
    for (int index = 0; index < 4; index++) {
        uint32_t out[TEXT_BIDI_MAX];
        char text[16];
        size_t length = (size_t)snprintf(text, sizeof text, "ש %s9", signs[index]);
        uint32_t before[] = {codepoints[index], '9', ' ', 0x05E9};
        check_codepoints(before, 4, out, text_bidi_visual(text, length, true, out, TEXT_BIDI_MAX));
        length = (size_t)snprintf(text, sizeof text, "ש 9%s", signs[index]);
        uint32_t after[] = {'9', codepoints[index], ' ', 0x05E9};
        check_codepoints(after, 4, out, text_bidi_visual(text, length, true, out, TEXT_BIDI_MAX));
    }
}

static void w5_terminators_and_signs_stay_attached_to_european_numbers(void)
{
    uint32_t out[TEXT_BIDI_MAX];

    static const uint32_t pct_expected[] = {'5', '0', '%'};
    check_codepoints(pct_expected, 3, out, text_bidi_visual("50%", 3, true, out, TEXT_BIDI_MAX));

    static const uint32_t neg_time_expected[] = {'-', '3', ':', '4', '5'};
    check_codepoints(neg_time_expected, 5, out,
                     text_bidi_visual("-3:45", 5, true, out, TEXT_BIDI_MAX));

    static const uint32_t plus_expected[] = {'+', '1', '2'};
    check_codepoints(plus_expected, 3, out, text_bidi_visual("+12", 3, true, out, TEXT_BIDI_MAX));

    const char *rtl_pct = "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D 50%";
    static const uint32_t rtl_pct_expected[] = {'5', '0', '%', ' ', 0x05DD, 0x05D5, 0x05DC, 0x05E9};
    check_codepoints(rtl_pct_expected, 8, out,
                     text_bidi_visual(rtl_pct, strlen(rtl_pct), true, out, TEXT_BIDI_MAX));

    const char *rtl_signed = "\xD7\xA9\xD7\x9C -3:45";
    static const uint32_t rtl_signed_expected[] = {'-', '3', ':', '4', '5', ' ', 0x05DC, 0x05E9};
    check_codepoints(rtl_signed_expected, 8, out,
                     text_bidi_visual(rtl_signed, strlen(rtl_signed), true, out, TEXT_BIDI_MAX));

    const char *rtl_jump = "+15 \xD8\xA8";
    static const uint32_t rtl_jump_expected[] = {0xFE8F, ' ', '+', '1', '5'};
    check_codepoints(rtl_jump_expected, 5, out,
                     text_bidi_visual(rtl_jump, strlen(rtl_jump), true, out, TEXT_BIDI_MAX));

    const char *bit_depth = "24-\xD8\xA8";
    static const uint32_t bit_depth_expected[] = {0xFE8F, '-', '2', '4'};
    check_codepoints(bit_depth_expected, 4, out,
                     text_bidi_visual(bit_depth, strlen(bit_depth), true, out, TEXT_BIDI_MAX));

    const char *currency = "\xD8\xA8 $50";
    static const uint32_t currency_expected[] = {'$', '5', '0', ' ', 0xFE8F};
    check_codepoints(currency_expected, 5, out,
                     text_bidi_visual(currency, strlen(currency), true, out, TEXT_BIDI_MAX));
}

static void overlong_rtl_text_draws_and_measures_with_an_ellipsis(void)
{
    char overlong[320];
    size_t pos = 0;
    for (int i = 0; i < TEXT_BIDI_MAX + 12; i++) {
        overlong[pos++] = (char)0xD7;
        overlong[pos++] = (char)0x9C;
    }
    overlong[pos] = '\0';

    int expected_width = (TEXT_BIDI_MAX - 1) * 4 + 3;
    CHECK_EQUAL(expected_width, text_width(&BIDI_FONT, overlong));

    Canvas canvas = canvas_make(test_pixels, (Rect){0, 0, CANVAS_W, CANVAS_H});
    canvas_clear(&canvas, BG);
    TextStyle style = {&BIDI_FONT, FG, false};
    int end_x = text_draw_span_dir(&canvas, style, (Point){2, 10}, (TextSpan){overlong, pos}, true);
    CHECK_EQUAL(2 + expected_width, end_x);
    CHECK_EQUAL(FG, canvas_pixel_at(&canvas, 2, 9));
    CHECK_EQUAL(BG, canvas_pixel_at(&canvas, 2, 6));
    CHECK_EQUAL(FG, canvas_pixel_at(&canvas, 5, 6));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(ltr_bypass_skips_non_rtl_scripts_and_detects_rtl_ranges),
        TEST_CASE(first_strong_direction_detects_rtl_ltr_and_neutral_fallbacks),
        TEST_CASE(hebrew_reorders_words_mixed_english_numbers_and_brackets),
        TEST_CASE(arabic_contextual_shaping_covers_all_four_forms_and_tatweel),
        TEST_CASE(arabic_lam_alef_ligatures_handle_all_variants_and_harakat),
        TEST_CASE(zwj_and_zwnj_control_joining_and_are_stripped),
        TEST_CASE(persian_and_urdu_letters_shape_to_presentation_forms),
        TEST_CASE(mixed_arabic_english_and_numbers_reorder_visually),
        TEST_CASE(combining_marks_stay_after_base_glyph_after_reversal),
        TEST_CASE(long_inputs_non_bmp_and_truncated_utf8_stay_bounded),
        TEST_CASE(text_width_draw_dir_and_service_work_with_bidi),
        TEST_CASE(hebrew_punctuation_and_arabic_number_separators_stay_ordered),
        TEST_CASE(w5_terminators_and_signs_stay_attached_to_european_numbers),
        TEST_CASE(money_signs_stay_on_their_side_of_a_number),
        TEST_CASE(a_mark_at_the_end_follows_the_direction_of_the_line),
        TEST_CASE(overlong_rtl_text_draws_and_measures_with_an_ellipsis),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
