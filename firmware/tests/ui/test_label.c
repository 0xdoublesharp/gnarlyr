#include <stdio.h>
#include <string.h>

#include "check.h"
#include "core/i18n.h"
#include "test_pack.h"
#include "tiny_font.h"
#include "ui/label.h"

enum {
    WIDTH = 10,
    HEIGHT = 4,
    BACKGROUND = 0x0000,
    INK = 0xFFFF
};

static Color pixels[WIDTH * HEIGHT];

static const TextStyle INK_STYLE = {.font = &TINY_FONT, .color = INK};

static Canvas blank_canvas(void)
{
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, WIDTH, HEIGHT});
    canvas_clear(&canvas, BACKGROUND);
    return canvas;
}

static void text_that_fits_is_kept_whole(void)
{
    LabelFit fit = label_fit(&TINY_FONT, "AB", 7);
    CHECK_EQUAL(2, fit.byte_count);
    CHECK(!fit.ellipsis);
}

static void text_too_wide_is_cut_to_make_room_for_the_ellipsis(void)
{
    LabelFit fit = label_fit(&TINY_FONT, "AB", 6);
    CHECK_EQUAL(1, fit.byte_count);
    CHECK(fit.ellipsis);
}

static void the_cut_never_splits_a_character(void)
{
    LabelFit fit = label_fit(&TINY_FONT,
                             "\xC3\xA9"
                             "A",
                             5);
    CHECK_EQUAL(2, fit.byte_count);
    CHECK(fit.ellipsis);
}

static void a_width_too_small_for_any_character_keeps_only_the_ellipsis(void)
{
    LabelFit fit = label_fit(&TINY_FONT, "AB", 3);
    CHECK_EQUAL(0, fit.byte_count);
    CHECK(fit.ellipsis);
}

static void the_baseline_centres_the_line_in_its_area(void)
{
    CHECK_EQUAL(4, label_baseline(&TINY_FONT, (Rect){0, 0, 10, 7}));
    CHECK_EQUAL(12, label_baseline(&TINY_FONT, (Rect){0, 8, 10, 7}));
}

static void a_label_never_paints_outside_its_area(void)
{
    Canvas canvas = blank_canvas();
    label_draw(&canvas, INK_STYLE, (Label){.area = {2, 0, 6, 4}, .text = "AB"});
    int inked_inside = 0;
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            bool inside = x >= 2 && x < 8;
            Color pixel = canvas_pixel_at(&canvas, x, y);
            CHECK(inside || pixel == BACKGROUND);
            inked_inside += inside && pixel != BACKGROUND ? 1 : 0;
        }
    }
    CHECK(inked_inside > 0);
}

static void a_scrolling_label_shifts_its_text_and_repeats_it(void)
{
    Canvas canvas = blank_canvas();
    Label label = {.area = {0, 0, WIDTH, HEIGHT}, .text = "A"};
    label_draw_scrolling(&canvas, INK_STYLE, label, (Marquee){.offset = 1, .gap = 2});
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 0, 0));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 1, 0));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 6, 0));
}

static void a_centred_area_sits_in_the_middle_of_its_bounds(void)
{
    Rect area = label_centered_area(&TINY_FONT, (Rect){10, 3, 20, 5}, "AB");
    CHECK_EQUAL(16, area.x);
    CHECK_EQUAL(7, area.width);
    CHECK_EQUAL(3, area.y);
    CHECK_EQUAL(5, area.height);
}

static void a_centred_area_is_never_wider_than_its_bounds(void)
{
    Rect area = label_centered_area(&TINY_FONT, (Rect){10, 3, 5, 5}, "AB");
    CHECK_EQUAL(10, area.x);
    CHECK_EQUAL(5, area.width);
}

enum {
    WIDE = 24,
    TALL = 12,
    LINE = 3
};

static Color wide_pixels[2][WIDE * TALL];

static Canvas wide_canvas(int buffer)
{
    Canvas canvas = canvas_make(wide_pixels[buffer], (Rect){0, 0, WIDE, TALL});
    canvas_clear(&canvas, BACKGROUND);
    return canvas;
}

static bool row_has_ink(const Canvas *canvas, int y)
{
    for (int x = 0; x < WIDE; x++) {
        if (canvas_pixel_at(canvas, x, y) != BACKGROUND) {
            return true;
        }
    }
    return false;
}

static int inked_lines(const Canvas *canvas)
{
    int lines = 0;
    for (int y = 0; y < TALL; y += LINE) {
        lines += row_has_ink(canvas, y) || row_has_ink(canvas, y + 1) || row_has_ink(canvas, y + 2);
    }
    return lines;
}

static int first_ink(const Canvas *canvas, int y)
{
    for (int x = 0; x < WIDE; x++) {
        if (canvas_pixel_at(canvas, x, y) != BACKGROUND) {
            return x;
        }
    }
    return -1;
}

