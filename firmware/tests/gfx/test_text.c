#include "check.h"
#include "gfx/text.h"
#include "tiny_font.h"

enum {
    WIDTH = 10,
    HEIGHT = 4,
    BACKGROUND = 0x0000,
    INK = 0xFFFF
};

static Color pixels[WIDTH * HEIGHT];

static Canvas blank_canvas(void)
{
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, WIDTH, HEIGHT});
    canvas_clear(&canvas, BACKGROUND);
    return canvas;
}

static const TextStyle INK_STYLE = {.font = &TINY_FONT, .color = INK};

static void width_is_the_sum_of_advances(void)
{
    CHECK_EQUAL(7, text_width(&TINY_FONT, "AB"));
    CHECK_EQUAL(0, text_width(&TINY_FONT, ""));
}

static void unknown_characters_measure_as_the_fallback(void)
{
    CHECK_EQUAL(6, text_width(&TINY_FONT, "AZ"));
    CHECK_EQUAL(2, text_width(&TINY_FONT, "\xC3\xA9"));
}

static void glyphs_sit_on_the_baseline_after_their_bearing(void)
{
    Canvas canvas = blank_canvas();
    text_draw(&canvas, INK_STYLE, (Point){0, 2}, "A");
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 1, 0));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 2, 0));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 1, 1));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 2, 1));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 0, 0));
}

static void partial_coverage_blends_with_the_background(void)
{
    Canvas canvas = blank_canvas();
    text_draw(&canvas, INK_STYLE, (Point){0, 1}, "B");
    CHECK_EQUAL(color_blend(BACKGROUND, INK, 4), canvas_pixel_at(&canvas, 0, 0));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 1, 0));
}

static const uint8_t BOX_BITMAP[] = {0xFF, 0xFF, 0xFF, 0xFF};
static const Glyph BOX_GLYPHS[] = {{'?', 0, 2, 4, 2, 3, 6}};
static const Font BOX_FONT = {
    .glyphs = BOX_GLYPHS, .bitmap = BOX_BITMAP, .glyph_count = 1, .ascent = 3, .descent = 1};

static void a_character_no_font_can_draw_is_an_outlined_box_halfway_to_the_background(void)
{
    Canvas canvas = blank_canvas();
    TextStyle style = {.font = &BOX_FONT, .color = INK};
    CHECK_EQUAL(6, text_draw(&canvas, style, (Point){0, 3}, "Z"));
    Color box = (Color)(((INK >> 1) & 0x7BEF) + ((BACKGROUND >> 1) & 0x7BEF));
    for (int x = 1; x <= 4; x++) {
        CHECK_EQUAL(box, canvas_pixel_at(&canvas, x, 0));
        CHECK_EQUAL(box, canvas_pixel_at(&canvas, x, 3));
    }
    CHECK_EQUAL(box, canvas_pixel_at(&canvas, 1, 1));
    CHECK_EQUAL(box, canvas_pixel_at(&canvas, 4, 2));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 2, 1));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 0, 1));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 5, 1));
}

static void a_question_mark_still_draws_its_own_glyph(void)
{
    Canvas canvas = blank_canvas();
    TextStyle style = {.font = &BOX_FONT, .color = INK};
    text_draw(&canvas, style, (Point){0, 3}, "?");
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 2, 1));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 1, 1));
}

static void drawing_returns_the_advanced_pen(void)
{
    Canvas canvas = blank_canvas();
    CHECK_EQUAL(9, text_draw(&canvas, INK_STYLE, (Point){2, 2}, "AB"));
}

static void drawing_respects_the_clip(void)
{
    Canvas canvas = blank_canvas();
    Canvas clipped = canvas_clipped(&canvas, (Rect){2, 0, 8, 4});
    text_draw(&clipped, INK_STYLE, (Point){0, 2}, "A");
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 1, 0));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 2, 1));
}

static void text_outside_the_canvas_changes_nothing(void)
{
    Canvas canvas = blank_canvas();
    text_draw(&canvas, INK_STYLE, (Point){0, 40}, "AB");
    text_draw(&canvas, INK_STYLE, (Point){-20, 2}, "AB");
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, x, y));
        }
    }
}

