#include "check.h"
#include "ui/brand_mark.h"
#include "ui/icons.h"

enum {
    SIDE = 140,
    BACKGROUND = 0x0841,
    LIGHT = 0xEF19,
    INK = 0xFE60
};

static Color pixels[SIDE * SIDE];

static Canvas blank(Color color)
{
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, SIDE, SIDE});
    canvas_clear(&canvas, color);
    return canvas;
}

static Canvas drawn(int size)
{
    Canvas canvas = blank(BACKGROUND);
    brand_mark_draw(&canvas, (BrandMark){{0, 0, size, size}, BACKGROUND, UINT8_MAX, INK});
    return canvas;
}

static int row_ink(const Canvas *canvas, int row, int size)
{
    int count = 0;
    for (int x = 0; x < size; x++) {
        count += canvas_pixel_at(canvas, x, row) != BACKGROUND ? 1 : 0;
    }
    return count;
}

static bool row_is(const Canvas *canvas, int row, int size, Color color)
{
    for (int x = 0; x < size; x++) {
        Color pixel = canvas_pixel_at(canvas, x, row);
        if (pixel != BACKGROUND && pixel != color) {
            return false;
        }
    }
    return true;
}

static void the_header_discs_keep_two_horizon_gaps_on_whole_rows(void)
{
    static const uint8_t FOURTEEN[] = {9, 11};
    static const uint8_t TEN[] = {6, 8};
    for (int band = 0; band < 2; band++) {
        CHECK_EQUAL(FOURTEEN[band], brand_mark_gap(14, band).start);
        CHECK_EQUAL(FOURTEEN[band] + 1, brand_mark_gap(14, band).end);
        CHECK_EQUAL(TEN[band], brand_mark_gap(10, band).start);
        CHECK_EQUAL(TEN[band] + 1, brand_mark_gap(10, band).end);
    }
    Canvas canvas = drawn(14);
    CHECK_EQUAL(0, row_ink(&canvas, 9, 14));
    CHECK_EQUAL(0, row_ink(&canvas, 11, 14));
    CHECK(row_ink(&canvas, 10, 14) > 0);
    CHECK(row_ink(&canvas, 12, 14) > 0);
}

static void a_large_disc_cuts_its_gaps_where_the_website_mask_does(void)
{
    CHECK_EQUAL(59, brand_mark_gap(96, 0).start);
    CHECK_EQUAL(65, brand_mark_gap(96, 0).end);
    CHECK_EQUAL(77, brand_mark_gap(96, 1).start);
    CHECK_EQUAL(84, brand_mark_gap(96, 1).end);
}

static void a_header_disc_draws_whole_pixels_in_one_theme_ink(void)
{
    for (int size = 10; size <= 14; size += 4) {
        Canvas canvas = drawn(size);
        for (int row = 0; row < size; row++) {
            CHECK(row_is(&canvas, row, size, INK));
        }
    }
}

static void a_header_disc_is_round_and_symmetric(void)
{
    Canvas canvas = drawn(14);
    CHECK(row_ink(&canvas, 0, 14) < row_ink(&canvas, 5, 14));
    CHECK_EQUAL(14, row_ink(&canvas, 6, 14));
    for (int row = 0; row < 14; row++) {
        for (int x = 0; x < 7; x++) {
            CHECK_EQUAL(canvas_pixel_at(&canvas, x, row), canvas_pixel_at(&canvas, 13 - x, row));
        }
    }
}

static void a_large_disc_smooths_its_edges(void)
{
    Canvas canvas = drawn(96);
    bool blended = false;
    for (int x = 0; x < 96; x++) {
        Color pixel = canvas_pixel_at(&canvas, x, 20);
        blended |= pixel != BACKGROUND && pixel != INK;
    }
    CHECK(blended);
}

static void a_mark_at_no_alpha_leaves_the_surface_it_fades_from(void)
{
    Canvas canvas = blank(LIGHT);
    brand_mark_draw(&canvas, (BrandMark){{0, 0, 64, 64}, LIGHT, 0, INK});
    for (int index = 0; index < 64 * SIDE; index++) {
        CHECK_EQUAL(LIGHT, pixels[index]);
    }
}