static void a_line_takes_the_whole_words_that_fit(void)
{
    CHECK_EQUAL(5, label_wrap_line(&TINY_FONT, "AB AB", 16));
    CHECK_EQUAL(2, label_wrap_line(&TINY_FONT, "AB AB", 15));
    CHECK_EQUAL(5, label_wrap_line(&TINY_FONT, "AB AB AB", 24));
    CHECK_EQUAL(8, label_wrap_line(&TINY_FONT, "AB AB AB", 25));
}

static void a_word_wider_than_the_line_gets_a_line_of_its_own(void)
{
    CHECK_EQUAL(4, label_wrap_line(&TINY_FONT, "ABAB AB", 8));
    CHECK_EQUAL(4, label_wrap_line(&TINY_FONT, "ABAB", 3));
    CHECK_EQUAL(3, label_wrap_count(&TINY_FONT, "B ABAB B", 8));
}

static void an_empty_text_is_one_empty_line(void)
{
    CHECK_EQUAL(0, label_wrap_line(&TINY_FONT, "", 10));
    CHECK_EQUAL(1, label_wrap_count(&TINY_FONT, "", 10));
}

static void lines_are_counted_by_the_words_that_fit_each(void)
{
    CHECK_EQUAL(1, label_wrap_count(&TINY_FONT, "AB AB", 16));
    CHECK_EQUAL(2, label_wrap_count(&TINY_FONT, "AB AB", 15));
    CHECK_EQUAL(3, label_wrap_count(&TINY_FONT, "AB AB AB", 7));
    CHECK_EQUAL(2, label_wrap_count(&TINY_FONT, "AB   AB", 7));
}

static void a_character_of_several_bytes_is_never_split_by_a_line_break(void)
{
    CHECK_EQUAL(3, label_wrap_line(&TINY_FONT,
                                   "\xC3\xA9"
                                   "A B",
                                   6));
    CHECK_EQUAL(2, label_wrap_count(&TINY_FONT,
                                    "\xC3\xA9"
                                    "A B",
                                    6));
}

static void a_line_break_in_the_text_ends_the_line(void)
{
    CHECK_EQUAL(2, label_wrap_line(&TINY_FONT, "AB\nAB", 100));
    CHECK_EQUAL(2, label_wrap_count(&TINY_FONT, "AB\nAB", 100));
    CHECK_EQUAL(3, label_wrap_count(&TINY_FONT, "AB AB\nB", 8));
    CHECK_EQUAL(3, label_wrap_count(&TINY_FONT, "A\n\nB", 100));
    Canvas canvas = wide_canvas(0);
    label_draw_wrapped(&canvas, INK_STYLE, (Label){.area = {0, 0, WIDE, TALL}, .text = "AB\nB"});
    CHECK_EQUAL(2, inked_lines(&canvas));
}

static void a_paragraph_starts_at_the_top_left_of_its_area(void)
{
    Canvas canvas = wide_canvas(0);
    label_draw_paragraph(&canvas, INK_STYLE, (Label){.area = {2, 0, 8, TALL}, .text = "AB AB"});
    CHECK_EQUAL(2, inked_lines(&canvas));
    CHECK(row_has_ink(&canvas, 0) || row_has_ink(&canvas, 1));
    CHECK_EQUAL(2 + 2, first_ink(&canvas, 1));
    CHECK_EQUAL(2 + 2, first_ink(&canvas, 4));
    CHECK(!row_has_ink(&canvas, 6));
}

static void a_paragraph_that_fits_one_line_is_drawn_like_a_label(void)
{
    Canvas paragraph = wide_canvas(0);
    Canvas label = wide_canvas(1);
    Rect area = {1, 3, 22, LINE};
    label_draw_paragraph(&paragraph, INK_STYLE, (Label){.area = area, .text = "AB B"});
    label_draw(&label, INK_STYLE, (Label){.area = area, .text = "AB B"});
    CHECK(memcmp(wide_pixels[0], wide_pixels[1], sizeof wide_pixels[0]) == 0);
    CHECK_EQUAL(1, inked_lines(&paragraph));
}

static void a_wrapped_text_that_fits_one_line_is_drawn_like_a_centred_label(void)
{
    Canvas wrapped = wide_canvas(0);
    Canvas centred = wide_canvas(1);
    Rect area = {1, 0, 22, TALL};
    label_draw_wrapped(&wrapped, INK_STYLE, (Label){.area = area, .text = "AB B"});
    label_draw(&centred, INK_STYLE,
               (Label){.area = label_centered_area(&TINY_FONT, area, "AB B"), .text = "AB B"});
    for (int index = 0; index < WIDE * TALL; index++) {
        CHECK_EQUAL(wide_pixels[1][index], wide_pixels[0][index]);
    }
    CHECK_EQUAL(1, inked_lines(&wrapped));
}

static void a_text_too_wide_for_one_line_is_drawn_on_several(void)
{
    Canvas canvas = wide_canvas(0);
    label_draw_wrapped(&canvas, INK_STYLE, (Label){.area = {0, 0, 8, TALL}, .text = "AB AB AB"});
    CHECK_EQUAL(3, inked_lines(&canvas));
    CHECK(!row_has_ink(&canvas, 0));
    CHECK(row_has_ink(&canvas, 1) || row_has_ink(&canvas, 2));
    CHECK(!row_has_ink(&canvas, 11));
}

