#include "usb_screen_parts.h"

#include "core/i18n.h"
#include "core/utf8.h"
#include "extra_font.h"
#include "gfx/font_pack.h"
#include "ui/label.h"

static const char NOTE_TEMPLATE[] = "888.8";
static const char PLACEHOLDER[] = "{0}";

enum {
    HERO_SMALL_TEXT = 0,
    HERO_SCALE = 2,
    ARROW_SHARE = 3,
    ARROW_WIDTH_HALVES = 3,
    BAR_HEIGHT = 6,
    INLINE_WIDTH = 260,
    DIM_STEPS = 5,
    LED_SHARE = 2,
    ARROW_GAP = 2
};

typedef struct TrafficLayout {
    Rect hero;
    Rect caption;
    Rect drives[USB_SCENE_DRIVES];
    int scale;
    bool inline_bars;
} TrafficLayout;

typedef struct DriveView {
    UsbSceneDrive drive;
    UsbSceneUsage usage;
} DriveView;

typedef struct DriveRow {
    Rect led;
    Rect name;
    Rect arrows;
    Rect bar;
    Rect note;
} DriveRow;

typedef struct HeroRow {
    Rect up;
    Rect down;
    Rect number;
    Rect unit;
} HeroRow;

static int larger(int first, int second)
{
    return first > second ? first : second;
}

static int widest_digit(const Font *font)
{
    char digit[2] = {'0', '\0'};
    int widest = 0;
    for (; digit[0] <= '9'; digit[0]++) {
        widest = larger(widest, text_width(font, digit));
    }
    return widest;
}

static int number_width(const Font *font)
{
    char text[USB_SCREEN_NUMBER_CAPACITY];
    usb_screen_rate_text(text, USB_METER_RATE_LIMIT);
    int digit = widest_digit(font);
    int width = 0;
    for (const char *cursor = text; *cursor != '\0'; cursor++) {
        char one[2] = {*cursor, '\0'};
        width += *cursor >= '0' && *cursor <= '9' ? digit : text_width(font, one);
    }
    return width;
}

static const Font *hero_font(const Theme *theme, int scale)
{
    return BOARD_COMPACT_DISPLAY && scale == HERO_SMALL_TEXT ? theme->fonts.small
                                                             : theme->fonts.title;
}

static HeroRow hero_row(const Theme *theme, Rect hero, int scale)
{
    const Font *font = hero_font(theme, scale);
    scale = BOARD_COMPACT_DISPLAY && scale == HERO_SMALL_TEXT ? 1 : scale;
    int gap = theme->metrics.padding / 2;
    int side = hero.height * 2 / ARROW_SHARE;
    int arrow = (side - gap) / 2;
    int width = (arrow * ARROW_WIDTH_HALVES / 2) | 1;
    int top = hero.y + (hero.height - side) / 2;
    HeroRow row = {.up = {hero.x, top, width, arrow},
                   .down = {hero.x, top + side - arrow, width, arrow}};
    row.number =
        (Rect){hero.x + row.up.width + gap, hero.y, number_width(font) * scale, hero.height};
    const Font *small = theme->fonts.small;
    int baseline = hero.y + font->ascent * scale;
    row.unit = (Rect){row.number.x + row.number.width + gap, baseline - small->ascent,
                      text_width(small, i18n_text(STR_USB_RATE_UNIT)), font_line_height(small)};
    return row;
}

static bool hero_fits(const Theme *theme, Rect column, int scale)
{
    int ascent = theme->fonts.title->ascent;
    Rect hero = {column.x, column.y, column.width, scale * ascent + theme->metrics.padding / 2};
    HeroRow row = hero_row(theme, hero, scale);
    return row.unit.x + row.unit.width <= column.x + column.width;
}