static void a_span_draws_only_its_bytes(void)
{
    Canvas canvas = blank_canvas();
    TextSpan first_letter = {.start = "AB", .byte_count = 1};
    CHECK_EQUAL(4, text_draw_span(&canvas, INK_STYLE, (Point){0, 2}, first_letter));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 1, 0));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 4, 1));
}

static void a_span_stops_at_a_nul_inside_its_bytes(void)
{
    Canvas canvas = blank_canvas();
    TextSpan cut = {.start = "A\0B", .byte_count = 3};
    CHECK_EQUAL(4, text_draw_span(&canvas, INK_STYLE, (Point){0, 2}, cut));
}

static void a_scaled_glyph_is_centred_in_its_box(void)
{
    Canvas canvas = blank_canvas();
    text_draw_glyph_scaled(&canvas, INK_STYLE, (Rect){0, 0, WIDTH, HEIGHT}, 'A', 2);
    CHECK(canvas_pixel_at(&canvas, 3, 0) != BACKGROUND);
    CHECK(canvas_pixel_at(&canvas, 6, 3) != BACKGROUND);
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 6, 0));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 3, 3));
    for (int y = 0; y < HEIGHT; y++) {
        CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 2, y));
        CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 7, y));
    }
}

static const uint8_t DIGIT_BITMAP[] = {0x80, 0xF0, 0x0F, 0x4F};

static const Glyph DIGIT_GLYPHS[] = {
    {'.', 0, 1, 1, 0, 1, 1},
    {'1', 0, 1, 1, 0, 1, 2},
    {'8', 0, 1, 1, 0, 1, 4},
};

static const Font DIGIT_FONT = {
    .glyphs = DIGIT_GLYPHS,
    .bitmap = DIGIT_BITMAP,
    .glyph_count = 3,
    .bitmap_size = sizeof DIGIT_BITMAP,
    .ascent = 2,
    .descent = 1,
};

static void tabular_digits_take_the_widest_digit_and_sit_centred(void)
{
    TextStyle plain = {&DIGIT_FONT, INK, false};
    TextStyle tabular = {&DIGIT_FONT, INK, true};
    CHECK_EQUAL(4, text_digit_width(&DIGIT_FONT));
    CHECK_EQUAL(5, text_style_width(plain, "1.1"));
    CHECK_EQUAL(text_style_width(tabular, "8.8"), text_style_width(tabular, "1.1"));
    CHECK_EQUAL(9, text_style_width(tabular, "1.1"));
    CHECK_EQUAL(1, text_cell_width(tabular, '.', 1));
    Canvas canvas = blank_canvas();
    CHECK_EQUAL(4, text_draw(&canvas, tabular, (Point){0, 2}, "1"));
    CHECK(pixels[1 * WIDTH + 1] != BACKGROUND);
    CHECK_EQUAL(BACKGROUND, pixels[1 * WIDTH + 0]);
}

static const uint8_t MARK_BITMAP[] = {0xFF, 0xFF, 0xFF, 0xFF};

static const Glyph MARK_GLYPHS[] = {
    {'e', 0, 2, 2, 1, 8, 6},      {0x0301, 0, 2, 1, 2, 14, 0},  {0x0302, 0, 2, 1, 2, 14, 0},
    {0x0E17, 0, 2, 2, 1, 10, 10}, {0x0E19, 0, 2, 2, 1, 10, 10}, {0x0E1B, 0, 2, 2, 1, 14, 10},
    {0x0E33, 0, 2, 2, -4, 14, 8}, {0x0E35, 0, 2, 1, -6, 15, 0}, {0x0E48, 0, 1, 1, -4, 16, 0},
    {0x0E49, 0, 1, 1, -4, 16, 0}, {0x0E99, 0, 2, 2, 1, 10, 10}, {0x0E9B, 0, 2, 2, 1, 14, 10},
    {0x0EB3, 0, 2, 2, 1, 14, 8},  {0x0EB5, 0, 2, 1, 1, 15, 0},  {0x0EB8, 0, 2, 1, 1, -1, 0},
    {0x0EC8, 0, 1, 1, 1, 16, 0},  {0x0EC9, 0, 1, 1, 1, 16, 0},
};

