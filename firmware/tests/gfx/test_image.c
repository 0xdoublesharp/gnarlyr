#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "check.h"
#include "gfx/canvas.h"
#include "gfx/image.h"

enum {
    WIDTH = 16,
    HEIGHT = 10,
    BACKGROUND = 0x0101,
    PAINT = 0x7777
};

static Color pixels[WIDTH * HEIGHT];
static const Color CHECKER[4] = {0x1000, 0x2000, 0x3000, 0x4000};
static const Image TWO_BY_TWO = {.pixels = CHECKER, .width = 2, .height = 2};

static Quad flat(int x, int y, int width, int height);

static Canvas make_canvas(Rect bounds)
{
    Canvas canvas = canvas_make(pixels, bounds);
    canvas_clear(&canvas, BACKGROUND);
    return canvas;
}

static void images_with_an_empty_dimension_draw_nothing(void)
{
    Canvas canvas = make_canvas((Rect){0, 0, WIDTH, HEIGHT});
    Image image = TWO_BY_TWO;
    image.width = 0;
    image_draw_quad(&canvas, image, flat(0, 0, WIDTH, HEIGHT));
    image = TWO_BY_TWO;
    image.height = 0;
    image_draw_quad(&canvas, image, flat(0, 0, WIDTH, HEIGHT));
    for (int index = 0; index < WIDTH * HEIGHT; index++) {
        CHECK_EQUAL(BACKGROUND, pixels[index]);
    }
}

static Quad flat(int x, int y, int width, int height)
{
    return (Quad){.left = x,
                  .width = width,
                  .left_top = y,
                  .left_height = height,
                  .right_top = y,
                  .right_height = height};
}

static int column_height(const Canvas *canvas, int x)
{
    int count = 0;
    for (int y = canvas->bounds.y; y < canvas->bounds.y + canvas->bounds.height; y++) {
        count += canvas_pixel_at(canvas, x, y) != BACKGROUND ? 1 : 0;
    }
    return count;
}

static void an_image_at_its_own_size_is_copied(void)
{
    Canvas canvas = make_canvas((Rect){0, 0, WIDTH, HEIGHT});
    image_draw_quad(&canvas, TWO_BY_TWO, flat(3, 4, 2, 2));
    CHECK_EQUAL(0x1000, canvas_pixel_at(&canvas, 3, 4));
    CHECK_EQUAL(0x2000, canvas_pixel_at(&canvas, 4, 4));
    CHECK_EQUAL(0x3000, canvas_pixel_at(&canvas, 3, 5));
    CHECK_EQUAL(0x4000, canvas_pixel_at(&canvas, 4, 5));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 5, 4));
}

static void a_larger_quad_scales_the_image_up(void)
{
    Canvas canvas = make_canvas((Rect){0, 0, WIDTH, HEIGHT});
    image_draw_quad(&canvas, TWO_BY_TWO, flat(0, 0, 4, 4));
    CHECK_EQUAL(0x1000, canvas_pixel_at(&canvas, 1, 1));
    CHECK_EQUAL(0x2000, canvas_pixel_at(&canvas, 2, 1));
    CHECK_EQUAL(0x3000, canvas_pixel_at(&canvas, 1, 2));
    CHECK_EQUAL(0x4000, canvas_pixel_at(&canvas, 3, 3));
}

static void a_slanted_quad_shrinks_toward_its_far_edge(void)
{
    Canvas canvas = make_canvas((Rect){0, 0, WIDTH, HEIGHT});
    Quad quad = {
        .left = 2, .width = 8, .left_top = 1, .left_height = 8, .right_top = 3, .right_height = 4};
    image_draw_quad(&canvas, TWO_BY_TWO, quad);
    CHECK_EQUAL(8, column_height(&canvas, 2));
    CHECK(column_height(&canvas, 9) < column_height(&canvas, 5));
    CHECK(column_height(&canvas, 5) < 8);
    CHECK_EQUAL(0, column_height(&canvas, 10));
    CHECK_EQUAL(0x1000, canvas_pixel_at(&canvas, 2, 1));
}

