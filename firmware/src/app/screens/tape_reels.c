#include "tape_reels.h"

#include "board_layout.h"
#include "hal/display.h"
#include "tape_hub.h"

enum {
    LAYER_SHADOW,
    LAYER_RIM,
    LAYER_TAPE,
    LAYER_OUTLINE,
    LAYER_HUB_EDGE,
    LAYER_HUB,
    LAYER_COUNT,
    OPAQUE = COLOR_ALPHA_OPAQUE,
    HALF = TAPE_UNITS / 2,
    THIN = 19,
    OUTLINE = 24,
    TURN_PER_MS = 42,
    GROOVES = 14,
    GROOVE_SHIFT = 3,
    INVERSE_SHIFT = 24,
    SHEEN_SPAN = 192,
    TICKS = 6,
    WAVE_ONE = 4096,
    LOWER_LABEL = 96
};

static const Color SHEEN = COLOR_RGB(255, 238, 220);
static const Color GLASS = COLOR_RGB(255, 255, 255);
static const uint8_t DITHER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

typedef struct ReelPaint {
    const TapeLook *look;
    Point hub;
    int bare;
    int limits[LAYER_COUNT];
    Color inks[LAYER_COUNT];
    Color grooves[GROOVES];
} ReelPaint;

typedef struct ReelPoint {
    int x;
    int y;
    int radius;
} ReelPoint;

static int absolute(int value)
{
    return value < 0 ? -value : value;
}

static TapeDeck portrait_deck(Rect area)
{
    int label = area.height < LOWER_LABEL ? 0 : BOARD_COMPACT_DISPLAY ? 26 : 44;
    int stripes = BOARD_COMPACT_DISPLAY ? 6 : 12;
    int top = area.y + label + stripes + (BOARD_COMPACT_DISPLAY ? 5 : 8);
    int spread = BOARD_COMPACT_DISPLAY ? 43 : 58;
    int center = area.x + area.width / 2;
    Rect window = {area.x, top, area.width, area.y + area.height - top - 6};
    int y = window.y + window.height / 2;
    return (TapeDeck){.area = area,
                      .window = window,
                      .hubs = {{center - spread, y}, {center + spread, y}},
                      .label = (int16_t)label,
                      .cover = (int16_t)label,
                      .stripes = (int16_t)stripes,
                      .ring = (BOARD_COMPACT_DISPLAY ? 21 : 34) * TAPE_UNITS,
                      .opening = (BOARD_COMPACT_DISPLAY ? 14 : 24) * TAPE_UNITS,
                      .smallest = (BOARD_COMPACT_DISPLAY ? 27 : 42) * TAPE_UNITS,
                      .full = (BOARD_COMPACT_DISPLAY ? 50 : 66) * TAPE_UNITS,
                      .margin = BOARD_COMPACT_DISPLAY ? 8 : 12,
                      .side = BOARD_COMPACT_DISPLAY ? 20 : 28};
}

static TapeDeck compact_deck(Rect area)
{
    return (TapeDeck){.area = area,
                      .window = {0, 68, area.width, 74},
                      .hubs = {{39, 105}, {281, 105}},
                      .label = 52,
                      .cover = 52,
                      .stripes = 9,
                      .ring = 63 * TAPE_UNITS / 2,
                      .opening = 22 * TAPE_UNITS,
                      .smallest = 40 * TAPE_UNITS,
                      .full = 143 * TAPE_UNITS,
                      .margin = 12,
                      .side = 24};
}

static TapeDeck wide_deck(Rect area)
{
    return (TapeDeck){.area = area,
                      .window = {0, 90, area.width, 98},
                      .hubs = {{83, 139}, {397, 139}},
                      .label = 70,
                      .cover = 70,
                      .stripes = 12,
                      .ring = 43 * TAPE_UNITS,
                      .opening = 30 * TAPE_UNITS,
                      .smallest = 54 * TAPE_UNITS,
                      .full = 184 * TAPE_UNITS,
                      .margin = 18,
                      .side = 30};
}

TapeDeck tape_deck_layout(const Theme *theme, Rect area)
{
    if (theme_is_portrait(theme)) {
        return portrait_deck(area);
    }
    return BOARD_COMPACT_DISPLAY ? compact_deck(area) : wide_deck(area);
}

int tape_pack_radius(const TapeDeck *deck, uint32_t place, int reel)
{
    uint32_t share = reel == 0 ? TAPE_WHOLE - place : place;
    uint32_t least = (uint32_t)(deck->smallest * deck->smallest);
    uint32_t span = (uint32_t)(deck->full * deck->full) - least;
    return (int)(tape_root(least + (uint32_t)((uint64_t)span * share / TAPE_WHOLE)) & ~3u);
}