static void every_wrapped_line_is_centred(void)
{
    Canvas canvas = wide_canvas(0);
    label_draw_wrapped(&canvas, INK_STYLE, (Label){.area = {0, 0, 12, TALL}, .text = "AB AB B"});
    CHECK_EQUAL(2, inked_lines(&canvas));
    CHECK_EQUAL(2 + 2, first_ink(&canvas, 4));
    CHECK_EQUAL(0 + 2, first_ink(&canvas, 7));
}

static void lines_that_do_not_fit_the_area_end_in_an_ellipsis_on_the_last_line(void)
{
    Canvas canvas = wide_canvas(0);
    Canvas whole = wide_canvas(1);
    label_draw_wrapped(&canvas, INK_STYLE,
                       (Label){.area = {0, 0, 8, 2 * LINE}, .text = "AB AB AB"});
    label_draw_wrapped(&whole, INK_STYLE, (Label){.area = {0, 0, 8, 2 * LINE}, .text = "AB AB"});
    CHECK_EQUAL(2, inked_lines(&canvas));
    CHECK(!row_has_ink(&canvas, 2 * LINE));
    CHECK(memcmp(wide_pixels[0], wide_pixels[1], LINE * WIDE * sizeof(Color)) == 0);
    CHECK(memcmp(wide_pixels[0] + LINE * WIDE, wide_pixels[1] + LINE * WIDE,
                 LINE * WIDE * sizeof(Color)) != 0);
}

static void an_area_lower_than_a_line_still_shows_one_line(void)
{
    Canvas canvas = wide_canvas(0);
    label_draw_wrapped(&canvas, INK_STYLE, (Label){.area = {0, 0, 8, 2}, .text = "AB AB"});
    CHECK_EQUAL(1, inked_lines(&canvas));
}

static void a_wrapped_text_never_paints_outside_its_area(void)
{
    Canvas canvas = wide_canvas(0);
    Rect area = {5, 3, 9, 6};
    label_draw_wrapped(&canvas, INK_STYLE, (Label){.area = area, .text = "ABABAB AB AB AB"});
    for (int y = 0; y < TALL; y++) {
        for (int x = 0; x < WIDE; x++) {
            bool inside = x >= 5 && x < 14 && y >= 3 && y < 9;
            CHECK(inside || canvas_pixel_at(&canvas, x, y) == BACKGROUND);
        }
    }
    CHECK_EQUAL(2, inked_lines(&canvas));
}

#define NICHI "\xE6\x97\xA5"
#define HON "\xE6\x9C\xAC"
#define GO "\xE8\xAA\x9E"
#define TOUTEN "\xE3\x80\x81"
#define OPEN_QUOTE "\xE3\x80\x8C"

/* Closing brackets and quotation marks, small kana, and signs that belong to the word before. */
static const char NEVER_FIRST[] = "’”、。々〉》」』】〓〕〗〙〛ぁぃぅぇぉっゃゅょゎゝゞ"
                                  "ァィゥェォッャュョヮ・ーヽ！），．：；？］｝";

static void a_line_may_end_after_a_hyphen_inside_a_word(void)
{
    CHECK_EQUAL(3, label_wrap_line(&TINY_FONT, "AB-AB", 10));
}

static void a_hyphen_before_a_digit_keeps_the_word_whole(void)
{
    CHECK_EQUAL(4, label_wrap_line(&TINY_FONT, "AB-1", 10));
}

static void cjk_text_breaks_between_any_two_characters(void)
{
    CHECK_EQUAL(6, label_wrap_line(&TINY_FONT, NICHI HON GO, 5));
    CHECK_EQUAL(2, label_wrap_count(&TINY_FONT, NICHI HON GO, 5));
}

/* The bytes of a line with room for two letters, when the third one is `codepoint`. */
static size_t line_before(uint32_t codepoint)
{
    char text[] = NICHI HON "..." GO;
    text[6] = (char)(0xE0 | codepoint >> 12);
    text[7] = (char)(0x80 | (codepoint >> 6 & 0x3F));
    text[8] = (char)(0x80 | (codepoint & 0x3F));
    text[9] = '\0';
    bool never_first = strstr(NEVER_FIRST, text + 6) != NULL;
    text[9] = GO[0];
    size_t length = label_wrap_line(&TINY_FONT, text, 5);
    CHECK_EQUAL(never_first ? 3 : 6, length);
    return length;
}

static void only_marks_that_belong_to_the_word_before_never_start_a_line(void)
{
    static const uint32_t ranges[][2] = {
        {0x2010, 0x2030}, {0x2E80, 0x3130}, {0x4E00, 0x4E10}, {0xFE00, 0xFFEE}};
    int kept = 0;
    for (size_t range = 0; range < sizeof ranges / sizeof ranges[0]; range++) {
        for (uint32_t code = ranges[range][0]; code < ranges[range][1]; code++) {
            kept += line_before(code) == 3;
        }
    }
    CHECK_EQUAL((sizeof NEVER_FIRST - 1) / 3, kept);
}

