#include <stdbool.h>

#include "check.h"
#include "gfx/gradient.h"

enum {
    WIDTH = 8,
    HEIGHT = 12,
    PIXEL_COUNT = WIDTH * HEIGHT,
    TOP = 0x4A69,
    BOTTOM = 0x1082,
    UNTOUCHED = 0xFFFF,
    HALF_ROWS = HEIGHT / 2
};

static Color pixels[PIXEL_COUNT];
static Color reference[PIXEL_COUNT];

static Canvas blank_canvas(Color *store)
{
    for (int index = 0; index < PIXEL_COUNT; index++) {
        store[index] = UNTOUCHED;
    }
    return canvas_make(store, (Rect){0, 0, WIDTH, HEIGHT});
}

static int count_in_row(int y, Color color)
{
    int count = 0;
    for (int x = 0; x < WIDTH; x++) {
        count += pixels[y * WIDTH + x] == color;
    }
    return count;
}

static void the_first_and_last_rows_keep_their_exact_colors(void)
{
    Canvas canvas = blank_canvas(pixels);
    gradient_fill(&canvas, (Rect){0, 0, WIDTH, HEIGHT}, TOP, BOTTOM);
    CHECK_EQUAL(WIDTH, count_in_row(0, TOP));
    CHECK_EQUAL(WIDTH, count_in_row(HEIGHT - 1, BOTTOM));
}

static void a_gradient_between_equal_colors_stays_flat(void)
{
    Canvas canvas = blank_canvas(pixels);
    gradient_fill(&canvas, (Rect){0, 0, WIDTH, HEIGHT}, TOP, TOP);
    for (int y = 0; y < HEIGHT; y++) {
        CHECK_EQUAL(WIDTH, count_in_row(y, TOP));
    }
}

static void a_row_half_a_level_along_mixes_both_levels_equally(void)
{
    for (int y = 1; y < HEIGHT - 1; y++) {
        Canvas canvas = blank_canvas(pixels);
        gradient_fill(&canvas, (Rect){0, y - 1, WIDTH, 3}, 0x0000, 0x0001);
        CHECK_EQUAL(WIDTH / 2, count_in_row(y, 0x0001));
        CHECK_EQUAL(WIDTH / 2, count_in_row(y, 0x0000));
    }
}

static void a_single_row_uses_the_bottom_color(void)
{
    Canvas canvas = blank_canvas(pixels);
    gradient_fill(&canvas, (Rect){0, 2, WIDTH, 1}, TOP, BOTTOM);
    CHECK_EQUAL(WIDTH, count_in_row(2, BOTTOM));
    CHECK_EQUAL(WIDTH, count_in_row(1, UNTOUCHED));
}

static void strips_drawn_separately_match_one_whole_drawing(void)
{
    Rect area = {0, 0, WIDTH, HEIGHT};
    Canvas whole = blank_canvas(reference);
    gradient_fill(&whole, area, TOP, BOTTOM);
    blank_canvas(pixels);
    Canvas upper = canvas_make(pixels, (Rect){0, 0, WIDTH, HALF_ROWS});
    Canvas lower = canvas_make(pixels + HALF_ROWS * WIDTH, (Rect){0, HALF_ROWS, WIDTH, HALF_ROWS});
    gradient_fill(&upper, area, TOP, BOTTOM);
    gradient_fill(&lower, area, TOP, BOTTOM);
    for (int index = 0; index < PIXEL_COUNT; index++) {
        CHECK_EQUAL(reference[index], pixels[index]);
    }
}

static void a_clipped_gradient_only_paints_inside_the_clip(void)
{
    Canvas canvas = blank_canvas(pixels);
    Canvas clipped = canvas_clipped(&canvas, (Rect){2, 3, 3, 4});
    gradient_fill(&clipped, (Rect){0, 0, WIDTH, HEIGHT}, TOP, BOTTOM);
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            bool inside = x >= 2 && x < 5 && y >= 3 && y < 7;
            CHECK_EQUAL(inside, pixels[y * WIDTH + x] != UNTOUCHED);
        }
    }
}

static void every_alignment_phase_and_width_matches_an_unclipped_gradient(void)
{
    enum {
        SPAN_WIDTH = 13,
        SPAN_HEIGHT = 8
    };
    static Color expected[SPAN_WIDTH * SPAN_HEIGHT];
    static Color scratch[SPAN_WIDTH * SPAN_HEIGHT];
    Rect area = {0, 0, SPAN_WIDTH, SPAN_HEIGHT};
    Canvas whole = canvas_make(expected, area);
    for (int y = 0; y < SPAN_HEIGHT; y++) {
        for (int col = 0; col < SPAN_WIDTH; col++) {
            Canvas single = canvas_clipped(&whole, (Rect){col, y, 1, 1});
            gradient_fill(&single, area, TOP, BOTTOM);
        }
    }
    for (int x = 0; x < 5; x++) {
        for (int width = 1; width <= SPAN_WIDTH - x; width++) {
            for (int index = 0; index < SPAN_WIDTH * SPAN_HEIGHT; index++) {
                scratch[index] = UNTOUCHED;
            }
            Canvas canvas = canvas_make(scratch, area);
            Canvas clipped = canvas_clipped(&canvas, (Rect){x, 1, width, SPAN_HEIGHT - 2});
            gradient_fill(&clipped, area, TOP, BOTTOM);
            for (int y = 0; y < SPAN_HEIGHT; y++) {
                for (int col = 0; col < SPAN_WIDTH; col++) {
                    bool inside = col >= x && col < x + width && y >= 1 && y < SPAN_HEIGHT - 1;
                    Color want = inside ? expected[y * SPAN_WIDTH + col] : UNTOUCHED;
                    CHECK_EQUAL(want, scratch[y * SPAN_WIDTH + col]);
                }
            }
        }
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(the_first_and_last_rows_keep_their_exact_colors),
        TEST_CASE(a_gradient_between_equal_colors_stays_flat),
        TEST_CASE(a_row_half_a_level_along_mixes_both_levels_equally),
        TEST_CASE(a_single_row_uses_the_bottom_color),
        TEST_CASE(strips_drawn_separately_match_one_whole_drawing),
        TEST_CASE(a_clipped_gradient_only_paints_inside_the_clip),
        TEST_CASE(every_alignment_phase_and_width_matches_an_unclipped_gradient),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