static const Font MARK_FONT = {
    .glyphs = MARK_GLYPHS,
    .bitmap = MARK_BITMAP,
    .glyph_count = sizeof MARK_GLYPHS / sizeof MARK_GLYPHS[0],
    .bitmap_size = sizeof MARK_BITMAP,
    .ascent = 22,
    .descent = 6,
};

enum {
    MARK_WIDTH = 32,
    MARK_HEIGHT = 28
};

static Color mark_pixels[MARK_WIDTH * MARK_HEIGHT];

static Canvas blank_mark_canvas(void)
{
    Canvas canvas = canvas_make(mark_pixels, (Rect){0, 0, MARK_WIDTH, MARK_HEIGHT});
    canvas_clear(&canvas, BACKGROUND);
    return canvas;
}

static void positive_left_combining_marks_center_and_stack_over_the_base_glyph(void)
{
    Canvas canvas = blank_mark_canvas();
    TextStyle style = {&MARK_FONT, INK, false};
    CHECK_EQUAL(10, text_draw(&canvas, style, (Point){4, 22}, "e\xCC\x82\xCC\x81"));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 6, 8));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 6, 3));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 12, 8));
}

static void thai_tone_marks_lift_above_upper_vowels_and_sara_am(void)
{
    Canvas canvas = blank_mark_canvas();
    TextStyle style = {&MARK_FONT, INK, false};
    CHECK_EQUAL(14,
                text_draw(&canvas, style, (Point){4, 22}, "\xE0\xB8\x97\xE0\xB8\xB5\xE0\xB9\x88"));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 8, 7));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 10, 1));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 10, 6));

    canvas = blank_mark_canvas();
    CHECK_EQUAL(22,
                text_draw(&canvas, style, (Point){4, 22}, "\xE0\xB8\x99\xE0\xB9\x89\xE0\xB8\xB3"));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 10, 1));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 10, 6));
}

static void thai_upper_marks_shift_left_over_tall_consonants(void)
{
    Canvas canvas = blank_mark_canvas();
    TextStyle style = {&MARK_FONT, INK, false};
    text_draw(&canvas, style, (Point){4, 22}, "\xE0\xB8\x9B\xE0\xB8\xB5\xE0\xB9\x88");
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 5, 7));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 7, 1));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 10, 1));
}

static void lao_combining_marks_stack_lift_above_sara_am_and_shift_over_tall_consonants(void)
{
    Canvas canvas = blank_mark_canvas();
    TextStyle style = {&MARK_FONT, INK, false};
    CHECK_EQUAL(10, text_width(&MARK_FONT, "\xE0\xBA\x99\xE0\xBA\xB5\xE0\xBB\x88"));
    CHECK_EQUAL(14,
                text_draw(&canvas, style, (Point){4, 22}, "\xE0\xBA\x99\xE0\xBA\xB5\xE0\xBB\x88"));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 8, 7));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 9, 1));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 9, 6));

    canvas = blank_mark_canvas();
    CHECK_EQUAL(22,
                text_draw(&canvas, style, (Point){4, 22}, "\xE0\xBA\x99\xE0\xBB\x89\xE0\xBA\xB3"));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 9, 1));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 9, 6));

    canvas = blank_mark_canvas();
    text_draw(&canvas, style, (Point){4, 22}, "\xE0\xBA\x9B\xE0\xBA\xB5\xE0\xBB\x88");
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 5, 7));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 6, 1));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 9, 1));

    canvas = blank_mark_canvas();
    text_draw(&canvas, style, (Point){4, 22}, "\xE0\xBA\x9B\xE0\xBA\xB8");
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 8, 23));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 5, 23));
}

static void only_visible_missing_cjk_boxes_request_fonts(void)
{
    Canvas canvas = blank_canvas();
    TextStyle style = {.font = &BOX_FONT, .color = INK};
    text_clear_missing_cjk();
    text_width(&BOX_FONT, "歌");
    text_draw(&canvas, style, (Point){0, 3}, "🎵");
    text_draw(&canvas, style, (Point){0, 3}, "★");
    text_draw(&canvas, style, (Point){0, 3}, "❤️");
    text_draw(&canvas, style, (Point){WIDTH, 3}, "歌");
    CHECK(!text_missing_cjk_seen());
    static const char *const samples[] = {"Ա",  "ש",  "ب",  "क",  "ก",  "ế", "ἀ",
                                          "、", "か", "歌", "가", "﨑", "ﺏ", "Ａ"};
    for (size_t i = 0; i < sizeof samples / sizeof samples[0]; i++) {
        text_draw(&canvas, style, (Point){0, 3}, samples[i]);
        CHECK(text_missing_cjk_seen());
        text_clear_missing_cjk();
        CHECK(!text_missing_cjk_seen());
    }
}