static void turn_reels(TapeMotion *motion, const TapeDeck *deck, int elapsed_ms)
{
    for (int reel = 0; reel < 2; reel++) {
        int turned =
            elapsed_ms * TURN_PER_MS * deck->smallest / tape_pack_radius(deck, motion->place, reel);
        motion->turn[reel] = (uint16_t)(motion->turn[reel] - turned);
    }
}

void tape_motion_place(TapeMotion *motion, uint32_t place)
{
    motion->place = place;
    motion->known = true;
}

void tape_motion_step(TapeMotion *motion, const TapeDeck *deck, TapeStep step)
{
    int ahead = (int)step.target - (int)motion->place;
    int reach = (int)step.reach;
    if (!motion->known || absolute(ahead) <= reach) {
        tape_motion_place(motion, step.target);
        turn_reels(motion, deck, step.elapsed_ms);
        return;
    }
    int least = ahead < 0 ? -reach : reach;
    int move = absolute(ahead) / 4 > reach ? ahead / 4 : least;
    motion->place = (uint32_t)((int)motion->place + move);
    turn_reels(motion, deck, ahead < 0 ? -TAPE_WIND_MS : TAPE_WIND_MS);
}

Rect tape_edge_area(const TapeDeck *deck, uint32_t place, TapeEdge edge)
{
    int first = tape_pack_radius(deck, edge.from, edge.reel) / TAPE_UNITS;
    int second = tape_pack_radius(deck, place, edge.reel) / TAPE_UNITS;
    int low = first < second ? first : second;
    int high = (first < second ? second : first) + 3;
    int rise = deck->window.height / 2 + 1;
    int inner = low > rise ? (int)tape_root((uint32_t)(low * low - rise * rise)) - 3 : 0;
    Point hub = deck->hubs[edge.reel];
    int x = edge.side == 0 ? hub.x - high : hub.x + inner;
    return tape_even_area(deck, (Rect){x, deck->window.y, high - inner + 1, deck->window.height});
}

static Color over(Color below, Color ink, int cover)
{
    if (cover <= 0) {
        return below;
    }
    return cover >= OPAQUE ? ink : color_blend(below, ink, (uint8_t)cover);
}

static Color wound_tape(const ReelPaint *paint, ReelPoint at)
{
    Color color = paint->grooves[(unsigned)(at.radius >> GROOVE_SHIFT) % GROOVES];
    int across = absolute(at.x * 807 + at.y * 630) >> 6;
    int light = (at.radius * 13 >> 6) - across + SHEEN_SPAN / 2;
    if (light <= 0) {
        return color;
    }
    light = light > SHEEN_SPAN ? SHEEN_SPAN : light;
    int alpha = (light * 5 / 16 + DITHER[at.y & 3][at.x & 3]) / 16;
    return over(color, SHEEN, alpha);
}

static Color reel_pixel(const ReelPaint *paint, ReelPoint at, Color below)
{
    if (at.radius > paint->bare && at.radius < paint->limits[LAYER_TAPE] - HALF) {
        return wound_tape(paint, at);
    }
    Color color = below;
    for (int layer = LAYER_SHADOW; layer < LAYER_COUNT; layer++) {
        int cover = paint->limits[layer] - at.radius + HALF;
        if (cover <= 0) {
            break;
        }
        Color ink = layer == LAYER_TAPE && at.radius > paint->limits[LAYER_HUB]
                        ? wound_tape(paint, at)
                        : paint->inks[layer];
        color = over(color, ink, cover);
    }
    return color;
}

_Static_assert(TAPE_UNITS <= 64, "a ring's numerator times its inverse fits 32 bits");

// Rounded up, so that into * inverse >> INVERSE_SHIFT equals into / (2 * radius + 1) for every
// distance into the ring, up to a radius of 255. The largest pack is 184.
static uint32_t ring_inverse(int radius)
{
    uint32_t width = 2 * (uint32_t)radius + 1;
    return ((1u << INVERSE_SHIFT) + width - 1) / width;
}

