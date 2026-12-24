#include "tape_hub.h"

#include "board_layout.h"

enum {
    QUARTER = 252,
    TURN_UNITS = 4 * QUARTER,
    DOT_PERIOD = TURN_UNITS / 3,
    TOOTH_PERIOD = TURN_UNITS / 6,
    HALF_TOOTH = TOOTH_PERIOD / 2,
    HALF_DOTS = DOT_PERIOD / 2,
    BANDS = 256,
    LAST_BAND = BANDS - 1,
    HUB_SPAN = BOARD_COMPACT_DISPLAY ? 31 : 43,
    HALF = TAPE_UNITS / 2,
    HUB_RIM = 32,
    LIP = 32,
    LARGEST_DOT = 46,
    TOOTH_RIM = 24,
    WAVE_ONE = 4096,
    WAVE_SHIFT = 12,
    HALF_TURN = TAPE_TURN / 2,
    QUARTER_TURN = TAPE_TURN / 4,
    TOOTH_PIECES = 3,
    DOT_ROOM = 5
};

typedef struct HubArt {
    const TapeLook *look;
    Color hub;
    Color well;
    int ring;
    int opening;
    int reach;
    int dots;
    int dot;
    int split;
    uint16_t map[HUB_SPAN][HUB_SPAN];
    Color base[BANDS];
    uint16_t slope[BANDS];
    uint8_t width[BANDS];
    uint8_t cap[BANDS];
} HubArt;

typedef struct HubRun {
    const uint16_t *map;
    Color *pixel;
    int step;
    int start;
    int sign;
} HubRun;

static HubArt art;

uint32_t tape_root(uint32_t value)
{
    uint32_t result = 0;
    for (uint32_t bit = 1u << 15; bit != 0; bit >>= 1) {
        uint32_t next = result + bit;
        result = next * next <= value ? next : result;
    }
    return result;
}

int tape_wave(uint32_t turn)
{
    int half = (int)(turn & (HALF_TURN - 1u));
    int rise = half * (HALF_TURN - half) >> 16;
    int value = rise * (3174 + (rise * 922 >> WAVE_SHIFT)) >> WAVE_SHIFT;
    return (turn & HALF_TURN) != 0 ? -value : value;
}

static int within(int value, int most)
{
    return value < 0 ? 0 : value < most ? value : most;
}

static int quarter_angle(int across, int down)
{
    int low = across < down ? across : down;
    int high = across < down ? down : across;
    int ratio = high == 0 ? 0 : low * WAVE_ONE / high;
    int angle =
        (ratio * (QUARTER / 2) + (ratio * (WAVE_ONE - ratio) >> WAVE_SHIFT) * 44 + WAVE_ONE / 2) >>
        WAVE_SHIFT;
    return down > across ? QUARTER - angle : angle;
}

static void map_hub(void)
{
    for (int down = 0; down < HUB_SPAN; down++) {
        for (int across = 0; across < HUB_SPAN; across++) {
            int radius =
                (int)tape_root((uint32_t)(across * across + down * down) * TAPE_UNITS * TAPE_UNITS);
            int band = within(radius * LAST_BAND / art.reach, LAST_BAND);
            art.map[down][across] = (uint16_t)(quarter_angle(across, down) << 8 | band);
        }
    }
}

static void shape_tooth(int band, int radius)
{
    int rim = art.opening + TOOTH_RIM - radius;
    int inner = radius - art.opening * 586 / 1024 + HALF;
    int cap = within(rim < inner ? rim : inner, COLOR_ALPHA_OPAQUE);
    art.cap[band] = (uint8_t)cap;
    art.width[band] = (uint8_t)(cap == 0 ? 0 : radius / 8 + art.opening * 27 / 1024 + HALF);
}

static void shape_dot(int band, int away)
{
    int cap = within(art.dot + HALF - away, COLOR_ALPHA_OPAQUE);
    int half = away < art.dot ? (int)tape_root((uint32_t)(art.dot * art.dot - away * away)) : 0;
    art.cap[band] = (uint8_t)cap;
    art.width[band] = (uint8_t)(cap == 0 ? 0 : half + HALF);
}

static void shade_band(int band, int radius)
{
    Color color =
        color_blend(art.look->hub, art.look->hub_lip,
                    (uint8_t)within(art.opening + LIP + HALF - radius, COLOR_ALPHA_OPAQUE));
    art.base[band] = color_blend(color, art.look->well,
                                 (uint8_t)within(art.opening + HALF - radius, COLOR_ALPHA_OPAQUE));
    art.slope[band] = (uint16_t)(radius * 51 >> 5);
}

static void shape_bands(void)
{
    for (int band = 0; band < BANDS; band++) {
        int radius = (band * art.reach + art.reach / 2) / LAST_BAND;
        int away = radius < art.dots ? art.dots - radius : radius - art.dots;
        shade_band(band, radius);
        if (away < art.dot + HALF) {
            shape_dot(band, away);
            art.split = art.split < band ? art.split : band;
        } else {
            shape_tooth(band, radius);
        }
    }
}

void tape_hub_prepare(const TapeDeck *deck, const TapeLook *look)
{
    bool known = art.look != NULL && art.hub == look->hub && art.well == look->well &&
                 art.ring == deck->ring && art.opening == deck->opening;
    art.look = look;
    if (known) {
        return;
    }
    art.hub = look->hub;
    art.well = look->well;
    art.ring = deck->ring;
    art.opening = deck->opening;
    art.reach = deck->ring - HUB_RIM;
    art.dots = (deck->opening + deck->ring) / 2;
    art.dot = within(art.reach - HALF - art.dots, LARGEST_DOT);
    art.split = BANDS;
    map_hub();
    shape_bands();
}