static void an_opening_bracket_never_ends_a_line(void)
{
    static const char *const marks[] = {"‘", "“", "〈", "《", "「", "『", "【", "〔", "〖", "（"};
    for (size_t index = 0; index < sizeof marks / sizeof marks[0]; index++) {
        char text[16];
        snprintf(text, sizeof text, NICHI NICHI "%s" HON, marks[index]);
        CHECK_EQUAL(6, label_wrap_line(&TINY_FONT, text, 7));
    }
}

static void a_line_may_end_after_a_closing_quotation_mark_or_before_an_opening_one(void)
{
    CHECK_EQUAL(9, label_wrap_line(&TINY_FONT, NICHI HON "”" GO GO, 7));
    CHECK_EQUAL(6, label_wrap_line(&TINY_FONT, NICHI HON "“" GO GO, 5));
}

static void a_line_prefers_to_end_after_a_comma_mark(void)
{
    CHECK_EQUAL(6, label_wrap_line(&TINY_FONT, NICHI TOUTEN HON GO GO, 8));
}

static void a_comma_mark_too_early_in_the_line_is_not_preferred(void)
{
    CHECK_EQUAL(12, label_wrap_line(&TINY_FONT, NICHI TOUTEN HON GO GO, 9));
}

static void the_ellipsis_follows_the_last_whole_word_that_fits(void)
{
    LabelFit fit = label_fit(&TINY_FONT, "AB AB", 15);
    CHECK_EQUAL(2, fit.byte_count);
    CHECK(fit.ellipsis);
}

static void the_ellipsis_keeps_filling_the_line_when_a_word_break_is_too_early(void)
{
    LabelFit fit = label_fit(&TINY_FONT, "A ABABABAB", 22);
    CHECK_EQUAL(6, fit.byte_count);
    CHECK(fit.ellipsis);
}

static void the_ellipsis_trims_a_trailing_separator_after_a_word(void)
{
    LabelFit fit = label_fit(&TINY_FONT, "AB - ABAB", 18);
    CHECK_EQUAL(2, fit.byte_count);
    CHECK(fit.ellipsis);
}

static void cjk_text_is_cut_for_the_ellipsis_between_characters(void)
{
    LabelFit fit = label_fit(&TINY_FONT, NICHI HON GO GO, 7);
    CHECK_EQUAL(6, fit.byte_count);
    CHECK(fit.ellipsis);
}

enum {
    FADE = 0x1234
};

static void a_fading_marquee_fades_its_cut_right_edge_but_keeps_the_first_letter(void)
{
    Canvas canvas = blank_canvas();
    Label label = {.area = {0, 0, WIDTH, HEIGHT}, .text = "ABABAB"};
    label_draw_scrolling(&canvas, INK_STYLE, label,
                         (Marquee){.gap = 2, .fade = FADE, .fades = true});
    CHECK_EQUAL(FADE, canvas_pixel_at(&canvas, WIDTH - 1, 2));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 1, 0));
}

static void a_scrolled_fading_marquee_fades_both_edges(void)
{
    Canvas canvas = blank_canvas();
    Label label = {.area = {0, 0, WIDTH, HEIGHT}, .text = "ABABAB"};
    label_draw_scrolling(&canvas, INK_STYLE, label,
                         (Marquee){.offset = 1, .gap = 2, .fade = FADE, .fades = true});
    CHECK_EQUAL(FADE, canvas_pixel_at(&canvas, 0, 2));
    CHECK_EQUAL(FADE, canvas_pixel_at(&canvas, WIDTH - 1, 2));
}

static const uint8_t THAI_BITMAP[] = {0xFF};

static const Glyph THAI_GLYPHS[] = {
    {0x0E17, 0, 1, 1, 0, 1, 4}, {0x0E19, 0, 1, 1, 0, 1, 4}, {0x0E23, 0, 1, 1, 0, 1, 4},
    {0x0E33, 0, 1, 1, 0, 1, 3}, {0x0E35, 0, 1, 1, 0, 1, 0}, {0x0E40, 0, 1, 1, 0, 1, 2},
    {0x0E48, 0, 1, 1, 0, 1, 0}, {0x0E49, 0, 1, 1, 0, 1, 0}, {0x2026, 0, 1, 1, 0, 1, 2},
};

static const Font THAI_FONT = {
    .glyphs = THAI_GLYPHS,
    .bitmap = THAI_BITMAP,
    .glyph_count = sizeof THAI_GLYPHS / sizeof THAI_GLYPHS[0],
    .bitmap_size = sizeof THAI_BITMAP,
    .ascent = 2,
    .descent = 1,
};

static void thai_wraps_between_clusters_without_splitting_marks_or_leading_vowels(void)
{
    const char *text = "\xE0\xB8\x97\xE0\xB8\xB5\xE0\xB9\x88\xE0\xB9\x80\xE0\xB8\xA3";
    CHECK_EQUAL(9, label_wrap_line(&THAI_FONT, text, 6));
    CHECK_EQUAL(2, label_wrap_count(&THAI_FONT, text, 6));

    const char *sara_am = "\xE0\xB8\x97\xE0\xB8\x99\xE0\xB9\x89\xE0\xB8\xB3";
    CHECK_EQUAL(3, label_wrap_line(&THAI_FONT, sara_am, 8));
    CHECK_EQUAL(2, label_wrap_count(&THAI_FONT, sara_am, 8));
}