static void smooth_scaling_blends_edges_and_preserves_solid_areas(void)
{
    static const Color edge[] = {0x0000, 0xFFFF};
    Image image = {.pixels = edge, .width = 2, .height = 1};
    Canvas canvas = make_canvas((Rect){0, 0, WIDTH, HEIGHT});
    image_draw_quad_smooth(&canvas, image, flat(1, 1, 4, 2),
                           (QuadLight){COLOR_LIGHT_FULL, COLOR_LIGHT_FULL});
    CHECK_EQUAL(0x0000, canvas_pixel_at(&canvas, 1, 1));
    CHECK_EQUAL(color_between(0x0000, 0xFFFF, 1, 4), canvas_pixel_at(&canvas, 2, 1));
    CHECK_EQUAL(color_between(0x0000, 0xFFFF, 3, 4), canvas_pixel_at(&canvas, 3, 1));
    CHECK_EQUAL(0xFFFF, canvas_pixel_at(&canvas, 4, 1));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 5, 1));
}

static void smooth_scaling_preserves_native_pixels_and_handles_empty_quads(void)
{
    Canvas canvas = make_canvas((Rect){0, 0, WIDTH, HEIGHT});
    QuadLight light = {COLOR_LIGHT_FULL, COLOR_LIGHT_FULL};
    image_draw_quad_smooth(&canvas, TWO_BY_TWO, flat(3, 4, 2, 2), light);
    CHECK_EQUAL(0x1000, canvas_pixel_at(&canvas, 3, 4));
    CHECK_EQUAL(0x2000, canvas_pixel_at(&canvas, 4, 4));
    CHECK_EQUAL(0x3000, canvas_pixel_at(&canvas, 3, 5));
    CHECK_EQUAL(0x4000, canvas_pixel_at(&canvas, 4, 5));
    image_draw_quad_smooth(&canvas, (Image){0}, flat(0, 0, 4, 4), light);
    image_draw_quad_smooth(&canvas, TWO_BY_TWO, flat(0, 0, 0, 4), light);
    image_draw_quad_smooth(&canvas, TWO_BY_TWO, flat(0, 0, 4, 0), light);
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 0, 0));
}

static void smooth_scaling_blends_rows_and_applies_light(void)
{
    static const Color edge[] = {0x0000, 0xFFFF};
    Image image = {.pixels = edge, .width = 1, .height = 2};
    Canvas canvas = make_canvas((Rect){0, 0, WIDTH, HEIGHT});
    QuadLight light = {COLOR_LIGHT_FULL / 2, COLOR_LIGHT_FULL / 2};
    image_draw_quad_smooth(&canvas, image, flat(0, 0, 2, 4), light);
    CHECK_EQUAL(0x0000, canvas_pixel_at(&canvas, 0, 0));
    Color blended = color_between(0x0000, 0xFFFF, 1, 4);
    CHECK_EQUAL(color_scale(blended, COLOR_LIGHT_FULL / 2), canvas_pixel_at(&canvas, 0, 1));
    CHECK_EQUAL(color_scale(0xFFFF, COLOR_LIGHT_FULL / 2), canvas_pixel_at(&canvas, 1, 3));
}