static TrafficLayout traffic_layout(const UsbPainter *painter)
{
    const Theme *theme = painter->theme;
    Rect column = usb_screen_column(&painter->layout);
    int small = font_line_height(theme->fonts.small);
    int gap = theme->metrics.padding / 2;
    TrafficLayout layout = {.inline_bars = column.width >= INLINE_WIDTH};
    int drive = layout.inline_bars ? small : small + BAR_HEIGHT;
    int drive_gap = layout.inline_bars ? gap : gap / 2;
    int caption = layout.inline_bars ? small : 2 * small;
    int drives = USB_SCENE_DRIVES;
    if (BOARD_COMPACT_DISPLAY) {
        int slots = larger(0, (column.height + drive_gap) / (drive + drive_gap));
        drives = slots < drives ? slots : drives;
    }
    int room = column.height - drives * drive - larger(0, drives - 1) * drive_gap;
    int ascent = theme->fonts.title->ascent;
    bool tall = room - caption - gap >= HERO_SCALE * ascent + gap;
    layout.scale = tall && hero_fits(theme, column, HERO_SCALE) ? HERO_SCALE : 1;
    int hero = layout.scale * ascent + (layout.scale == 1 ? theme->fonts.small->descent : gap);
    if (BOARD_COMPACT_DISPLAY) {
        if (hero > room) {
            layout.scale = HERO_SMALL_TEXT;
            hero = small <= room ? small : 0;
        }
        caption = caption <= room - hero ? caption : 0;
    }
    layout.hero = (Rect){column.x, column.y, column.width, hero};
    layout.caption = (Rect){column.x, column.y + hero, column.width, caption};
    int bottom = column.y + column.height;
    for (int lun = 0; lun < drives; lun++) {
        int top = bottom - (drives - lun) * drive - (drives - 1 - lun) * drive_gap;
        layout.drives[lun] = (Rect){column.x, top, column.width, drive};
    }
    return layout;
}

int usb_screen_draw_scaled(const UsbPainter *painter, TextStyle style, Rect box, const char *text)
{
    int scale = box.height / style.font->ascent;
    scale = scale < 1 ? 1 : scale;
    int baseline = box.y + style.font->ascent * scale;
    const char *cursor = text;
    for (uint32_t point = utf8_next(&cursor); point != 0; point = utf8_next(&cursor)) {
        const Glyph *glyph = font_find_glyph(style.font, point);
        if (glyph != NULL) {
            int cell = text_cell_width(style, point, glyph->advance) * scale;
            int left = box.x + (cell - glyph->advance * scale) / 2 + glyph->left * scale;
            Rect ink = {left, baseline - glyph->top * scale, glyph->width * scale,
                        glyph->height * scale};
            text_draw_glyph_scaled(painter->canvas, style, ink, point, scale);
            box.x += cell;
        }
    }
    return box.x;
}

static void draw_arrow(const UsbPainter *painter, Rect box, bool down, Color ink)
{
    for (int row = 0; row < box.height; row++) {
        int from_tip = down ? box.height - 1 - row : row;
        int half = (from_tip + 1) * box.width / (2 * box.height);
        canvas_fill_rect(painter->canvas,
                         (Rect){box.x + box.width / 2 - half, box.y + row, 2 * half + 1, 1}, ink);
    }
}

static Color direction_color(const Theme *theme, bool down)
{
    return down ? theme->colors.success : theme->colors.accent;
}

static Color arrow_color(const Theme *theme, bool lit, bool down)
{
    return lit ? direction_color(theme, down) : theme->colors.text_tertiary;
}

static void draw_hero(const UsbPainter *painter, const TrafficLayout *layout)
{
    const Theme *theme = painter->theme;
    const UsbScene *scene = painter->scene;
    HeroRow row = hero_row(theme, layout->hero, layout->scale);
    bool reading = scene->lit[USB_METER_READ];
    bool writing = scene->lit[USB_METER_WRITE];
    draw_arrow(painter, row.up, false, arrow_color(theme, reading, false));
    draw_arrow(painter, row.down, true, arrow_color(theme, writing, true));
    char number[USB_SCREEN_NUMBER_CAPACITY];
    usb_screen_rate_text(number, scene->busy ? scene->rate : 0);
    Color ink = scene->busy ? theme->colors.text : theme->colors.text_tertiary;
    TextStyle style = {hero_font(theme, layout->scale), ink, true};
    int scale = BOARD_COMPACT_DISPLAY && layout->scale == HERO_SMALL_TEXT ? 1 : layout->scale;
    Rect box = row.number;
    box.x += box.width - text_style_width(style, number) * scale;
    usb_screen_draw_scaled(painter, style, box, number);
    usb_screen_text(painter, row.unit,
                    (TextStyle){theme->fonts.small, theme->colors.text_secondary, false},
                    i18n_text(STR_USB_RATE_UNIT));
}