static void thai_ellipsis_keeps_combining_marks_and_drops_dangling_leading_vowel(void)
{
    const char *text = "\xE0\xB8\x97\xE0\xB8\xB5\xE0\xB9\x88\xE0\xB9\x80\xE0\xB8\xA3";
    LabelFit fit = label_fit(&THAI_FONT, text, 8);
    CHECK_EQUAL(9, fit.byte_count);
    CHECK(fit.ellipsis);
}

static const Glyph LAO_GLYPHS[] = {
    {0x0E81, 0, 1, 1, 0, 1, 4}, {0x0E82, 0, 1, 1, 0, 1, 4}, {0x0EB3, 0, 1, 1, 0, 1, 3},
    {0x0EB4, 0, 1, 1, 0, 1, 0}, {0x0EBB, 0, 1, 1, 0, 1, 0}, {0x0EC0, 0, 1, 1, 0, 1, 2},
    {0x0EC8, 0, 1, 1, 0, 1, 0}, {0x2026, 0, 1, 1, 0, 1, 2},
};

static const Font LAO_FONT = {
    .glyphs = LAO_GLYPHS,
    .bitmap = THAI_BITMAP,
    .glyph_count = sizeof LAO_GLYPHS / sizeof LAO_GLYPHS[0],
    .bitmap_size = sizeof THAI_BITMAP,
    .ascent = 2,
    .descent = 1,
};

static void lao_wraps_between_clusters_without_splitting_marks_or_leading_vowels(void)
{
    const char *text = "\xE0\xBA\x81\xE0\xBA\xB4\xE0\xBB\x88\xE0\xBB\x80\xE0\xBA\x82";
    CHECK_EQUAL(9, label_wrap_line(&LAO_FONT, text, 6));
    CHECK_EQUAL(2, label_wrap_count(&LAO_FONT, text, 6));

    const char *vowel_mark = "\xE0\xBA\x81\xE0\xBA\xBB\xE0\xBA\x82";
    CHECK_EQUAL(6, label_wrap_line(&LAO_FONT, vowel_mark, 6));
    CHECK_EQUAL(2, label_wrap_count(&LAO_FONT, vowel_mark, 6));

    const char *sara_am = "\xE0\xBA\x81\xE0\xBA\x82\xE0\xBB\x88\xE0\xBA\xB3";
    CHECK_EQUAL(3, label_wrap_line(&LAO_FONT, sara_am, 8));
    CHECK_EQUAL(2, label_wrap_count(&LAO_FONT, sara_am, 8));

    LabelFit fit = label_fit(&LAO_FONT, text, 8);
    CHECK_EQUAL(9, fit.byte_count);
    CHECK(fit.ellipsis);
}

static const Glyph RTL_GLYPHS[] = {
    {0x0020, 0, 0, 0, 0, 0, 2}, {0x0025, 0, 2, 1, 0, 0, 3}, {0x002B, 0, 2, 1, 0, 2, 3},
    {0x002D, 0, 2, 1, 0, 2, 3}, {0x002F, 0, 1, 1, 0, 1, 2}, {0x0030, 0, 2, 1, 0, 1, 3},
    {0x0031, 0, 2, 1, 0, 1, 3}, {0x0032, 0, 2, 1, 0, 0, 3}, {0x0033, 0, 2, 1, 0, 1, 3},
    {0x0034, 0, 2, 1, 0, 1, 3}, {0x0035, 0, 2, 1, 0, 0, 3}, {0x003A, 0, 1, 1, 0, 1, 2},
    {0x005B, 0, 1, 1, 0, 2, 2}, {0x005D, 0, 1, 1, 0, 0, 2}, {0x05B0, 0, 0, 0, 0, 0, 0},
    {0x05D0, 0, 2, 1, 0, 2, 4}, {0x05D1, 0, 2, 1, 0, 1, 4}, {0x0627, 0, 2, 1, 0, 2, 4},
    {0x0633, 0, 2, 1, 0, 2, 4}, {0x0644, 0, 2, 1, 0, 1, 4}, {0x0645, 0, 2, 1, 0, 1, 4},
    {0x064E, 0, 0, 0, 0, 0, 0}, {0x2026, 0, 1, 1, 0, 0, 2}, {0xFE8E, 0, 2, 1, 0, 2, 2},
    {0xFEB1, 0, 2, 1, 0, 2, 4}, {0xFEB3, 0, 2, 1, 0, 2, 4}, {0xFEDE, 0, 2, 1, 0, 1, 3},
    {0xFEE0, 0, 2, 1, 0, 1, 3}, {0xFEE1, 0, 2, 1, 0, 1, 4}, {0xFEE2, 0, 2, 1, 0, 1, 4},
    {0xFEFB, 0, 2, 1, 0, 1, 4}, {0xFEFC, 0, 2, 1, 0, 1, 4},
};

