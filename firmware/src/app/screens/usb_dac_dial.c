#include "usb_dac_looks.h"

#include "core/i18n.h"

enum {
    DIAL_ONE = 4096,
    DIAL_SPREAD = 2400,
    DIAL_LABEL_ROOM = 37,
    DIAL_LEAN = 14,
    DIAL_TIGHT_MARK = 2,
    DIAL_TIGHT = 60,
    DIAL_TOP = 30,
    DIAL_PERCENT = 100,
    DIAL_FULL = 1000,
    DIAL_RED = 830,
    DIAL_REST = -70,
    DIAL_PEG = 1060,
    DIAL_SHARE = 16,
    DIAL_ALPHA = 15,
    DIAL_NEEDLE_WIDTH = 26,
    DIAL_LINE_WIDTH = 21,
    DIAL_ARC_WIDTH = 20,
    DIAL_TICK = 7,
    DIAL_SMALL_TICK = 4,
    DIAL_SIDE = 3,
    DIAL_NEEDLE_CLEAR = 4,
    DIAL_LABEL_LIFT = 5,
    DIAL_POINTS = 6,
    DIAL_NAMES = 4,
    DIAL_MARKS = 9,
    DIAL_CORNER = 2,
    DIAL_INK_WORK = 3,
    DIAL_WORK_PER_SERVICE = 64,
    DIAL_GREEN = 0x07E0
};

typedef struct Dial {
    Point pivot;
    int radius;
    int half;
    int spread;
} Dial;

typedef struct Ray {
    int sine;
    int cosine;
} Ray;

typedef struct Stroke {
    int inner;
    int outer;
    int width;
    Color ink;
} Stroke;

static const int16_t SCALE[DIAL_POINTS][2] = {
    {0, DIAL_REST}, {1304, 0}, {5218, 400}, {10436, 660}, {20872, DIAL_FULL}, {24000, DIAL_PEG}};
static const int16_t MARKS[DIAL_MARKS] = {0, 400, 660, DIAL_FULL, 160, 280, 530, 755, 880};
static const char MARK_TEXT[DIAL_NAMES][6] = {"\xE2\x80\x93"
                                              "24",
                                              "\xE2\x80\x93"
                                              "12",
                                              "\xE2\x80\x93"
                                              "6",
                                              "0"};

int usb_dac_needle_of(int32_t position)
{
    int32_t mean = position / (DIAL_SHARE * DIAL_SHARE);
    const int16_t (*from)[2] = SCALE;
    while (mean >= from[1][0]) {
        if (++from == SCALE + DIAL_POINTS - 1) {
            return DIAL_PEG;
        }
    }
    return from[0][1] + (mean - from[0][0]) * (from[1][1] - from[0][1]) / (from[1][0] - from[0][0]);
}

Color usb_dac_light_of(const ThemeColors *colors)
{
    bool dark = (colors->background & DIAL_GREEN) < (colors->text & DIAL_GREEN);
    return dark ? colors->text : colors->background;
}

static Dial dial_of(Rect face)
{
    int half = face.width / 2 - DIAL_LABEL_ROOM;
    int top = face.height * DIAL_TOP / DIAL_PERCENT;
    int radius = half * DIAL_ONE / DIAL_SPREAD;
    radius = radius > face.height - top ? radius : face.height - top;
    return (Dial){
        {face.x + face.width / 2, face.y + top + radius}, radius, half, half * DIAL_ONE / radius};
}

static Ray ray_at(const Dial *dial, int mark)
{
    int sine = dial->spread * (2 * mark - DIAL_FULL) / DIAL_FULL;
    int square = sine * sine / DIAL_ONE;
    return (Ray){sine, DIAL_ONE - square / 2 - square * square / DIAL_ONE / 7};
}

static void ink_pixel(Canvas *canvas, Point at, int cover, Color ink)
{
    if (cover > 0) {
        canvas_blend_pixel(canvas, at, ink, (uint8_t)(cover < DIAL_ALPHA ? cover : DIAL_ALPHA));
    }
}