static void clipped_smooth_perspective_matches_the_full_render(void)
{
    static Color reference[WIDTH * HEIGHT];
    Canvas canvas = make_canvas((Rect){0, 0, WIDTH, HEIGHT});
    Quad quad = {-2, 15, -1, 12, 2, 5, false};
    QuadLight light = {100, COLOR_LIGHT_FULL};
    image_draw_quad_smooth(&canvas, TWO_BY_TWO, quad, light);
    for (int index = 0; index < WIDTH * HEIGHT; index++) {
        reference[index] = pixels[index];
    }
    canvas = make_canvas((Rect){0, 0, WIDTH, HEIGHT});
    Rect clip = {3, 2, 7, 5};
    Canvas clipped = canvas_clipped(&canvas, clip);
    image_draw_quad_smooth(&clipped, TWO_BY_TWO, quad, light);
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            bool inside = x >= 3 && x < 10 && y >= 2 && y < 7;
            CHECK_EQUAL(inside ? reference[y * WIDTH + x] : BACKGROUND,
                        canvas_pixel_at(&canvas, x, y));
        }
    }
}

static Color sample(Image image, Quad quad, int x, int y)
{
    int offset = x - quad.left;
    int top = quad.left_top + (quad.right_top - quad.left_top) * offset / quad.width;
    int height = quad.left_height + (quad.right_height - quad.left_height) * offset / quad.width;
    if (y < top || y >= top + height) {
        return BACKGROUND;
    }
    int source_x = offset * image.width / quad.width;
    int source_y = (y - top) * image.height / height;
    return image.pixels[source_y * image.width + source_x];
}

static bool quad_matches_samples(Rect bounds, Image image, Quad quad)
{
    Canvas canvas = make_canvas(bounds);
    image_draw_quad(&canvas, image, quad);
    for (int y = bounds.y; y < bounds.y + bounds.height; y++) {
        for (int x = bounds.x; x < bounds.x + bounds.width; x++) {
            bool inside = x >= quad.left && x < quad.left + quad.width;
            Color expected = inside ? sample(image, quad, x, y) : BACKGROUND;
            if (canvas_pixel_at(&canvas, x, y) != expected) {
                return false;
            }
        }
    }
    return true;
}

static void every_pixel_comes_from_its_source_pixel(void)
{
    static Color numbered[5 * 7];
    for (int index = 0; index < 5 * 7; index++) {
        numbered[index] = (Color)(0x0200 + index);
    }
    Image image = {.pixels = numbered, .width = 5, .height = 7};
    Rect strips[] = {{0, 0, WIDTH, HEIGHT}, {0, 3, WIDTH, 4}, {0, 7, WIDTH, 3}};
    Quad quads[] = {
        flat(1, 0, 13, 10),
        flat(0, 2, 16, 3),
        flat(4, -2, 3, 9),
        {.left = 1,
         .width = 11,
         .left_top = 0,
         .left_height = 10,
         .right_top = 3,
         .right_height = 4},
        {.left = -3,
         .width = 14,
         .left_top = 4,
         .left_height = 2,
         .right_top = -1,
         .right_height = 13},
    };
    for (size_t strip = 0; strip < sizeof strips / sizeof strips[0]; strip++) {
        for (size_t quad = 0; quad < sizeof quads / sizeof quads[0]; quad++) {
            CHECK(quad_matches_samples(strips[strip], image, quads[quad]));
        }
    }
}

static void drawing_stays_inside_the_clip(void)
{
    Canvas canvas = make_canvas((Rect){0, 4, WIDTH, 3});
    image_draw_quad(&canvas, TWO_BY_TWO, flat(0, 0, 10, 10));
    CHECK_EQUAL(0x1000, canvas_pixel_at(&canvas, 0, 4));
    CHECK_EQUAL(0x3000, canvas_pixel_at(&canvas, 0, 6));
}

static void a_quad_can_be_filled_with_a_color(void)
{
    Canvas canvas = make_canvas((Rect){0, 0, WIDTH, HEIGHT});
    Quad quad = {
        .left = 0, .width = 4, .left_top = 0, .left_height = 6, .right_top = 2, .right_height = 2};
    image_fill_quad(&canvas, quad, PAINT);
    CHECK_EQUAL(6, column_height(&canvas, 0));
    CHECK_EQUAL(PAINT, canvas_pixel_at(&canvas, 0, 5));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 3, 0));
}

