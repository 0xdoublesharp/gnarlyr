#include "gfx/image.h"

#include "image_columns.h"

enum {
    SMOOTH_SHIFT = 8,
    SMOOTH_ONE = 1 << SMOOTH_SHIFT,
    SMOOTH_MASK = SMOOTH_ONE - 1
};

static unsigned light_at(QuadLight light, Column column, int quad_width)
{
    return (unsigned)image_interpolate(light.left, light.right, column.offset, quad_width);
}

static void draw_lit_column(Canvas *canvas, Column column, const Image *image, int quad_width,
                            unsigned light)
{
    Rect clip = canvas->clip;
    int first = image_max(column.top, clip.y);
    int last = image_min(column.top + column.height, clip.y + clip.height);
    if (first >= last) {
        return;
    }
    int stride = canvas->bounds.width;
    int width = image->width;
    Sampler sampler = image_sampler_at(&column, image, quad_width, first - column.top);
    Color *target = image_pixel_address(canvas, column.x, first);
    for (int count = last - first; count > 0; count--) {
        *target =
            color_scale(sampler.column[(int)(sampler.position >> IMAGE_STEP_SHIFT) * width], light);
        target += stride;
        sampler.position += sampler.step;
    }
}

static void draw_reflected_column(Canvas *canvas, Column column, const Image *image, int quad_width,
                                  unsigned light, int rows)
{
    Rect clip = canvas->clip;
    int top = column.top + column.height;
    int first = image_max(top, clip.y);
    int last = image_min(top + rows, clip.y + clip.height);
    if (first >= last) {
        return;
    }
    int skip = first - top;
    int stride = canvas->bounds.width;
    int width = image->width;
    int last_row = image->height - 1;
    Sampler sampler = image_sampler_at(&column, image, quad_width, skip);
    uint32_t fade_step = ((uint32_t)light << COLOR_LIGHT_SHIFT) / (uint32_t)rows;
    uint32_t faded = ((uint32_t)light << COLOR_LIGHT_SHIFT) - fade_step * (uint32_t)skip;
    Color *target = image_pixel_address(canvas, column.x, first);
    for (int count = last - first; count > 0; count--) {
        int row = image_max(last_row - (int)(sampler.position >> IMAGE_STEP_SHIFT), 0);
        *target = color_scale(sampler.column[row * width], faded >> COLOR_LIGHT_SHIFT);
        target += stride;
        sampler.position += sampler.step;
        faded -= fade_step;
    }
}

static void fill_column(Canvas *canvas, Column column, Color color)
{
    Rect clip = canvas->clip;
    int first = image_max(column.top, clip.y);
    int last = image_min(column.top + column.height, clip.y + clip.height);
    for (int y = first; y < last; y++) {
        *image_pixel_address(canvas, column.x, y) = color;
    }
}

void image_draw_quad_lit(Canvas *canvas, Image image, Quad quad, QuadLight light)
{
    if (light.left >= COLOR_LIGHT_FULL && light.right >= COLOR_LIGHT_FULL) {
        image_draw_quad(canvas, image, quad);
        return;
    }
    int first = 0;
    int last = 0;
    if (image.width <= 0 || image.height <= 0 || !image_quad_visible(canvas, quad, &first, &last)) {
        return;
    }
    for (int x = first; x < last; x++) {
        Column column = image_column_at(quad, x);
        if (column.height > 0) {
            draw_lit_column(canvas, column, &image, quad.width,
                            light_at(light, column, quad.width));
        }
    }
}

void image_draw_reflection(Canvas *canvas, Image image, Quad quad, QuadLight light, int rows)
{
    int first = 0;
    int last = 0;
    if (rows <= 0 || image.width <= 0 || image.height <= 0 ||
        !image_quad_visible(canvas, quad, &first, &last)) {
        return;
    }
    for (int x = first; x < last; x++) {
        Column column = image_column_at(quad, x);
        if (column.height > 0) {
            draw_reflected_column(canvas, column, &image, quad.width,
                                  light_at(light, column, quad.width), rows);
        }
    }
}

static int smooth_coordinate(int offset, int source_size, int target_size)
{
    int center = (2 * offset + 1) * source_size * (SMOOTH_ONE / 2) / target_size;
    return image_min(image_max(center - SMOOTH_ONE / 2, 0), (source_size - 1) * SMOOTH_ONE);
}

static Color smooth_mix(Color first, Color last, int fraction)
{
    uint32_t mask = 0x07E0F81Fu;
    uint32_t from = ((uint32_t)first | (uint32_t)first << 16) & mask;
    uint32_t to = ((uint32_t)last | (uint32_t)last << 16) & mask;
    unsigned weight = (unsigned)fraction >> 3;
    uint32_t mixed = ((from * (32u - weight) + to * weight) >> 5) & mask;
    return (Color)(mixed | mixed >> 16);
}

static Color smooth_sample(const Image *image, int x, int y)
{
    int left = x >> SMOOTH_SHIFT;
    int top = y >> SMOOTH_SHIFT;
    int right = image_min(left + 1, image->width - 1);
    int bottom = image_min(top + 1, image->height - 1);
    Color first = smooth_mix(image->pixels[top * image->width + left],
                             image->pixels[top * image->width + right], x & SMOOTH_MASK);
    Color last = smooth_mix(image->pixels[bottom * image->width + left],
                            image->pixels[bottom * image->width + right], x & SMOOTH_MASK);
    return smooth_mix(first, last, y & SMOOTH_MASK);
}

typedef struct SmoothColumn {
    int source_x;
    unsigned light;
} SmoothColumn;