static void draw_caption(const UsbPainter *painter, Rect area, bool split)
{
    const Theme *theme = painter->theme;
    const UsbScene *scene = painter->scene;
    char read[USB_SCREEN_TEXT_CAPACITY];
    char written[USB_SCREEN_TEXT_CAPACITY];
    usb_screen_size_text(read, scene->meter.sectors[USB_METER_READ]);
    usb_screen_size_text(written, scene->meter.sectors[USB_METER_WRITE]);
    if (split) {
        Rect row = {area.x, area.y, area.width, area.height / 2};
        usb_screen_row(painter, row, i18n_text(STR_USB_STAT_READ), read);
        row.y += row.height;
        usb_screen_row(painter, row, i18n_text(STR_USB_STAT_WRITTEN), written);
        return;
    }
    char text[USB_SCREEN_TEXT_CAPACITY];
    StringBuilder builder = string_builder_make(text, sizeof text);
    const char *arguments[] = {read, written};
    i18n_format(&builder, STR_USB_TOTALS, arguments, 2);
    usb_screen_text(painter, area,
                    (TextStyle){theme->fonts.small, theme->colors.text_secondary, true}, text);
}

static DriveView view_of(const UsbPainter *painter, int lun)
{
    return (DriveView){painter->scene->drives[lun], painter->scene->usage[lun]};
}

static void drive_note(char *text, DriveView view)
{
    if (view.drive.state == USB_SCENE_DRIVE_ABSENT) {
        usb_screen_format_one(text, STR_USB_NO_CARD, "");
    } else if (view.drive.state == USB_SCENE_DRIVE_EJECTED) {
        usb_screen_format_one(text, STR_USB_EJECTED, "");
    } else if (view.usage.free_sectors == USB_SCENE_FREE_UNKNOWN) {
        char size[USB_SCREEN_TEXT_CAPACITY];
        usb_screen_size_text(size, view.drive.sectors);
        usb_screen_format_one(text, STR_USB_TOTAL, size);
    } else {
        char size[USB_SCREEN_TEXT_CAPACITY];
        usb_screen_size_text(size, view.usage.free_sectors);
        usb_screen_format_one(text, STR_USB_FREE, size);
    }
}

static int placed_width(TextStyle style, StringId id, int argument)
{
    return text_style_width(style, i18n_text(id)) - text_style_width(style, PLACEHOLDER) + argument;
}

static int note_width(const Theme *theme)
{
    TextStyle figures = {theme->fonts.small, theme->colors.text_secondary, true};
    int size = placed_width(figures, STR_USB_GB, text_style_width(figures, NOTE_TEMPLATE));
    int widest = larger(placed_width(figures, STR_USB_FREE, size),
                        placed_width(figures, STR_USB_TOTAL, size));
    widest = larger(widest, text_style_width(figures, i18n_text(STR_USB_NO_CARD)));
    return larger(widest, text_style_width(figures, i18n_text(STR_USB_EJECTED)));
}

static int widest_name(const Theme *theme)
{
    return larger(text_width(theme->fonts.small, i18n_text(STR_USB_STAT_INTERNAL)),
                  text_width(theme->fonts.small, i18n_text(STR_USB_STAT_CARD)));
}