static void an_empty_quad_draws_nothing(void)
{
    Canvas canvas = make_canvas((Rect){0, 0, WIDTH, HEIGHT});
    image_draw_quad(&canvas, TWO_BY_TWO, flat(2, 2, 0, 4));
    image_draw_quad(&canvas, TWO_BY_TWO, flat(2, 2, 4, 0));
    image_fill_quad(&canvas, flat(-8, 2, 4, 4), PAINT);
    for (int x = 0; x < WIDTH; x++) {
        CHECK_EQUAL(0, column_height(&canvas, x));
    }
}

static const Color WHITE_PIXELS[4] = {0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF};
static const Image WHITE = {.pixels = WHITE_PIXELS, .width = 2, .height = 2};

static void full_light_draws_the_image_unchanged(void)
{
    Canvas canvas = make_canvas((Rect){0, 0, WIDTH, HEIGHT});
    image_draw_quad_lit(&canvas, TWO_BY_TWO, flat(3, 4, 2, 2),
                        (QuadLight){COLOR_LIGHT_FULL, COLOR_LIGHT_FULL});
    CHECK_EQUAL(0x1000, canvas_pixel_at(&canvas, 3, 4));
    CHECK_EQUAL(0x4000, canvas_pixel_at(&canvas, 4, 5));
}

static void light_runs_from_the_left_edge_to_the_right(void)
{
    Canvas canvas = make_canvas((Rect){0, 0, WIDTH, HEIGHT});
    image_draw_quad_lit(&canvas, WHITE, flat(0, 0, 4, 2), (QuadLight){0, COLOR_LIGHT_FULL});
    CHECK_EQUAL(0x0000, canvas_pixel_at(&canvas, 0, 0));
    CHECK_EQUAL(color_scale(0xFFFF, COLOR_LIGHT_FULL / 2), canvas_pixel_at(&canvas, 2, 0));
    CHECK_EQUAL(color_scale(0xFFFF, COLOR_LIGHT_FULL * 3 / 4), canvas_pixel_at(&canvas, 3, 1));
}

static bool lit_matches_plain(Quad quad, unsigned light)
{
    static Color plain[WIDTH * HEIGHT];
    Canvas canvas = make_canvas((Rect){0, 0, WIDTH, HEIGHT});
    image_draw_quad(&canvas, TWO_BY_TWO, quad);
    for (int index = 0; index < WIDTH * HEIGHT; index++) {
        plain[index] = pixels[index];
    }
    canvas = make_canvas((Rect){0, 0, WIDTH, HEIGHT});
    image_draw_quad_lit(&canvas, TWO_BY_TWO, quad, (QuadLight){(uint16_t)light, (uint16_t)light});
    for (int index = 0; index < WIDTH * HEIGHT; index++) {
        Color expected = plain[index] == BACKGROUND ? BACKGROUND : color_scale(plain[index], light);
        if (pixels[index] != expected) {
            return false;
        }
    }
    return true;
}

static void a_lit_quad_samples_the_image_like_a_plain_one(void)
{
    CHECK(lit_matches_plain(flat(1, 1, 7, 7), 200));
    CHECK(lit_matches_plain(flat(2, 0, 3, 9), 100));
    Quad slanted = {
        .left = 0, .width = 9, .left_top = 0, .left_height = 10, .right_top = 3, .right_height = 4};
    CHECK(lit_matches_plain(slanted, 255));
}

static void a_reflection_of_a_tall_quad_walks_up_the_image(void)
{
    Canvas canvas = make_canvas((Rect){0, 0, WIDTH, HEIGHT});
    QuadLight light = {COLOR_LIGHT_FULL, COLOR_LIGHT_FULL};
    image_draw_reflection(&canvas, TWO_BY_TWO, flat(0, 0, 2, 4), light, 4);
    CHECK_EQUAL(0x3000, canvas_pixel_at(&canvas, 0, 4));
    CHECK_EQUAL(color_scale(0x3000, COLOR_LIGHT_FULL * 3 / 4), canvas_pixel_at(&canvas, 0, 5));
    CHECK_EQUAL(color_scale(0x1000, COLOR_LIGHT_FULL / 2), canvas_pixel_at(&canvas, 0, 6));
    CHECK_EQUAL(color_scale(0x1000, COLOR_LIGHT_FULL / 4), canvas_pixel_at(&canvas, 0, 7));
}