static int magnitude(int value)
{
    return value < 0 ? -value : value;
}

static void draw_ray(Canvas *canvas, const Dial *dial, Ray ray, Stroke stroke)
{
    for (int y = canvas->clip.y; y < canvas->clip.y + canvas->clip.height; y++) {
        int rise = dial->pivot.y - y;
        int reach = rise * DIAL_ONE / ray.cosine;
        if (reach < stroke.inner - DIAL_SIDE || reach > stroke.outer + DIAL_SIDE) {
            continue;
        }
        int middle = rise * ray.sine / ray.cosine;
        for (int across = middle - DIAL_SIDE; across <= middle + DIAL_SIDE; across++) {
            int along = (across * ray.sine + rise * ray.cosine) / DIAL_ONE;
            int away = magnitude(across * ray.cosine - rise * ray.sine) * DIAL_SHARE / DIAL_ONE;
            if (along >= stroke.inner && along <= stroke.outer) {
                ink_pixel(canvas, (Point){dial->pivot.x + across, y}, stroke.width - away,
                          stroke.ink);
            }
        }
        audio_visual_service();
    }
}

static bool draw_arc_pixel(Canvas *canvas, const UsbDacArc *arc, Point at, int beyond)
{
    int across = at.x - arc->middle.x;
    int away = magnitude(across * across + beyond) * DIAL_SHARE / 2;
    if (magnitude(across) > arc->half || away >= 2 * DIAL_ARC_WIDTH * arc->radius) {
        return false;
    }
    bool red = across > arc->turn;
    int width = red ? DIAL_ARC_WIDTH + DIAL_SHARE / 2 : DIAL_ARC_WIDTH;
    ink_pixel(canvas, at, width - away / arc->radius, red ? arc->red : arc->ink);
    return true;
}

void usb_dac_arc_draw(Canvas *canvas, const UsbDacArc *arc)
{
    Rect clip = canvas->clip;
    for (int y = clip.y; y < clip.y + clip.height; y++) {
        int rise = arc->middle.y - y;
        int beyond = rise * rise - arc->radius * arc->radius;
        int work = 0;
        for (int x = clip.x; x < clip.x + clip.width; x++) {
            work += draw_arc_pixel(canvas, arc, (Point){x, y}, beyond) ? DIAL_INK_WORK : 1;
            if (work >= DIAL_WORK_PER_SERVICE) {
                audio_visual_service();
                work = 0;
            }
        }
        audio_visual_service();
    }
}

static void draw_name(const UsbPainter *painter, const Dial *dial, int mark, Color ink)
{
    const Font *font = painter->theme->fonts.small;
    Ray ray = ray_at(dial, MARKS[mark]);
    int reach = dial->radius + DIAL_LABEL_LIFT;
    int width = text_width(font, MARK_TEXT[mark]);
    int left = reach * ray.sine / DIAL_ONE + width * ray.sine / DIAL_ONE * DIAL_LEAN / DIAL_SHARE;
    Rect label = {dial->pivot.x + left - width / 2,
                  dial->pivot.y - reach * ray.cosine / DIAL_ONE - font->ascent, width,
                  font->ascent + font->descent};
    if (usb_screen_touches(painter, label) &&
        (mark != DIAL_TIGHT_MARK || dial->half > DIAL_TIGHT)) {
        usb_screen_text(painter, label, (TextStyle){font, ink, false}, MARK_TEXT[mark]);
    }
}