static DriveRow drive_row(const UsbPainter *painter, const TrafficLayout *layout, int lun)
{
    const Theme *theme = painter->theme;
    Rect area = layout->drives[lun];
    int line = font_line_height(theme->fonts.small);
    int gap = theme->metrics.padding / (layout->inline_bars ? 2 : 4);
    int led = line / LED_SHARE;
    int name = widest_name(theme);
    int note = note_width(theme);
    int arrow = (line - ARROW_GAP) / 2;
    int column = (arrow * ARROW_WIDTH_HALVES / 2) | 1;
    DriveRow row = {.led = {area.x, area.y + (line - led) / 2, led, led},
                    .name = {area.x + led + gap, area.y, name, line},
                    .arrows = {area.x + led + gap + name + gap, area.y, column, line},
                    .note = {area.x + area.width - note, area.y, note, line}};
    int left = row.arrows.x + row.arrows.width + gap;
    if ((BOARD_COMPACT_DISPLAY || !layout->inline_bars) && row.note.x < left) {
        row.note.x = left;
        int width = area.x + area.width - left;
        row.note.width = BOARD_COMPACT_DISPLAY ? larger(0, width) : width;
    }
    row.bar = (Rect){left, area.y + (line - BAR_HEIGHT) / 2, row.note.x - gap - left, BAR_HEIGHT};
    if (!layout->inline_bars) {
        row.bar = (Rect){row.name.x, area.y + line, area.x + area.width - row.name.x, BAR_HEIGHT};
    }
    return row;
}

static Color dim(const Theme *theme, Color color)
{
    return color_between(theme->colors.backdrop_bottom, color, 1, DIM_STEPS);
}

static Color glow_color(const Theme *theme, Color lit, uint8_t glow, bool mounted)
{
    Color rest = dim(theme, mounted ? lit : theme->colors.text_tertiary);
    return mounted ? color_between(rest, lit, glow, USB_METER_GLOW_FULL) : rest;
}

static void draw_lights(const UsbPainter *painter, const DriveRow *row, DriveView view)
{
    const Theme *theme = painter->theme;
    bool mounted = view.drive.state == USB_SCENE_DRIVE_MOUNTED;
    bool used = mounted && view.usage.reads + view.usage.writes != 0;
    canvas_fill_rect(painter->canvas, row->led,
                     used ? theme->colors.success
                          : glow_color(theme, theme->colors.success, 0, mounted));
    Rect column = row->arrows;
    int arrow = (column.height - ARROW_GAP) / 2;
    Rect up = {column.x, column.y, column.width, arrow};
    Rect down = {column.x, column.y + column.height - arrow, column.width, arrow};
    draw_arrow(painter, up, false,
               glow_color(theme, theme->colors.accent, view.usage.read_glow, mounted));
    draw_arrow(painter, down, true,
               glow_color(theme, theme->colors.success, view.usage.write_glow, mounted));
}

static void draw_tank(const UsbPainter *painter, Rect bar, DriveView view)
{
    const ThemeColors *colors = &painter->theme->colors;
    UsbSceneDrive drive = view.drive;
    uint32_t free = view.usage.free_sectors;
    bool mounted = drive.state == USB_SCENE_DRIVE_MOUNTED;
    Color edge = mounted ? usb_screen_tint(colors->accent, colors->backdrop_bottom)
                         : dim(painter->theme, colors->text_tertiary);
    canvas_fill_rect(painter->canvas, bar, edge);
    Rect inside = {bar.x + 1, bar.y + 1, bar.width - 2, bar.height - 2};
    canvas_fill_rect(painter->canvas, inside, colors->backdrop_bottom);
    if (free == USB_SCENE_FREE_UNKNOWN || free > drive.sectors || drive.sectors == 0 ||
        drive.state == USB_SCENE_DRIVE_ABSENT) {
        return;
    }
    uint64_t used = (uint64_t)(drive.sectors - free) * (uint32_t)inside.width;
    inside.width = (int)(used / drive.sectors);
    canvas_fill_rect(painter->canvas, inside, mounted ? colors->accent : edge);
}