int tape_hub_chord(int rise)
{
    int square = art.reach * art.reach - rise * rise * TAPE_UNITS * TAPE_UNITS;
    return square < 0 ? -1 : (int)tape_root((uint32_t)square) / TAPE_UNITS;
}

static Color marked(int band, int phase)
{
    bool dot = band >= art.split;
    int away;
    if (dot) {
        away = phase < HALF_DOTS ? phase : DOT_PERIOD - phase;
    } else {
        away = (phase < TOOTH_PERIOD ? phase : phase - TOOTH_PERIOD) - HALF_TOOTH;
        away = away < 0 ? -away : away;
    }
    int cover = art.width[band] - (away * art.slope[band] >> 8);
    if (cover <= 0) {
        return art.base[band];
    }
    cover = cover < art.cap[band] ? cover : art.cap[band];
    Color ink = dot ? art.look->dot : art.look->hub;
    return cover >= COLOR_ALPHA_OPAQUE ? ink : color_blend(art.base[band], ink, (uint8_t)cover);
}

static void run_hub(HubRun run, int first, int last)
{
    Color *pixel = run.pixel + first * run.step;
    for (int at = first; at <= last; at++, pixel += run.step) {
        unsigned entry = run.map[at];
        int band = (int)(entry & LAST_BAND);
        if (art.width[band] == 0) {
            *pixel = art.base[band];
            continue;
        }
        int angle = (int)(entry >> 8);
        int phase = run.start + (run.sign > 0 ? angle : DOT_PERIOD - angle);
        *pixel = marked(band, phase < DOT_PERIOD ? phase : phase - DOT_PERIOD);
    }
}

void tape_hub_row(const TapeHub *hub, Canvas *canvas, int y)
{
    int rise = y - hub->center.y;
    int chord = tape_hub_chord(rise);
    int left = canvas->clip.x - hub->center.x;
    int right = left + canvas->clip.width - 1;
    if (chord < 0 || left > chord || right < -chord) {
        return;
    }
    int turned = DOT_PERIOD + QUARTER + TURN_UNITS - (hub->turn * TURN_UNITS >> 16);
    Color *pixel = canvas->pixels + (y - canvas->bounds.y) * canvas->bounds.width + hub->center.x -
                   canvas->bounds.x;
    const uint16_t *map = art.map[rise < 0 ? -rise : rise];
    HubRun east = {map, pixel, 1, turned % DOT_PERIOD, rise < 0 ? -1 : 1};
    HubRun west = {map, pixel, -1, (turned + TURN_UNITS / 2) % DOT_PERIOD, rise < 0 ? 1 : -1};
    run_hub(east, left > 0 ? left : 0, right < chord ? right : chord);
    run_hub(west, right < -1 ? -right : 1, left > -chord ? -left : chord);
}

// The panel's DMA moves pixels in pairs and falls back to writing them one by one for an odd count.
Rect tape_even_area(const TapeDeck *deck, Rect area)
{
    Rect sent = rect_intersection(deck->window, area);
    if ((sent.width & 1) != 0) {
        sent.x -= sent.x + sent.width == deck->window.x + deck->window.width ? 1 : 0;
        sent.width++;
    }
    return sent;
}

static Rect tooth_piece(Point center, int piece)
{
    int limit = (art.opening + TOOTH_RIM) / TAPE_UNITS + 1;
    int wide = (int)tape_root((uint32_t)(art.reach * art.reach)) / TAPE_UNITS;
    int rise = (int)tape_root((uint32_t)(wide * wide - limit * limit));
    rise = rise < limit ? rise : limit;
    if (piece == 0) {
        return (Rect){center.x - limit, center.y - rise, 2 * limit + 1, 2 * rise + 1};
    }
    int half = (int)tape_root((uint32_t)(limit * limit - rise * rise)) + 1;
    int y = piece == 1 ? center.y - limit : center.y + rise + 1;
    return (Rect){center.x - half, y, 2 * half + 1, limit - rise};
}

static Point dot_at(Point center, uint32_t turn)
{
    return (Point){center.x + (art.dots * tape_wave(turn + QUARTER_TURN) / WAVE_ONE) / TAPE_UNITS,
                   center.y + (art.dots * tape_wave(turn) / WAVE_ONE) / TAPE_UNITS};
}

static Rect dot_piece(Point center, TapeTurn turn, int dot)
{
    uint32_t offset = (uint32_t)(dot * TAPE_TURN / 3 - QUARTER_TURN);
    Point old = dot_at(center, turn.from + offset);
    Point now = dot_at(center, turn.to + offset);
    int left = old.x < now.x ? old.x : now.x;
    int top = old.y < now.y ? old.y : now.y;
    int right = old.x < now.x ? now.x : old.x;
    int bottom = old.y < now.y ? now.y : old.y;
    return (Rect){left - DOT_ROOM, top - DOT_ROOM, right - left + 2 * DOT_ROOM + 1,
                  bottom - top + 2 * DOT_ROOM + 1};
}

Rect tape_hub_piece(const TapeDeck *deck, Point center, TapeTurn turn, int piece)
{
    Rect area = piece < TOOTH_PIECES ? tooth_piece(center, piece)
                                     : dot_piece(center, turn, piece - TOOTH_PIECES);
    return tape_even_area(deck, area);
}