static void draw_letters(const UsbPainter *painter, Rect face, int side, Color ink)
{
    TextStyle style = {painter->theme->fonts.small, ink, false};
    int line = font_line_height(style.font);
    int inset = painter->theme->metrics.padding / 2 + 2;
    Rect row = {face.x + inset, face.y + face.height - line - 2, face.width - 2 * inset, line};
    if (!usb_screen_touches(painter, row)) {
        return;
    }
    char unit[USB_SCREEN_TEXT_CAPACITY];
    usb_screen_format_one(unit, STR_EQ_GAIN, "");
    usb_screen_text(painter, row, style,
                    i18n_text(side == 0 ? STR_USB_DAC_LEFT : STR_USB_DAC_RIGHT));
    int width = text_width(style.font, unit);
    row.x += row.width - width;
    row.width = width;
    usb_screen_text(painter, row, style, unit);
}

static void draw_plate(Canvas *canvas, Rect face, Color plate)
{
    for (int row = 0; row < canvas->clip.height; row++) {
        int y = canvas->clip.y + row;
        int above = y - face.y;
        int below = face.height - 1 - above;
        int cut = DIAL_CORNER - (above < below ? above : below);
        cut = cut > 0 ? cut : 0;
        canvas_fill_rect(canvas, (Rect){face.x + cut, y, face.width - 2 * cut, 1}, plate);
        audio_visual_service();
    }
}

Rect usb_dac_needle_area(Rect face, int row, int before, int after)
{
    Dial dial = dial_of(face);
    Ray first = ray_at(&dial, before < after ? before : after);
    Ray last = ray_at(&dial, before < after ? after : before);
    int rows = face.height - row < USB_DAC_NEEDLE_ROWS ? face.height - row : USB_DAC_NEEDLE_ROWS;
    int high = dial.pivot.y - face.y - row;
    int low = high - rows + 1;
    if (low > dial.radius) {
        return (Rect){0};
    }
    int left = (first.sine < 0 ? high : low) * first.sine / first.cosine - DIAL_SIDE;
    int right = (last.sine > 0 ? high : low) * last.sine / last.cosine + DIAL_SIDE + 1;
    return (Rect){dial.pivot.x + left, face.y + row, right - left, rows};
}

static void draw_scale(const UsbPainter *painter, const Dial *dial, Color ink, Color red)
{
    UsbDacArc arc = {dial->pivot, dial->radius,
                     dial->half,  dial->half * (2 * DIAL_RED - DIAL_FULL) / DIAL_FULL,
                     ink,         red};
    usb_dac_arc_draw(painter->canvas, &arc);
    usb_screen_service(painter->scene);
    for (int mark = 0; mark < DIAL_MARKS; mark++) {
        bool named = mark < DIAL_NAMES;
        Color shade = MARKS[mark] > DIAL_RED ? red : ink;
        int tick = named ? DIAL_TICK : DIAL_SMALL_TICK;
        draw_ray(painter->canvas, dial, ray_at(dial, MARKS[mark]),
                 (Stroke){dial->radius - tick, dial->radius, DIAL_LINE_WIDTH, shade});
        if (named) {
            draw_name(painter, dial, mark, shade);
            usb_screen_service(painter->scene);
        }
    }
}

void usb_dac_dial_draw(const UsbPainter *painter, Rect face, int side)
{
    const ThemeColors *colors = &painter->theme->colors;
    const UsbDacMotion *motion = painter->scene->motion;
    Color plate = usb_dac_light_of(colors);
    Color ink = plate == colors->text ? colors->background : colors->text;
    Dial dial = dial_of(face);
    Canvas canvas = canvas_clipped(painter->canvas, face);
    UsbPainter inside = *painter;
    inside.canvas = &canvas;
    draw_plate(&canvas, face, plate);
    draw_scale(&inside, &dial, ink, color_between(colors->danger, ink, 1, DIAL_SIDE));
    draw_letters(&inside, face, side, color_between(ink, plate, 1, DIAL_SIDE));
    int needle = motion != NULL ? motion->needles[side] : usb_dac_needle_of(0);
    draw_ray(&canvas, &dial, ray_at(&dial, needle),
             (Stroke){0, dial.radius - DIAL_NEEDLE_CLEAR, DIAL_NEEDLE_WIDTH, ink});
}