enum {
    TALL_ROWS = 56,
    TALL_CANVAS = 170
};

static Color tall_pixels[TALL_CANVAS];

static Image tall_column(void)
{
    static Color rows[TALL_ROWS];
    for (int row = 0; row < TALL_ROWS; row++) {
        rows[row] = (Color)(row + 1);
    }
    return (Image){.pixels = rows, .width = 1, .height = TALL_ROWS};
}

static bool column_samples_exact_rows(int height)
{
    Canvas canvas = canvas_make(tall_pixels, (Rect){0, 0, 1, TALL_CANVAS});
    canvas_clear(&canvas, BACKGROUND);
    image_draw_quad(&canvas, tall_column(), flat(0, 0, 1, height));
    for (int y = 0; y < height; y++) {
        if (tall_pixels[y] != (Color)(y * TALL_ROWS / height + 1)) {
            return false;
        }
    }
    return tall_pixels[height] == BACKGROUND;
}

static bool reflection_samples_exact_rows(int height, int rows)
{
    Canvas canvas = canvas_make(tall_pixels, (Rect){0, 0, 1, TALL_CANVAS});
    canvas_clear(&canvas, BACKGROUND);
    image_draw_reflection(&canvas, tall_column(), flat(0, 0, 1, height),
                          (QuadLight){COLOR_LIGHT_FULL, COLOR_LIGHT_FULL}, rows);
    for (int step = 0; step < rows; step++) {
        int row = TALL_ROWS - 1 - step * TALL_ROWS / height;
        Color source = (Color)((row < 0 ? 0 : row) + 1);
        unsigned light = (COLOR_LIGHT_FULL << COLOR_LIGHT_SHIFT) -
                         (COLOR_LIGHT_FULL << COLOR_LIGHT_SHIFT) / (unsigned)rows * (unsigned)step;
        if (tall_pixels[height + step] != color_scale(source, light >> COLOR_LIGHT_SHIFT)) {
            return false;
        }
    }
    return true;
}

static void every_scaled_height_samples_the_exact_rows(void)
{
    for (int height = 1; height < TALL_CANVAS; height++) {
        CHECK(column_samples_exact_rows(height));
    }
}

static void reflections_sample_the_exact_mirrored_rows(void)
{
    CHECK(reflection_samples_exact_rows(104, 34));
    CHECK(reflection_samples_exact_rows(78, 34));
    CHECK(reflection_samples_exact_rows(112, 34));
    CHECK(reflection_samples_exact_rows(20, 34));
}

static void a_reflection_mirrors_the_image_below_and_fades(void)
{
    Canvas canvas = make_canvas((Rect){0, 0, WIDTH, HEIGHT});
    QuadLight light = {COLOR_LIGHT_FULL, COLOR_LIGHT_FULL};
    image_draw_reflection(&canvas, TWO_BY_TWO, flat(3, 2, 2, 2), light, 2);
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 3, 3));
    CHECK_EQUAL(0x3000, canvas_pixel_at(&canvas, 3, 4));
    CHECK_EQUAL(0x4000, canvas_pixel_at(&canvas, 4, 4));
    CHECK_EQUAL(color_scale(0x1000, COLOR_LIGHT_FULL / 2), canvas_pixel_at(&canvas, 3, 5));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 3, 6));
}