static void reel_span(const ReelPaint *paint, Canvas *canvas, Point from, int right)
{
    int dx = from.x - paint->hub.x;
    int dy = from.y - paint->hub.y;
    if (dx > right) {
        return;
    }
    int square = dx * dx + dy * dy;
    int radius = (int)tape_root((uint32_t)square);
    uint32_t inverse = ring_inverse(radius);
    Color *pixel = canvas->pixels + (from.y - canvas->bounds.y) * canvas->bounds.width + from.x -
                   canvas->bounds.x;
    for (; dx <= right; dx++, pixel++) {
        int ring = radius;
        while ((radius + 1) * (radius + 1) <= square) {
            radius++;
        }
        while (radius * radius > square) {
            radius--;
        }
        if (radius != ring) {
            inverse = ring_inverse(radius);
        }
        uint32_t into = (uint32_t)(square - radius * radius) * TAPE_UNITS;
        int part = (int)(into * inverse >> INVERSE_SHIFT);
        *pixel = reel_pixel(paint, (ReelPoint){dx, dy, radius * TAPE_UNITS + part}, *pixel);
        square += 2 * dx + 1;
    }
}

static void reel_row(const ReelPaint *paint, Canvas *canvas, int y)
{
    int reach = (paint->limits[LAYER_SHADOW] + TAPE_UNITS) / TAPE_UNITS;
    int left = canvas->clip.x - paint->hub.x;
    int right = left + canvas->clip.width - 1;
    int chord = tape_hub_chord(y - paint->hub.y);
    left = left < -reach ? -reach : left;
    right = right > reach ? reach : right;
    int stop = right < -chord - 1 ? right : -chord - 1;
    int resume = left > chord + 1 ? left : chord + 1;
    reel_span(paint, canvas, (Point){paint->hub.x + left, y}, chord < 0 ? right : stop);
    if (chord >= 0) {
        reel_span(paint, canvas, (Point){paint->hub.x + resume, y}, right);
    }
}

static ReelPaint reel_paint(const TapeScene *scene, int reel)
{
    const TapeDeck *deck = scene->deck;
    const TapeLook *look = scene->look;
    int pack = tape_pack_radius(deck, scene->motion->place, reel);
    ReelPaint paint = {
        .look = look,
        .hub = deck->hubs[reel],
        .bare = deck->ring + OUTLINE + HALF,
        .limits = {pack + THIN, pack, pack - THIN, deck->ring + OUTLINE, deck->ring,
                   deck->ring - OUTLINE},
        .inks = {look->shadow, look->rim, look->tape, look->outline, look->hub_edge, look->hub},
    };
    for (int groove = 0; groove < GROOVES; groove++) {
        int share = 8 + tape_wave((uint32_t)groove * TAPE_TURN / GROOVES) * 7 / WAVE_ONE;
        paint.grooves[groove] = color_blend(look->tape, look->tape_alt, (uint8_t)share);
    }
    return paint;
}

static void draw_scale(const TapeScene *scene, Canvas *canvas)
{
    Rect window = scene->deck->window;
    int step = BOARD_COMPACT_DISPLAY ? 23 : 28;
    int middle = window.y + window.height / 2;
    for (int tick = -TICKS; tick <= TICKS; tick++) {
        int height = window.height * (tick % 3 == 0 ? 30 : 16) / 100;
        int x = window.x + (window.width + tick * step) / 2;
        canvas_fill_rect(canvas, (Rect){x, middle - height / 2, 1, height}, scene->look->tick);
    }
}

static void draw_glass(const TapeScene *scene, Canvas *canvas)
{
    Rect window = scene->deck->window;
    for (int y = canvas->clip.y; y < canvas->clip.y + canvas->clip.height; y++) {
        int slant = window.width / 10 * (y - window.y) / window.height;
        Rect streak = {window.x + window.width / 2 - slant, y, window.width * 4 / 25, 1};
        Rect lit = rect_intersection(canvas->clip, streak);
        for (int x = lit.x; x < lit.x + lit.width; x++) {
            canvas_blend_pixel(canvas, (Point){x, y}, GLASS, 1);
        }
    }
}

void tape_window_draw(const TapeScene *scene, Canvas *canvas)
{
    Canvas window = canvas_clipped(canvas, scene->deck->window);
    if (rect_is_empty(window.clip)) {
        return;
    }
    canvas_clear(&window, scene->look->well);
    draw_scale(scene, &window);
    tape_hub_prepare(scene->deck, scene->look);
    for (int reel = 0; reel < 2; reel++) {
        ReelPaint paint = reel_paint(scene, reel);
        TapeHub hub = {scene->deck->hubs[reel], scene->motion->turn[reel]};
        for (int y = window.clip.y; y < window.clip.y + window.clip.height; y++) {
            reel_row(&paint, &window, y);
            tape_hub_row(&hub, &window, y);
        }
    }
    draw_glass(scene, &window);
}