static void draw_drive(const UsbPainter *painter, const TrafficLayout *layout, int lun)
{
    const Theme *theme = painter->theme;
    if (!usb_screen_touches(painter, layout->drives[lun])) {
        return;
    }
    DriveView drive = view_of(painter, lun);
    DriveRow row = drive_row(painter, layout, lun);
    char note[USB_SCREEN_TEXT_CAPACITY];
    drive_note(note, drive);
    draw_lights(painter, &row, drive);
    StringId name = lun == 0 ? STR_USB_STAT_INTERNAL : STR_USB_STAT_CARD;
    usb_screen_text(painter, row.name, (TextStyle){theme->fonts.small, theme->colors.text, false},
                    i18n_text(name));
    if (row.bar.width > 0) {
        draw_tank(painter, row.bar, drive);
    }
    TextStyle figures = {theme->fonts.small, theme->colors.text_secondary, true};
    int width = text_style_width(figures, note);
    if (BOARD_COMPACT_DISPLAY && width > row.note.width &&
        drive.drive.state == USB_SCENE_DRIVE_MOUNTED) {
        uint32_t sectors = drive.usage.free_sectors == USB_SCENE_FREE_UNKNOWN
                               ? drive.drive.sectors
                               : drive.usage.free_sectors;
        usb_screen_size_text(note, sectors);
        width = text_style_width(figures, note);
    }
    width = width < row.note.width ? width : row.note.width;
    Rect right = {row.note.x + row.note.width - width, row.note.y, width, row.note.height};
    usb_screen_text(painter, right, figures, note);
}

static bool draw_font_hint(const UsbPainter *painter, const TrafficLayout *layout)
{
    if (painter->scene->busy || painter->scene->written_kib || font_pack_extra_attached()) {
        return false;
    }
    Rect area = layout->hero;
    area.height = layout->drives[0].y - area.y;
    const Theme *theme = painter->theme;
    char text[USB_SCREEN_TEXT_CAPACITY];
    usb_screen_format_one(text, STR_USB_MUSIC_FONT, MUSIC_FONT_URL);
    TextStyle style = {theme->fonts.small, theme->colors.text_secondary, false};
    label_draw_wrapped_serviced(painter->canvas, style, (Label){area, text},
                                painter->scene->service);
    return true;
}

void usb_screen_draw_traffic(const UsbPainter *painter)
{
    usb_screen_draw_frame(painter, charge_screen_usb_title(painter->status.view));
    if (painter->details) {
        usb_screen_draw_stats(painter);
        return;
    }
#if !BOARD_COMPACT_DISPLAY
    if (usb_screen_touches(painter, painter->layout.art)) {
        usb_screen_draw_graph(painter);
    }
#endif
    if (!usb_screen_touches(painter, usb_screen_column(&painter->layout))) {
        return;
    }
    TrafficLayout layout = traffic_layout(painter);
    bool hint = draw_font_hint(painter, &layout);
    if (!hint && usb_screen_touches(painter, layout.hero)) {
        draw_hero(painter, &layout);
    }
    if (!hint && usb_screen_touches(painter, layout.caption)) {
        draw_caption(painter, layout.caption, !layout.inline_bars);
    }
    for (int lun = 0; lun < USB_SCENE_DRIVES; lun++) {
        draw_drive(painter, &layout, lun);
    }
}

Rect usb_screen_drive_lights(const Theme *theme, AppUsbStatus status, int lun)
{
    UsbPainter painter = {.theme = theme,
                          .status = status,
                          .scene = usb_screen_scene(status),
                          .layout = usb_screen_layout(theme, status)};
    TrafficLayout layout = traffic_layout(&painter);
    if (BOARD_COMPACT_DISPLAY && layout.drives[lun].height == 0) {
        return layout.drives[lun];
    }
    DriveRow row = drive_row(&painter, &layout, lun);
    int top = row.led.y < row.arrows.y ? row.led.y : row.arrows.y;
    int bottom = row.arrows.y + row.arrows.height;
    return (Rect){row.led.x, top, row.arrows.x + row.arrows.width - row.led.x, bottom - top};
}

Rect usb_screen_activity(const Theme *theme, AppUsbStatus status)
{
    UsbPainter painter = {.theme = theme,
                          .status = status,
                          .scene = usb_screen_scene(status),
                          .layout = usb_screen_layout(theme, status)};
    return traffic_layout(&painter).hero;
}

Rect usb_screen_rate_box(const Theme *theme, AppUsbStatus status)
{
    UsbPainter painter = {.theme = theme,
                          .status = status,
                          .scene = usb_screen_scene(status),
                          .layout = usb_screen_layout(theme, status)};
    TrafficLayout layout = traffic_layout(&painter);
    return BOARD_COMPACT_DISPLAY && rect_is_empty(layout.hero)
               ? layout.hero
               : hero_row(theme, layout.hero, layout.scale).number;
}