static void a_reflection_stays_inside_the_clip(void)
{
    Canvas canvas = make_canvas((Rect){0, 0, WIDTH, 5});
    image_draw_reflection(&canvas, TWO_BY_TWO, flat(3, 2, 2, 2),
                          (QuadLight){COLOR_LIGHT_FULL, COLOR_LIGHT_FULL}, 4);
    CHECK_EQUAL(0x3000, canvas_pixel_at(&canvas, 3, 4));
}

static void bicubic_cover_preserves_solids_corners_and_matches_clipped_strips(void)
{
    Color solid[16];
    for (int index = 0; index < 16; index++) {
        solid[index] = COLOR_RGB(140, 92, 204);
    }
    Image flat_image = {.pixels = solid, .width = 4, .height = 4};
    Canvas canvas = make_canvas((Rect){0, 0, WIDTH, HEIGHT});
    image_draw_cover_bicubic(&canvas, flat_image, (Rect){1, 1, 12, 8});
    for (int y = 1; y < 9; y++) {
        for (int x = 1; x < 13; x++) {
            CHECK_EQUAL(solid[0], canvas_pixel_at(&canvas, x, y));
        }
    }
    Color pattern[16] = {
        COLOR_RGB(255, 0, 0),     COLOR_RGB(200, 40, 0),   COLOR_RGB(40, 200, 0),
        COLOR_RGB(0, 255, 0),     COLOR_RGB(180, 0, 60),   COLOR_RGB(120, 120, 120),
        COLOR_RGB(80, 160, 80),   COLOR_RGB(0, 180, 120),  COLOR_RGB(60, 0, 180),
        COLOR_RGB(90, 90, 200),   COLOR_RGB(40, 120, 220), COLOR_RGB(0, 80, 255),
        COLOR_RGB(0, 0, 255),     COLOR_RGB(80, 0, 220),   COLOR_RGB(160, 80, 200),
        COLOR_RGB(255, 255, 255),
    };
    Image grid = {.pixels = pattern, .width = 4, .height = 4};
    Canvas full = make_canvas((Rect){0, 0, WIDTH, HEIGHT});
    image_draw_cover_bicubic(&full, grid, (Rect){0, 0, WIDTH, HEIGHT});
    CHECK_EQUAL(pattern[0], canvas_pixel_at(&full, 0, 0));
    CHECK_EQUAL(pattern[3], canvas_pixel_at(&full, WIDTH - 1, 0));
    CHECK_EQUAL(pattern[12], canvas_pixel_at(&full, 0, HEIGHT - 1));
    CHECK_EQUAL(pattern[15], canvas_pixel_at(&full, WIDTH - 1, HEIGHT - 1));
    Color reference[WIDTH * HEIGHT];
    for (int index = 0; index < WIDTH * HEIGHT; index++) {
        reference[index] = pixels[index];
    }
    for (int strip_y = 0; strip_y < HEIGHT; strip_y += 3) {
        int strip_h = strip_y + 3 <= HEIGHT ? 3 : HEIGHT - strip_y;
        Canvas strip = make_canvas((Rect){0, strip_y, WIDTH, strip_h});
        image_draw_cover_bicubic(&strip, grid, (Rect){0, 0, WIDTH, HEIGHT});
        for (int y = strip_y; y < strip_y + strip_h; y++) {
            for (int x = 0; x < WIDTH; x++) {
                CHECK_EQUAL(reference[y * WIDTH + x], canvas_pixel_at(&strip, x, y));
            }
        }
    }
}

static const TileLight FULL_LIGHT = {.level = COLOR_LIGHT_FULL,
                                     .clear = 1000,
                                     .dark = 1001,
                                     .hidden_first = 1000,
                                     .hidden_last = -1000};