static const Font RTL_FONT = {
    .glyphs = RTL_GLYPHS,
    .bitmap = THAI_BITMAP,
    .glyph_count = sizeof RTL_GLYPHS / sizeof RTL_GLYPHS[0],
    .bitmap_size = sizeof THAI_BITMAP,
    .ascent = 2,
    .descent = 1,
};

static const TextStyle RTL_STYLE = {.font = &RTL_FONT, .color = INK};

static void arabic_and_hebrew_combining_marks_stay_with_their_base_letter(void)
{
    const char *hebrew = "\xD7\x90\xD6\xB0\xD7\x91";
    LabelFit fit = label_fit(&RTL_FONT, hebrew, 6);
    CHECK_EQUAL(4, fit.byte_count);
    CHECK(fit.ellipsis);

    const char *arabic = "\xD8\xB3\xD9\x8E\xD9\x85";
    LabelFit af = label_fit(&RTL_FONT, arabic, 6);
    CHECK_EQUAL(4, af.byte_count);
    CHECK(af.ellipsis);
}

static void rtl_label_right_aligns_and_draws_in_visual_order(void)
{
    Canvas canvas = wide_canvas(0);
    label_draw(&canvas, RTL_STYLE, (Label){.area = {0, 0, 20, 3}, .text = "\xD7\x90\xD7\x91"});
    for (int y = 0; y < 3; y++) {
        for (int x = 0; x < 12; x++) {
            CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, x, y));
        }
    }
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 12, 1));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 16, 0));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 12, 0));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 16, 1));
}

static void a_right_to_left_line_with_a_narrow_digit_still_ends_at_its_right_edge(void)
{
    Glyph glyphs[sizeof RTL_GLYPHS / sizeof RTL_GLYPHS[0]];
    memcpy(glyphs, RTL_GLYPHS, sizeof glyphs);
    for (size_t index = 0; index < sizeof glyphs / sizeof glyphs[0]; index++) {
        glyphs[index].advance = glyphs[index].codepoint == '1' ? 2 : glyphs[index].advance;
    }
    Font font = RTL_FONT;
    font.glyphs = glyphs;
    TextStyle figures = {.font = &font, .color = INK, .tabular = true};
    Canvas canvas = wide_canvas(0);
    label_draw(&canvas, figures, (Label){.area = {0, 0, 20, 3}, .text = "\xD7\x90 11"});
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 16, 0));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 18, 0));
}

static void rtl_label_truncation_places_ellipsis_on_the_left(void)
{
    Canvas canvas = wide_canvas(0);
    label_draw(&canvas, RTL_STYLE,
               (Label){.area = {0, 0, 10, 3}, .text = "\xD7\x90\xD7\x91\xD7\x90\xD7\x91"});
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 0, 2));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 2, 1));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 6, 0));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 8, 2));
}

static void rtl_paragraph_wraps_logically_then_draws_each_line_right_aligned(void)
{
    Canvas canvas = wide_canvas(0);
    const char *text = "\xD7\x90\xD7\x90 \xD7\x91\xD7\x91";
    CHECK_EQUAL(4, label_wrap_line(&RTL_FONT, text, 14));
    CHECK_EQUAL(2, label_wrap_count(&RTL_FONT, text, 14));
    label_draw_paragraph(&canvas, RTL_STYLE, (Label){.area = {0, 0, 14, TALL}, .text = text});
    CHECK_EQUAL(2, inked_lines(&canvas));
    CHECK_EQUAL(6, first_ink(&canvas, 0));
    CHECK(!row_has_ink(&canvas, 1));
    CHECK(!row_has_ink(&canvas, 3));
    CHECK_EQUAL(6, first_ink(&canvas, 4));
}

static void rtl_shaped_arabic_wraps_using_shaped_width(void)
{
    const char *salam = "\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85";
    LabelFit full = label_fit(&RTL_FONT, salam, 12);
    CHECK_EQUAL(8, full.byte_count);
    CHECK(!full.ellipsis);
    LabelFit cut = label_fit(&RTL_FONT, salam, 10);
    CHECK_EQUAL(6, cut.byte_count);
    CHECK(cut.ellipsis);
}