static void draw_smooth_column(Canvas *canvas, Column column, const Image *image, SmoothColumn ink)
{
    int first = image_max(column.top, canvas->clip.y);
    int last = image_min(column.top + column.height, canvas->clip.y + canvas->clip.height);
    for (int y = first; y < last; y++) {
        int source_y = smooth_coordinate(y - column.top, image->height, column.height);
        Color color = smooth_sample(image, ink.source_x, source_y);
        *image_pixel_address(canvas, column.x, y) = color_scale(color, ink.light);
    }
}

void image_draw_quad_smooth(Canvas *canvas, Image image, Quad quad, QuadLight light)
{
    int first = 0;
    int last = 0;
    if (image.width <= 0 || image.height <= 0 || !image_quad_visible(canvas, quad, &first, &last)) {
        return;
    }
    for (int x = first; x < last; x++) {
        Column column = image_column_at(quad, x);
        if (column.height > 0) {
            SmoothColumn ink = {smooth_coordinate(column.offset, image.width, quad.width),
                                light_at(light, column, quad.width)};
            draw_smooth_column(canvas, column, &image, ink);
        }
    }
}

static void cubic_weights(int fraction, int weights[4])
{
    int square = (fraction * fraction + SMOOTH_ONE / 2) >> SMOOTH_SHIFT;
    int cube = (square * fraction + SMOOTH_ONE / 2) >> SMOOTH_SHIFT;
    weights[0] = (-fraction + 2 * square - cube) >> 1;
    weights[2] = (fraction + 4 * square - 3 * cube) >> 1;
    weights[3] = (-square + cube) >> 1;
    weights[1] = SMOOTH_ONE - weights[0] - weights[2] - weights[3];
}

static int clamp_channel(int value, int limit)
{
    return value < 0 ? 0 : value > limit ? limit : value;
}

static void cubic_row_sample(const Image *image, int row, const int xs[4], const int wx[4],
                             int16_t out[3])
{
    const Color *line = image->pixels + row * image->width;
    int red = 0;
    int green = 0;
    int blue = 0;
    for (int tap = 0; tap < 4; tap++) {
        Color sample = line[xs[tap]];
        int weight = wx[tap];
        red += weight * (int)((sample >> 11) & 31u);
        green += weight * (int)((sample >> 5) & 63u);
        blue += weight * (int)(sample & 31u);
    }
    out[0] = (int16_t)((red + 8) >> 4);
    out[1] = (int16_t)((green + 8) >> 4);
    out[2] = (int16_t)((blue + 8) >> 4);
}

static void draw_cubic_column(Canvas *canvas, const Image *image, Rect area, Rect visible, int x)
{
    int sx = smooth_coordinate(x - area.x, image->width, area.width);
    int ix = sx >> SMOOTH_SHIFT;
    int last_x = image->width - 1;
    int xs[4] = {image_max(ix - 1, 0), ix, image_min(ix + 1, last_x), image_min(ix + 2, last_x)};
    int wx[4];
    cubic_weights(sx & SMOOTH_MASK, wx);
    int cached_y[4] = {-1, -1, -1, -1};
    int16_t cached_rgb[4][3];
    int last_y = image->height - 1;
    int stride = canvas->bounds.width;
    Color *target = image_pixel_address(canvas, x, visible.y);
    for (int y = visible.y; y < visible.y + visible.height; y++) {
        int sy = smooth_coordinate(y - area.y, image->height, area.height);
        int iy = sy >> SMOOTH_SHIFT;
        int ys[4] = {image_max(iy - 1, 0), iy, image_min(iy + 1, last_y),
                     image_min(iy + 2, last_y)};
        int wy[4];
        cubic_weights(sy & SMOOTH_MASK, wy);
        int red = 0;
        int green = 0;
        int blue = 0;
        for (int tap = 0; tap < 4; tap++) {
            int row = ys[tap];
            int slot = row & 3;
            if (cached_y[slot] != row) {
                cubic_row_sample(image, row, xs, wx, cached_rgb[slot]);
                cached_y[slot] = row;
            }
            int weight = wy[tap];
            red += weight * cached_rgb[slot][0];
            green += weight * cached_rgb[slot][1];
            blue += weight * cached_rgb[slot][2];
        }
        int r = clamp_channel((red + 2048) >> 12, 31);
        int g = clamp_channel((green + 2048) >> 12, 63);
        int b = clamp_channel((blue + 2048) >> 12, 31);
        *target = (Color)(r << 11 | g << 5 | b);
        target += stride;
    }
}

void image_draw_cover_bicubic(Canvas *canvas, Image image, Rect area)
{
    if (image.width <= 0 || image.height <= 0 || area.width <= 0 || area.height <= 0) {
        return;
    }
    if (area.width == image.width && area.height == image.height) {
        Quad native = {area.x, area.width, area.y, area.height, area.y, area.height};
        image_draw_quad(canvas, image, native);
        return;
    }
    Rect visible = rect_intersection(canvas->clip, area);
    if (rect_is_empty(visible)) {
        return;
    }
    for (int x = visible.x; x < visible.x + visible.width; x++) {
        draw_cubic_column(canvas, &image, area, visible, x);
    }
}

void image_fill_quad(Canvas *canvas, Quad quad, Color color)
{
    int first = 0;
    int last = 0;
    if (!image_quad_visible(canvas, quad, &first, &last)) {
        return;
    }
    for (int x = first; x < last; x++) {
        Column column = image_column_at(quad, x);
        if (column.height > 0) {
            fill_column(canvas, column, color);
        }
    }
}
