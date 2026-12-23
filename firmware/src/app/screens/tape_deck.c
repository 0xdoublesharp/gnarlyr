#include "tape_deck.h"

#include "fonts/fonts.h"
#include "gfx/image.h"
#include "gfx/text.h"
#include "ui/label.h"

enum {
    SIDE_RADIUS = 5,
    SMALL_SIDE = BOARD_COMPACT_DISPLAY ? 15 : 18,
    SMALL_RADIUS = 3,
    COVER_GAP = BOARD_COMPACT_DISPLAY ? 10 : 14,
    COVER_EDGE = COLOR_ALPHA_OPAQUE * 45 / 100,
    BAR_RADIUS = 2,
    KNOB_RADIUS = 5,
    WINDOW_LIP = 3
};

static const Color KNOB = COLOR_RGB(250, 250, 250);

int tape_side_size(bool covered, const TapeDeck *deck)
{
    return covered ? SMALL_SIDE : deck->side;
}

TapeRows tape_deck_rows(const TapeDeck *deck, const Font *title, const Font *names, bool covered)
{
    int side = tape_side_size(covered, deck);
    int x = covered ? deck->cover + COVER_GAP : deck->margin + side + deck->margin * 4 / 5;
    int width = deck->area.width - deck->margin - x;
    int high = font_line_height(title);
    int low = font_line_height(names);
    int top = deck->area.y + (deck->label - high - low - 1) / 2;
    TapeRows rows = {
        .side = {deck->margin, deck->area.y + (deck->label - side) / 2, side, side},
        .title = {x, top, width, high},
        .rule = {x, top + high, width, 1},
        .names = {x, top + high + 1, width, low},
    };
    if (covered) {
        rows.side = (Rect){x + width - side, top + (high - side) / 2, side, side};
        rows.title.width -= side + COVER_GAP;
    }
    return rows;
}

static void round_dot(Canvas *canvas, Point center, int radius, Color ink)
{
    int reach = radius / TAPE_UNITS + 1;
    int outer = radius + TAPE_UNITS / 2;
    Point pixel = {center.x / TAPE_UNITS, center.y / TAPE_UNITS};
    Rect box = {pixel.x - reach, pixel.y - reach, 2 * reach + 2, 2 * reach + 2};
    Rect lit = rect_intersection(canvas->clip, box);
    for (int y = lit.y; y < lit.y + lit.height; y++) {
        for (int x = lit.x; x < lit.x + lit.width; x++) {
            int across = x * TAPE_UNITS - center.x;
            int down = y * TAPE_UNITS - center.y;
            int cover = (outer * outer - across * across - down * down) / (2 * radius);
            if (cover > 0) {
                canvas_blend_pixel(
                    canvas, (Point){x, y}, ink,
                    (uint8_t)(cover < COLOR_ALPHA_OPAQUE ? cover : COLOR_ALPHA_OPAQUE));
            }
        }
    }
}

static void round_plate(Canvas *canvas, Rect area, int radius, Color ink)
{
    canvas_fill_rect(canvas, (Rect){area.x + radius, area.y, area.width - 2 * radius, area.height},
                     ink);
    canvas_fill_rect(canvas, (Rect){area.x, area.y + radius, area.width, area.height - 2 * radius},
                     ink);
    for (int corner = 0; corner < 4; corner++) {
        int x = area.x + ((corner & 1) != 0 ? area.width - radius : radius);
        int y = area.y + ((corner & 2) != 0 ? area.height - radius : radius);
        Point center = {x * TAPE_UNITS - TAPE_UNITS / 2, y * TAPE_UNITS - TAPE_UNITS / 2};
        round_dot(canvas, center, radius * TAPE_UNITS, ink);
    }
}

static void draw_label(const TapeScene *scene, Canvas *canvas)
{
    const TapeLook *look = scene->look;
    Rect area = scene->deck->area;
    int stripes = scene->deck->stripes;
    int top = area.y + scene->deck->label;
    canvas_fill_gradient(canvas, (Rect){area.x, area.y, area.width, scene->deck->label},
                         look->paper_top, look->paper);
    for (int stripe = 0; stripe < TAPE_STRIPES; stripe++) {
        int first = stripes * stripe / TAPE_STRIPES;
        int height = stripes * (stripe + 1) / TAPE_STRIPES - first;
        canvas_fill_rect(canvas, (Rect){area.x, top + first, area.width, height},
                         look->stripes[stripe]);
    }
}

void tape_deck_draw(const TapeScene *scene, Canvas *canvas)
{
    const TapeLook *look = scene->look;
    Rect area = scene->deck->area;
    Rect window = scene->deck->window;
    int bottom = window.y + window.height;
    canvas_fill_gradient(canvas, area, look->shell_top, look->shell);
    draw_label(scene, canvas);
    canvas_fill_rect(
        canvas,
        (Rect){area.x, window.y - WINDOW_LIP, area.width, window.height + 2 * WINDOW_LIP - 1},
        look->groove);
    canvas_fill_rect(canvas, (Rect){area.x, bottom + WINDOW_LIP - 1, area.width, 1}, look->lip);
}

void tape_side_draw(const TapeLook *look, Canvas *canvas, TapeSide side)
{
    bool small = side.plate.width == SMALL_SIDE;
    int size = side.plate.width;
    const Font *font = size < 18   ? &FONT_INTER_REGULAR_16
                       : size < 28 ? &FONT_INTER_SEMIBOLD_18
                                   : &FONT_INTER_SEMIBOLD_22;
    const char text[2] = {side.letter, '\0'};
    if (rect_is_empty(rect_intersection(canvas->clip, side.plate))) {
        return;
    }
    round_plate(canvas, side.plate, small ? SMALL_RADIUS : SIDE_RADIUS, look->ink);
    label_draw(canvas, (TextStyle){font, look->paper, false},
               (Label){label_centered_area(font, side.plate, text), text});
}

void tape_cover_draw(const TapeScene *scene, Canvas *canvas, Image cover)
{
    const TapeDeck *deck = scene->deck;
    Rect area = {deck->area.x, deck->area.y, deck->cover, deck->cover};
    image_draw_cover_bicubic(canvas, cover, area);
    canvas_fill_rect(canvas, (Rect){area.x + area.width, area.y, 1, area.height},
                     color_blend(scene->look->paper, 0, COVER_EDGE));
}

void tape_bar_draw(const TapeLook *look, Canvas *canvas, TapeBar bar)
{
    Rect filled = bar.area;
    filled.width = bar.filled < 2 * BAR_RADIUS ? 2 * BAR_RADIUS : bar.filled;
    Point knob = {(bar.area.x + bar.filled) * TAPE_UNITS - TAPE_UNITS / 2,
                  (bar.area.y + BAR_RADIUS) * TAPE_UNITS - TAPE_UNITS / 2};
    round_plate(canvas, bar.area, BAR_RADIUS, look->track);
    round_plate(canvas, filled, BAR_RADIUS, look->fill);
    round_dot(canvas, knob, KNOB_RADIUS * TAPE_UNITS, KNOB);
}