static void coarse_quads_cover_the_same_pixels_in_pairs(void)
{
    Quad quad = {1, 5, 1, 4, 1, 4, true};
    QuadLight light = {128, 128};
    Canvas canvas = make_canvas((Rect){0, 0, WIDTH, HEIGHT});
    image_draw_quad_lit(&canvas, TWO_BY_TWO, quad, light);
    image_draw_reflection(&canvas, TWO_BY_TWO, quad, light, 2);
    for (int y = 1; y < 7; y++) {
        CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 0, y));
        CHECK(canvas_pixel_at(&canvas, 5, y) != BACKGROUND);
        CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 6, y));
        CHECK_EQUAL(canvas_pixel_at(&canvas, 1, y), canvas_pixel_at(&canvas, 2, y));
        CHECK_EQUAL(canvas_pixel_at(&canvas, 3, y), canvas_pixel_at(&canvas, 4, y));
    }
}

static ImageTile tile_of(const Image *image, Rect area, const TileLight *light)
{
    return (ImageTile){.rows = image_tile_rows,
                       .context = (void *)(uintptr_t)image,
                       .source = image->width,
                       .pixels = 1,
                       .area = area,
                       .light = light};
}

static void a_tile_at_its_own_size_is_copied(void)
{
    Canvas canvas = make_canvas((Rect){0, 0, WIDTH, HEIGHT});
    ImageTile tile = tile_of(&TWO_BY_TWO, (Rect){1, 1, 2, 2}, &FULL_LIGHT);
    CHECK(image_draw_tile(&canvas, &tile, tile.area));
    for (int y = 0; y < 2; y++) {
        for (int x = 0; x < 2; x++) {
            CHECK_EQUAL(CHECKER[y * 2 + x], canvas_pixel_at(&canvas, 1 + x, 1 + y));
        }
    }
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 0, 0));
    CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, 3, 3));
}

static void a_tile_drawn_in_strips_matches_the_whole(void)
{
    static Color whole[WIDTH * HEIGHT];
    TileLight light = {
        .level = 200, .clear = 2, .dark = HEIGHT, .hidden_first = 1000, .hidden_last = -1000};
    for (int across = 0; across < 2; across++) {
        light.across = across != 0;
        ImageTile tile = tile_of(&TWO_BY_TWO, (Rect){0, 0, HEIGHT, HEIGHT}, &light);
        Canvas canvas = make_canvas((Rect){0, 0, WIDTH, HEIGHT});
        CHECK(image_draw_tile(&canvas, &tile, tile.area));
        memcpy(whole, pixels, sizeof whole);
        canvas_clear(&canvas, BACKGROUND);
        for (int y = 0; y < HEIGHT; y++) {
            for (int x = 0; x < WIDTH; x += 3) {
                CHECK(image_draw_tile(&canvas, &tile, (Rect){x, y, 3, 1}));
            }
        }
        CHECK(memcmp(whole, pixels, sizeof whole) == 0);
    }
}

static void a_tile_in_blocks_is_the_same_however_it_is_cut(void)
{
    static Color whole[WIDTH * HEIGHT];
    ImageTile tile = tile_of(&TWO_BY_TWO, (Rect){1, 1, HEIGHT - 2, HEIGHT - 2}, &FULL_LIGHT);
    tile.pixels = 2;
    Canvas canvas = make_canvas((Rect){0, 0, WIDTH, HEIGHT});
    CHECK(image_draw_tile(&canvas, &tile, tile.area));
    CHECK_EQUAL(canvas_pixel_at(&canvas, 1, 1), canvas_pixel_at(&canvas, 2, 2));
    memcpy(whole, pixels, sizeof whole);
    canvas_clear(&canvas, BACKGROUND);
    for (int y = 0; y < HEIGHT; y++) {
        CHECK(image_draw_tile(&canvas, &tile, (Rect){0, y, WIDTH, 1}));
    }
    CHECK(memcmp(whole, pixels, sizeof whole) == 0);
    for (int y = 0; y < HEIGHT; y++) {
        CHECK_EQUAL(BACKGROUND, canvas_pixel_at(&canvas, HEIGHT - 1, y));
    }
}