static void rtl_marquee_starts_right_aligned_scrolls_right_and_mirrors_fades(void)
{
    Canvas still = wide_canvas(0);
    MarqueeTiming timing = {.pause_ms = 1000, .speed_px_per_s = 20, .gap_px = 4};
    label_draw_marquee(&still, RTL_STYLE,
                       (Label){.area = {0, 0, 20, 3}, .text = "\xD7\x90\xD7\x91"}, &timing, 0, FADE,
                       MARQUEE_DRAW_FADES);
    CHECK_EQUAL(12, first_ink(&still, 1));
    CHECK_EQUAL(16, first_ink(&still, 0));

    Canvas cut0 = wide_canvas(0);
    const char *long_rtl = "\xD7\x90\xD7\x91\xD7\x91\xD7\x91\xD7\x91";
    label_draw_scrolling(&cut0, RTL_STYLE, (Label){.area = {0, 0, 12, 3}, .text = long_rtl},
                         (Marquee){.offset = 0, .gap = 4, .fade = FADE, .fades = true});
    CHECK_EQUAL(FADE, canvas_pixel_at(&cut0, 0, 2));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&cut0, 11, 2));
    CHECK_EQUAL(INK, canvas_pixel_at(&cut0, 8, 0));

    Canvas cut2 = wide_canvas(1);
    label_draw_scrolling(&cut2, RTL_STYLE, (Label){.area = {0, 0, 12, 3}, .text = long_rtl},
                         (Marquee){.offset = 2, .gap = 4, .fade = FADE, .fades = true});
    CHECK_EQUAL(FADE, canvas_pixel_at(&cut2, 0, 2));
    CHECK_EQUAL(FADE, canvas_pixel_at(&cut2, 11, 2));

    Canvas shifted = wide_canvas(1);
    label_draw_scrolling(&shifted, RTL_STYLE, (Label){.area = {0, 0, 12, 3}, .text = long_rtl},
                         (Marquee){.offset = 2, .gap = 4});
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&shifted, 8, 0));
    CHECK_EQUAL(INK, canvas_pixel_at(&shifted, 10, 0));
}

static void neutral_numeric_labels_stay_left_aligned_and_ltr_under_rtl_ui(void)
{
    static uint8_t rtl_pack[TEST_PACK_CAPACITY];
    uint32_t size = test_pack_build(rtl_pack, (TestPackLanguage){"ar", "RTL", NULL});
    rtl_pack[TEST_PACK_FLAGS_FIELD] = I18N_RTL;
    test_pack_seal(rtl_pack, size);
    CHECK(i18n_attach(rtl_pack, size));
    CHECK(i18n_is_rtl());

    Canvas canvas = wide_canvas(0);
    label_draw(&canvas, RTL_STYLE, (Label){.area = {0, 0, 24, 3}, .text = "-3:45"});
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 0, 0));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 3, 1));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 11, 2));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 22, 0));

    canvas = wide_canvas(0);
    label_draw(&canvas, RTL_STYLE, (Label){.area = {0, 0, 24, 3}, .text = "+12"});
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 0, 0));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 3, 1));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 6, 2));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 22, 0));

    canvas = wide_canvas(0);
    label_draw(&canvas, RTL_STYLE, (Label){.area = {0, 0, 24, 3}, .text = "50%"});
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 0, 2));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 3, 1));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 6, 2));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 22, 2));

    canvas = wide_canvas(0);
    label_draw(&canvas, RTL_STYLE, (Label){.area = {0, 0, 24, 3}, .text = "1 / 12"});
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 0, 1));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 22, 1));

    canvas = wide_canvas(0);
    label_draw(&canvas, RTL_STYLE, (Label){.area = {0, 0, 24, 3}, .text = "[0]"});
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 0, 0));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 2, 1));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 5, 2));

    i18n_detach();
}

static void an_arabic_line_fills_the_space_after_a_short_word_with_shaped_letters(void)
{
    const char *two_words = "\xD8\xB3\xD9\x85 \xD8\xB3\xD9\x84\xD8\xA7\xD9\x85";
    LabelFit fit = label_fit(&RTL_FONT, two_words, 20);
    CHECK(fit.ellipsis);
    CHECK_EQUAL(11, fit.byte_count);
    CHECK_EQUAL(18, text_width_until(&RTL_FONT, two_words, two_words + fit.byte_count));
}

static void hebrew_truncation_prefers_whole_words_only_from_two_thirds_on(void)
{
    const char *words = "\xD7\x90\xD7\x91\xD7\x90\xD7\x91 \xD7\x90\xD7\x91\xD7\x90\xD7\x91";
    LabelFit whole = label_fit(&RTL_FONT, words, 26);
    CHECK(whole.ellipsis);
    CHECK_EQUAL(8, whole.byte_count);
    LabelFit longer = label_fit(&RTL_FONT, words, 27);
    CHECK(longer.ellipsis);
    CHECK_EQUAL(11, longer.byte_count);
}

