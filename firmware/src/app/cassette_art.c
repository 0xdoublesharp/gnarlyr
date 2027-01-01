#include "cassette_art.h"

#include "ui/icons.h"
#include "ui/label.h"

enum {
    EDGE = 2,
    LABEL_INSET = 6,
    LABEL_HEIGHT = 40,
    TEXT_TOP = 7,
    TEXT_HEIGHT = 18,
    WINDOW_LEFT = 21,
    WINDOW_TOP = 26,
    WINDOW_WIDTH = 70,
    WINDOW_HEIGHT = 18,
    REEL_LEFT = 34,
    REEL_RIGHT = 78,
    REEL_MIDDLE = 35,
    PACK_EMPTY = 14,
    PACK_FULL = 30,
    HUB_SIZE = 12,
    HEAD_LEFT = 28,
    HEAD_TOP = 53,
    HEAD_WIDTH = 56,
    HEAD_HEIGHT = 17,
    HOLE_SIZE = 6,
    HOLE_LEFT = 38,
    HOLE_RIGHT = 68,
    HOLE_TOP = 59
};

static void fill_rounded(Canvas *canvas, Rect area, Color color)
{
    canvas_fill_rect(canvas, (Rect){area.x + 1, area.y, area.width - 2, area.height}, color);
    canvas_fill_rect(canvas, (Rect){area.x, area.y + 1, area.width, area.height - 2}, color);
}

static Rect tape_part(Rect area, Rect part)
{
    return (Rect){area.x + part.x * area.width / CASSETTE_WIDTH,
                  area.y + part.y * area.height / CASSETTE_HEIGHT,
                  part.width * area.width / CASSETTE_WIDTH,
                  part.height * area.height / CASSETTE_HEIGHT};
}

int cassette_art_pack_size(uint32_t position_ms, uint32_t duration_ms)
{
    if (duration_ms == 0) {
        return PACK_EMPTY;
    }
    uint32_t played = position_ms < duration_ms ? position_ms : duration_ms;
    return PACK_EMPTY + (int)((uint64_t)played * (PACK_FULL - PACK_EMPTY) / duration_ms);
}

static Rect disc_at(Rect area, Point center, int size)
{
    return tape_part(area, (Rect){center.x - size / 2, center.y - size / 2, size, size});
}

static void draw_reel(Canvas *window, Rect pack, Rect hub, const Theme *theme)
{
    Color fill = theme->colors.scrollbar_thumb;
    Color spoke = theme->colors.header_text;
    icon_draw(window, ICON_DISC, pack, (IconInk){fill, fill});
    icon_draw(window, ICON_HUB, hub, (IconInk){spoke, spoke});
}

static void draw_window(Canvas *canvas, Rect area, const Theme *theme, CassetteTape tape)
{
    Rect window = tape_part(area, (Rect){WINDOW_LEFT, WINDOW_TOP, WINDOW_WIDTH, WINDOW_HEIGHT});
    fill_rounded(canvas, window, theme->colors.header_background);
    Canvas clipped = canvas_clipped(canvas, window);
    int taken = cassette_art_pack_size(tape.position_ms, tape.duration_ms);
    Point left = {REEL_LEFT, REEL_MIDDLE};
    Point right = {REEL_RIGHT, REEL_MIDDLE};
    draw_reel(&clipped, disc_at(area, left, PACK_EMPTY + PACK_FULL - taken),
              disc_at(area, left, HUB_SIZE), theme);
    draw_reel(&clipped, disc_at(area, right, taken), disc_at(area, right, HUB_SIZE), theme);
}

static void draw_label(Canvas *canvas, Rect area, const Theme *theme, const char *text)
{
    Rect label = tape_part(
        area, (Rect){LABEL_INSET, LABEL_INSET, CASSETTE_WIDTH - 2 * LABEL_INSET, LABEL_HEIGHT});
    fill_rounded(canvas, label, theme->colors.selection_background);
    TextStyle ink = {.font = theme->fonts.small, .color = theme->colors.selection_text};
    Rect line = tape_part(
        area, (Rect){2 * LABEL_INSET, TEXT_TOP, CASSETTE_WIDTH - 4 * LABEL_INSET, TEXT_HEIGHT});
    label_draw_wrapped(canvas, ink, (Label){line, text});
}

static void draw_head(Canvas *canvas, Rect area, const Theme *theme)
{
    Rect head = tape_part(area, (Rect){HEAD_LEFT, HEAD_TOP, HEAD_WIDTH, HEAD_HEIGHT});
    fill_rounded(canvas, head, theme->colors.header_background);
    Color hole = theme->colors.header_top;
    IconInk ink = {hole, hole};
    icon_draw(canvas, ICON_DISC, disc_at(area, (Point){HOLE_LEFT, HOLE_TOP}, HOLE_SIZE), ink);
    icon_draw(canvas, ICON_DISC, disc_at(area, (Point){HOLE_RIGHT, HOLE_TOP}, HOLE_SIZE), ink);
}

void cassette_art_draw(Canvas *canvas, Rect area, const Theme *theme, CassetteTape tape)
{
    if (rect_is_empty(rect_intersection(canvas->clip, area))) {
        return;
    }
    Canvas clipped = canvas_clipped(canvas, area);
    fill_rounded(&clipped, area, theme->colors.text_tertiary);
    Rect interior =
        tape_part(area, (Rect){EDGE, EDGE, CASSETTE_WIDTH - 2 * EDGE, CASSETTE_HEIGHT - 2 * EDGE});
    fill_rounded(&clipped, interior, theme->colors.header_top);
    draw_label(&clipped, area, theme, tape.label);
    draw_window(&clipped, area, theme, tape);
    draw_head(&clipped, area, theme);
}