static void a_tile_fades_to_nothing_along_its_axis(void)
{
    static const Color DOT_PIXEL[] = {0xFFFF};
    static const Image DOT = {.pixels = DOT_PIXEL, .width = 1, .height = 1};
    TileLight light = {.level = COLOR_LIGHT_FULL,
                       .clear = 0,
                       .dark = HEIGHT - 1,
                       .hidden_first = 1000,
                       .hidden_last = -1000};
    ImageTile tile = tile_of(&DOT, (Rect){0, 0, HEIGHT, HEIGHT}, &light);
    Canvas canvas = make_canvas((Rect){0, 0, WIDTH, HEIGHT});
    CHECK(image_draw_tile(&canvas, &tile, tile.area));
    CHECK_EQUAL(0xFFFF, canvas_pixel_at(&canvas, 0, 0));
    CHECK_EQUAL(0, canvas_pixel_at(&canvas, 0, HEIGHT - 1));
    for (int y = 1; y < HEIGHT; y++) {
        CHECK(canvas_pixel_at(&canvas, 0, y) <= canvas_pixel_at(&canvas, 0, y - 1));
    }
}

static const Color *no_rows(void *context, int row)
{
    (void)context;
    (void)row;
    return NULL;
}

static void a_tile_whose_rows_cannot_be_read_says_so(void)
{
    Canvas canvas = make_canvas((Rect){0, 0, WIDTH, HEIGHT});
    ImageTile tile = tile_of(&TWO_BY_TWO, (Rect){0, 0, 4, 4}, &FULL_LIGHT);
    tile.rows = no_rows;
    CHECK(!image_draw_tile(&canvas, &tile, tile.area));
    CHECK(image_draw_tile(&canvas, &tile, (Rect){WIDTH, 0, 4, 4}));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(images_with_an_empty_dimension_draw_nothing),
        TEST_CASE(an_image_at_its_own_size_is_copied),
        TEST_CASE(coarse_quads_cover_the_same_pixels_in_pairs),
        TEST_CASE(a_tile_at_its_own_size_is_copied),
        TEST_CASE(a_tile_drawn_in_strips_matches_the_whole),
        TEST_CASE(a_tile_in_blocks_is_the_same_however_it_is_cut),
        TEST_CASE(a_tile_fades_to_nothing_along_its_axis),
        TEST_CASE(a_tile_whose_rows_cannot_be_read_says_so),
        TEST_CASE(a_larger_quad_scales_the_image_up),
        TEST_CASE(a_slanted_quad_shrinks_toward_its_far_edge),
        TEST_CASE(smooth_scaling_blends_edges_and_preserves_solid_areas),
        TEST_CASE(smooth_scaling_preserves_native_pixels_and_handles_empty_quads),
        TEST_CASE(smooth_scaling_blends_rows_and_applies_light),
        TEST_CASE(clipped_smooth_perspective_matches_the_full_render),
        TEST_CASE(bicubic_cover_preserves_solids_corners_and_matches_clipped_strips),
        TEST_CASE(every_pixel_comes_from_its_source_pixel),
        TEST_CASE(drawing_stays_inside_the_clip),
        TEST_CASE(a_quad_can_be_filled_with_a_color),
        TEST_CASE(an_empty_quad_draws_nothing),
        TEST_CASE(full_light_draws_the_image_unchanged),
        TEST_CASE(light_runs_from_the_left_edge_to_the_right),
        TEST_CASE(a_reflection_mirrors_the_image_below_and_fades),
        TEST_CASE(a_reflection_stays_inside_the_clip),
        TEST_CASE(a_lit_quad_samples_the_image_like_a_plain_one),
        TEST_CASE(every_scaled_height_samples_the_exact_rows),
        TEST_CASE(reflections_sample_the_exact_mirrored_rows),
        TEST_CASE(a_reflection_of_a_tall_quad_walks_up_the_image),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