static void the_mark_draws_only_inside_the_clip(void)
{
    Canvas whole = blank(BACKGROUND);
    Canvas strip = canvas_clipped(&whole, (Rect){0, 30, SIDE, 10});
    brand_mark_draw(&strip, (BrandMark){{0, 0, 96, 96}, BACKGROUND, UINT8_MAX, INK});
    CHECK_EQUAL(0, row_ink(&whole, 29, 96));
    CHECK(row_ink(&whole, 30, 96) > 0);
    CHECK(row_ink(&whole, 39, 96) > 0);
    CHECK_EQUAL(0, row_ink(&whole, 40, 96));
}

static void a_plain_disc_fills_a_round_without_gaps(void)
{
    Canvas canvas = blank(BACKGROUND);
    brand_mark_disc(&canvas, (Rect){10, 10, 40, 40}, INK);
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 30, 30));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 30, 36));
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 30, 44));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 11, 11));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 30, 51));
}

// How much of a pixel the disc covers, sampled on four lines like the drawing but by plain search.
static int cover_at(int size, int x, int row)
{
    int radius = size * 8;
    int cover = 0;
    for (int line = 2; line < 16; line += 4) {
        int reach = radius - row * 16 - line;
        int half = 0;
        while ((half + 1) * (half + 1) + reach * reach <= radius * radius) {
            half++;
        }
        int held = (x + 1) * 16 - (radius - half);
        cover += held < 0 ? 0 : held > 16 ? 16 : held;
    }
    return cover;
}

static void check_disc_edges(const Canvas *canvas, int size, int top)
{
    for (int row = top; row < size; row++) {
        for (int x = 0; x < size / 2; x++) {
            uint8_t alpha = (uint8_t)(cover_at(size, x, row) * COLOR_ALPHA_OPAQUE / 64);
            Color wanted = color_blend(BACKGROUND, INK, alpha);
            CHECK_EQUAL(wanted, canvas_pixel_at(canvas, x, row));
            CHECK_EQUAL(wanted, canvas_pixel_at(canvas, size - 1 - x, row));
        }
    }
}

static void every_disc_edge_covers_its_share_of_a_pixel(void)
{
    for (int size = BRAND_MARK_SMOOTH_SIZE; size <= SIDE; size += 29) {
        Canvas whole = blank(BACKGROUND);
        brand_mark_disc(&whole, (Rect){0, 0, size, size}, INK);
        check_disc_edges(&whole, size, 0);
        Canvas lower = blank(BACKGROUND);
        Canvas strip = canvas_clipped(&lower, (Rect){0, size / 3, SIDE, SIDE});
        brand_mark_disc(&strip, (Rect){0, 0, size, size}, INK);
        check_disc_edges(&lower, size, size / 3);
    }
}

static void the_logo_icon_wears_the_accent_ink(void)
{
    Canvas canvas = blank(BACKGROUND);
    icon_draw(&canvas, ICON_LOGO, (Rect){0, 0, 14, 14}, (IconInk){0xFFFF, INK});
    CHECK_EQUAL(INK, canvas_pixel_at(&canvas, 7, 3));
    CHECK_EQUAL(0, row_ink(&canvas, 9, 14));
    for (int index = 0; index < 14 * SIDE; index++) {
        CHECK(pixels[index] != 0xFFFF);
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(the_header_discs_keep_two_horizon_gaps_on_whole_rows),
        TEST_CASE(a_large_disc_cuts_its_gaps_where_the_website_mask_does),
        TEST_CASE(a_header_disc_draws_whole_pixels_in_one_theme_ink),
        TEST_CASE(a_header_disc_is_round_and_symmetric),
        TEST_CASE(a_large_disc_smooths_its_edges),
        TEST_CASE(a_mark_at_no_alpha_leaves_the_surface_it_fades_from),
        TEST_CASE(the_mark_draws_only_inside_the_clip),
        TEST_CASE(a_plain_disc_fills_a_round_without_gaps),
        TEST_CASE(every_disc_edge_covers_its_share_of_a_pixel),
        TEST_CASE(the_logo_icon_wears_the_accent_ink),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