static void a_box_keeps_its_shade_where_two_strips_meet(void)
{
    enum {
        PAPER = 0xFFFF,
        DARK = 0x0841,
        STRIP = 2
    };
    TextStyle style = {.font = &BOX_FONT, .color = DARK};
    Color whole[WIDTH * HEIGHT];
    Canvas full = canvas_make(whole, (Rect){0, 0, WIDTH, HEIGHT});
    canvas_clear(&full, PAPER);
    text_draw(&full, style, (Point){0, 3}, "歌");
    for (int top = 0; top < HEIGHT; top += STRIP) {
        Canvas strip = canvas_make(pixels, (Rect){0, top, WIDTH, STRIP});
        canvas_clear(&strip, PAPER);
        text_draw(&strip, style, (Point){0, 3}, "歌");
        for (int index = 0; index < WIDTH * STRIP; index++) {
            CHECK_EQUAL(whole[top * WIDTH + index], pixels[index]);
        }
    }
}

static const uint8_t ICON_BITMAP[] = {0xFF, 0xFF};
static const Glyph ICON_GLYPHS[] = {
    {'?', 0, 2, 2, 0, 2, 6},
    {0x23FB, 0, 2, 2, 0, 2, 4},
    {FONT_SPEAKER_ALIAS, 0, 2, 2, 0, 2, 5},
};
static const Font ICON_FONT = {.glyphs = ICON_GLYPHS,
                               .bitmap = ICON_BITMAP,
                               .glyph_count = 3,
                               .bitmap_size = sizeof ICON_BITMAP,
                               .ascent = 3,
                               .descent = 1};

static void aliased_speaker_and_power_glyphs_draw_their_bitmaps(void)
{
    Canvas canvas = blank_canvas();
    TextStyle style = {.font = &ICON_FONT, .color = INK};
    CHECK_EQUAL(9, text_width(&ICON_FONT, "\xE2\x8F\xBB\xF0\x9F\x94\x88"));
    CHECK_EQUAL(9, text_draw(&canvas, style, (Point){0, 2}, "\xE2\x8F\xBB\xF0\x9F\x94\x88"));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 0, 0));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 1, 1));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 4, 0));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 5, 1));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 2, 0));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(aliased_speaker_and_power_glyphs_draw_their_bitmaps),
        TEST_CASE(only_visible_missing_cjk_boxes_request_fonts),
        TEST_CASE(a_box_keeps_its_shade_where_two_strips_meet),
        TEST_CASE(a_scaled_glyph_is_centred_in_its_box),
        TEST_CASE(width_is_the_sum_of_advances),
        TEST_CASE(unknown_characters_measure_as_the_fallback),
        TEST_CASE(glyphs_sit_on_the_baseline_after_their_bearing),
        TEST_CASE(partial_coverage_blends_with_the_background),
        TEST_CASE(drawing_returns_the_advanced_pen),
        TEST_CASE(drawing_respects_the_clip),
        TEST_CASE(text_outside_the_canvas_changes_nothing),
        TEST_CASE(a_span_draws_only_its_bytes),
        TEST_CASE(tabular_digits_take_the_widest_digit_and_sit_centred),
        TEST_CASE(a_span_stops_at_a_nul_inside_its_bytes),
        TEST_CASE(a_character_no_font_can_draw_is_an_outlined_box_halfway_to_the_background),
        TEST_CASE(a_question_mark_still_draws_its_own_glyph),
        TEST_CASE(positive_left_combining_marks_center_and_stack_over_the_base_glyph),
        TEST_CASE(thai_tone_marks_lift_above_upper_vowels_and_sara_am),
        TEST_CASE(thai_upper_marks_shift_left_over_tall_consonants),
        TEST_CASE(lao_combining_marks_stack_lift_above_sara_am_and_shift_over_tall_consonants),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