static void a_marquee_at_rest_fades_its_end_and_shows_an_ellipsis_once_it_stops(void)
{
    MarqueeTiming timing = {.pause_ms = 1000, .speed_px_per_s = 20, .gap_px = 4};
    Label label = {.area = {0, 0, WIDTH, HEIGHT}, .text = "ABABAB"};
    Color expected[WIDTH * HEIGHT];
    Canvas fitted = canvas_make(expected, (Rect){0, 0, WIDTH, HEIGHT});
    canvas_clear(&fitted, BACKGROUND);
    label_draw(&fitted, INK_STYLE, label);
    Canvas rest = blank_canvas();
    label_draw_marquee(&rest, INK_STYLE, label, &timing, 0, FADE, MARQUEE_DRAW_FADES);
    CHECK(memcmp(pixels, expected, sizeof expected) != 0);
    CHECK_EQUAL(FADE, canvas_pixel_at(&rest, WIDTH - 1, 2));
    CHECK(canvas_pixel_at(&rest, 0, 2) != FADE);
    timing.once = true;
    Canvas stopped = blank_canvas();
    label_draw_marquee(&stopped, INK_STYLE, label, &timing, 600000, FADE, MARQUEE_DRAW_FADES);
    CHECK_EQUAL(0, memcmp(pixels, expected, sizeof expected));
    timing.once = false;

    Canvas moving = blank_canvas();
    label_draw_marquee(&moving, INK_STYLE, label, &timing, 1200, FADE, MARQUEE_DRAW_FADES);
    CHECK_EQUAL(FADE, canvas_pixel_at(&moving, 0, 2));
    CHECK_EQUAL(FADE, canvas_pixel_at(&moving, WIDTH - 1, 2));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(text_that_fits_is_kept_whole),
        TEST_CASE(text_too_wide_is_cut_to_make_room_for_the_ellipsis),
        TEST_CASE(the_cut_never_splits_a_character),
        TEST_CASE(a_width_too_small_for_any_character_keeps_only_the_ellipsis),
        TEST_CASE(the_baseline_centres_the_line_in_its_area),
        TEST_CASE(a_label_never_paints_outside_its_area),
        TEST_CASE(a_scrolling_label_shifts_its_text_and_repeats_it),
        TEST_CASE(a_centred_area_sits_in_the_middle_of_its_bounds),
        TEST_CASE(a_centred_area_is_never_wider_than_its_bounds),
        TEST_CASE(a_line_takes_the_whole_words_that_fit),
        TEST_CASE(a_word_wider_than_the_line_gets_a_line_of_its_own),
        TEST_CASE(an_empty_text_is_one_empty_line),
        TEST_CASE(lines_are_counted_by_the_words_that_fit_each),
        TEST_CASE(a_character_of_several_bytes_is_never_split_by_a_line_break),
        TEST_CASE(a_line_break_in_the_text_ends_the_line),
        TEST_CASE(a_paragraph_starts_at_the_top_left_of_its_area),
        TEST_CASE(a_paragraph_that_fits_one_line_is_drawn_like_a_label),
        TEST_CASE(a_wrapped_text_that_fits_one_line_is_drawn_like_a_centred_label),
        TEST_CASE(a_text_too_wide_for_one_line_is_drawn_on_several),
        TEST_CASE(every_wrapped_line_is_centred),
        TEST_CASE(lines_that_do_not_fit_the_area_end_in_an_ellipsis_on_the_last_line),
        TEST_CASE(an_area_lower_than_a_line_still_shows_one_line),
        TEST_CASE(a_wrapped_text_never_paints_outside_its_area),
        TEST_CASE(a_line_may_end_after_a_hyphen_inside_a_word),
        TEST_CASE(a_hyphen_before_a_digit_keeps_the_word_whole),
        TEST_CASE(cjk_text_breaks_between_any_two_characters),
        TEST_CASE(only_marks_that_belong_to_the_word_before_never_start_a_line),
        TEST_CASE(an_opening_bracket_never_ends_a_line),
        TEST_CASE(a_line_may_end_after_a_closing_quotation_mark_or_before_an_opening_one),
        TEST_CASE(a_line_prefers_to_end_after_a_comma_mark),
        TEST_CASE(a_comma_mark_too_early_in_the_line_is_not_preferred),
        TEST_CASE(the_ellipsis_follows_the_last_whole_word_that_fits),
        TEST_CASE(the_ellipsis_keeps_filling_the_line_when_a_word_break_is_too_early),
        TEST_CASE(the_ellipsis_trims_a_trailing_separator_after_a_word),
        TEST_CASE(cjk_text_is_cut_for_the_ellipsis_between_characters),
        TEST_CASE(a_fading_marquee_fades_its_cut_right_edge_but_keeps_the_first_letter),
        TEST_CASE(a_scrolled_fading_marquee_fades_both_edges),
        TEST_CASE(a_marquee_at_rest_fades_its_end_and_shows_an_ellipsis_once_it_stops),
        TEST_CASE(thai_wraps_between_clusters_without_splitting_marks_or_leading_vowels),
        TEST_CASE(thai_ellipsis_keeps_combining_marks_and_drops_dangling_leading_vowel),
        TEST_CASE(lao_wraps_between_clusters_without_splitting_marks_or_leading_vowels),
        TEST_CASE(arabic_and_hebrew_combining_marks_stay_with_their_base_letter),
        TEST_CASE(rtl_label_right_aligns_and_draws_in_visual_order),
        TEST_CASE(a_right_to_left_line_with_a_narrow_digit_still_ends_at_its_right_edge),
        TEST_CASE(rtl_label_truncation_places_ellipsis_on_the_left),
        TEST_CASE(rtl_paragraph_wraps_logically_then_draws_each_line_right_aligned),
        TEST_CASE(rtl_shaped_arabic_wraps_using_shaped_width),
        TEST_CASE(rtl_marquee_starts_right_aligned_scrolls_right_and_mirrors_fades),
        TEST_CASE(neutral_numeric_labels_stay_left_aligned_and_ltr_under_rtl_ui),
        TEST_CASE(an_arabic_line_fills_the_space_after_a_short_word_with_shaped_letters),
        TEST_CASE(hebrew_truncation_prefers_whole_words_only_from_two_thirds_on),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
