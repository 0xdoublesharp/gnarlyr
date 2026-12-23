#include "usb_figures.h"

#include "core/audio_visual.h"
#include "figure_outlines.h"

enum {
    FIGURE_DOT = 10,
    FIGURE_ROWS = 4,
    FIGURE_SHARE = 16,
    FIGURE_PIXELS = 128,
    FIGURE_STRETCH = 32,
    FIGURE_OPAQUE = FIGURE_ROWS * FIGURE_SHARE,
    FIGURE_ALPHA = 15,
    FIGURE_FINE = 32
};

static int figure_of(char character)
{
    return character == '.' ? FIGURE_DOT : character - '0';
}

static int advance(int figure, int tall)
{
    return (FIGURE_ADVANCES[figure] * tall + FIGURE_TALL / 2) / FIGURE_TALL;
}

int usb_figures_width(const char *text, int tall)
{
    int width = 0;
    for (; *text != '\0'; text++) {
        width += advance(figure_of(*text), tall);
    }
    return width;
}

static void cross(int16_t *cover, int place, int turn)
{
    int pixel = place / FIGURE_SHARE;
    int part = place % FIGURE_SHARE;
    if (pixel < FIGURE_PIXELS) {
        cover[pixel] = (int16_t)(cover[pixel] + turn * (FIGURE_SHARE - part));
        cover[pixel + 1] = (int16_t)(cover[pixel + 1] + turn * part);
    }
}

static void scan(int16_t *cover, int figure, int level, int tall)
{
    const uint8_t (*point)[2] = FIGURE_POINTS + FIGURE_STARTS[figure];
    const uint8_t (*end)[2] = FIGURE_POINTS + FIGURE_STARTS[figure + 1] - 1;
    for (; point < end; point++) {
        const uint8_t *from = point[0];
        const uint8_t *to = point[1];
        int start = from[1] * FIGURE_FINE;
        int rise = (to[1] - from[1]) * FIGURE_FINE;
        bool joined = from[0] != FIGURE_BREAK && to[0] != FIGURE_BREAK;
        if (joined && (start <= level) != (start + rise <= level)) {
            int x =
                from[0] * FIGURE_FINE + (to[0] - from[0]) * FIGURE_FINE * (level - start) / rise;
            cross(cover, x * tall / (FIGURE_TALL * FIGURE_FINE / FIGURE_SHARE), rise > 0 ? -1 : 1);
        }
    }
}

static void fill(Canvas *canvas, const int16_t *cover, Point at, Color ink)
{
    int total = 0;
    for (int pixel = 0; pixel < FIGURE_PIXELS; pixel++) {
        if (pixel % FIGURE_STRETCH == 0) {
            audio_visual_service();
        }
        total += cover[pixel];
        int level = total < 0 ? -total : total;
        if (level > 0) {
            level = level < FIGURE_OPAQUE ? level * FIGURE_ALPHA / FIGURE_OPAQUE : FIGURE_ALPHA;
            canvas_blend_pixel(canvas, (Point){at.x + pixel, at.y}, ink, (uint8_t)level);
        }
    }
}

static void draw_row(Canvas *canvas, const UsbFigures *figures, int figure, Point at)
{
    int16_t cover[FIGURE_PIXELS + 1] = {0};
    int row = (at.y - figures->top) * FIGURE_ROWS;
    for (int part = 0; part < FIGURE_ROWS; part++) {
        audio_visual_service();
        int level = (2 * (row + part) + 1) * FIGURE_TALL * FIGURE_FINE / (2 * FIGURE_ROWS);
        scan(cover, figure, level / figures->tall + FIGURE_BASE * FIGURE_FINE, figures->tall);
    }
    fill(canvas, cover, at, figures->ink);
}

void usb_figures_draw(Canvas *canvas, UsbFigures figures)
{
    int over = FIGURE_BASE * figures.tall / FIGURE_TALL + 2;
    int left = figures.x;
    for (const char *next = figures.text; *next != '\0'; next++) {
        int figure = figure_of(*next);
        int width = advance(figure, figures.tall);
        Rect cell = {left, figures.top - over, width, figures.tall + 2 * over};
        Rect visible = rect_intersection(canvas->clip, cell);
        for (int y = visible.y; y < visible.y + visible.height; y++) {
            draw_row(canvas, &figures, figure, (Point){left, y});
        }
        left += width;
    }
}
