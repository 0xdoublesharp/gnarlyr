#include "ui/footer_hints.h"

#include <stdbool.h>

#include "gfx/text.h"
#include "ui/icons.h"
#include "ui/label.h"

_Static_assert(STR_CHIP_HOLD_BACK - STR_CHIP_VOL == FOOTER_KEY_HOLD_BACK - FOOTER_KEY_VOL,
               "key chips follow the key order");

static const char SEPARATOR[] = "\xC2\xB7";

enum {
    FOOTER_MEASURED = 8,
    FOOTER_GRID = BOARD_COMPACT_DISPLAY && BOARD_DISPLAY_HEIGHT < 200
};

typedef struct FooterInk {
    Color text;
    Color border;
} FooterInk;

typedef struct FooterCell {
#if BOARD_INPUT_HAS_WHEEL
    const char *key;
#endif
    int16_t chip;
    int16_t verb;
    int width;
} FooterCell;

typedef struct FooterPlan {
    FooterCell cells[FOOTER_MEASURED];
    int count;
    int gap;
    bool stacked;
} FooterPlan;

typedef struct FooterRun {
    const Font *font;
    Rect area;
    int inset;
    int line;
    FooterInk ink;
} FooterRun;

typedef struct FooterDraw {
    Canvas *canvas;
    const FooterRun *run;
    const FooterPlan *plan;
    FooterHints hints;
    int spread;
    bool grid;
} FooterDraw;

static int min_of(int first, int second)
{
    return first < second ? first : second;
}

static int max_of(int first, int second)
{
    return first > second ? first : second;
}

const char *footer_hints_key_name(FooterKey key)
{
    if (key == FOOTER_KEY_HOLD_POWER) {
        return i18n_text(STR_CHIP_HOLD_POWER);
    }
#if BOARD_INPUT_HAS_WHEEL
    static const uint16_t chips[] = {
        [FOOTER_KEY_VOL] = STR_CHIP_WHEEL,
        [FOOTER_KEY_PLAY] = STR_CHIP_CENTER,
        [FOOTER_KEY_MENU] = STR_SIDE_CW,
        [FOOTER_KEY_BACK] = STR_SIDE_CCW,
        [FOOTER_KEY_HOLD_PLAY] = STR_CHIP_HOLD_CENTER,
        [FOOTER_KEY_HOLD_BACK] = STR_CHIP_POWER_WHEEL,
        [FOOTER_KEY_VOL_DOWN] = STR_BUTTON_VOL_DOWN_TAP,
        [FOOTER_KEY_HOLD_VOL_DOWN] = STR_BUTTON_VOL_DOWN_HOLD,
    };
    return key == FOOTER_KEY_HOLD_MENU ? "" : i18n_text((StringId)chips[key]);
#else
    return i18n_text((StringId)((int)STR_CHIP_VOL + (int)key));
#endif
}

#if BOARD_INPUT_HAS_WHEEL
static bool wheel_turn(FooterKey key)
{
    return key == FOOTER_KEY_BACK || key == FOOTER_KEY_MENU;
}

static void draw_turn(Canvas *canvas, Rect box, FooterKey key, Color ink)
{
    static const uint16_t glyphs[][13] = {
        {0, 0, 0, 64, 64, 64, 1016, 64, 64, 64, 0, 0, 0},
        {0, 0x10f8, 0x13fe, 0x1f0e, 0x1e07, 0x1f83, 3, 3, 0x1807, 0x0e0e, 0x07fc, 0x01f0, 0}};
    static const int8_t offsets[] = {1, FOOTER_TURN_WIDTH - 13};
    int x = box.x + box.width - FOOTER_TURN_WIDTH;
    int y = box.y + (box.height - 12) / 2;
    for (int index = 0; index < 2; index++) {
        icon_draw_mask(canvas, (IconMask){x + offsets[index], y, key == FOOTER_KEY_BACK},
                       glyphs[index], ink);
    }
}
#endif

static void measure_key(const Font *font, FooterKey key, FooterCell *cell)
{
    int extra = 2 * FOOTER_CHIP_PADDING;
    const char *name = footer_hints_key_name(key);
#if BOARD_INPUT_HAS_WHEEL
    if (wheel_turn(key)) {
        name = i18n_text(STR_SIDE_KEY);
        extra += FOOTER_TURN_WIDTH;
    }
    cell->key = name;
#endif
    cell->chip = (int16_t)(text_width(font, name) + extra);
}

static void measure(const Font *font, const FooterHint *items, int padding, FooterPlan *plan)
{
    plan->gap = plan->stacked ? padding : 2 * FOOTER_HINT_GAP + text_width(font, SEPARATOR);
    for (int index = 0; index < plan->count; index++) {
        const FooterHint *hint = &items[index];
        measure_key(font, (FooterKey)hint->key, &plan->cells[index]);
        plan->cells[index].verb = (int16_t)text_width(font, i18n_text((StringId)hint->verb));
        FooterCell *cell = &plan->cells[index];
        cell->width = plan->stacked ? max_of(cell->chip, cell->verb)
                                    : cell->chip + FOOTER_CHIP_GAP + cell->verb;
    }
}

__attribute__((noinline)) static int line_end(const FooterPlan *plan, int first, int width,
                                              int *used)
{
    int total = plan->cells[first].width;
    int end = first + 1;
    while (end < plan->count && total + plan->gap + plan->cells[end].width <= width) {
        total += plan->gap + plan->cells[end].width;
        end++;
    }
    *used = total;
    return end;
}

#if BOARD_INPUT_HAS_WHEEL
int footer_hints_back_width(const Theme *theme)
{
    const Font *font = theme->fonts.small;
    return text_width(font, i18n_text(STR_SIDE_KEY)) + text_width(font, i18n_text(STR_CHIP_BACK)) +
           2 * FOOTER_CHIP_PADDING + FOOTER_TURN_WIDTH + FOOTER_CHIP_GAP;
}
#endif

static int count_lines(const FooterPlan *plan, int width)
{
    int lines = 0;
    int used = 0;
    for (int first = 0; first < plan->count; lines++) {
        first = line_end(plan, first, width, &used);
    }
    return lines;
}

static int line_height(const Theme *theme, bool stacked)
{
    return (stacked ? 2 : 1) * (font_line_height(theme->fonts.small) + FOOTER_LINE_SPACE);
}

int footer_hints_lines(const Theme *theme, FooterHints hints, int width)
{
    if (theme->hide_hints) {
        return 0;
    }
    FooterPlan plan;
    plan.count = min_of(hints.count, FOOTER_MEASURED);
    plan.stacked = theme_is_portrait(theme);
    measure(theme->fonts.small, hints.items, theme->metrics.padding, &plan);
    return count_lines(&plan, width);
}

int footer_hints_height(const Theme *theme, FooterHints hints)
{
    int width = theme->metrics.screen_width - 2 * theme->metrics.padding;
    return footer_hints_lines(theme, hints, width) * line_height(theme, theme_is_portrait(theme));
}

Rect footer_hints_area(const Theme *theme, Rect content, FooterHints hints)
{
    int height = min_of(content.height, footer_hints_height(theme, hints));
    return (Rect){content.x, content.y + content.height - height, content.width, height};
}

static void draw_chip(const FooterDraw *draw, Rect box)
{
    box.y += 1;
    box.height -= 1;
    canvas_outline_rect(draw->canvas, box, draw->run->ink.border);
}

__attribute__((noinline)) static void draw_cell(const FooterDraw *draw, Rect cell, int index)
{
    const FooterRun *run = draw->run;
    const FooterHint *hint = &draw->hints.items[index];
    FooterCell size = draw->plan->cells[index];
    TextStyle style = {run->font, run->ink.text, false};
    int high = font_line_height(style.font);
    int chip = min_of(size.chip, cell.width);
    Rect box = {cell.x, cell.y, chip, high};
    Rect words = {cell.x + chip + FOOTER_CHIP_GAP, cell.y, cell.width - chip - FOOTER_CHIP_GAP,
                  high};
    if (draw->plan->stacked) {
        box.x += (cell.width - chip) / 2;
        words = (Rect){cell.x + max_of(0, (cell.width - size.verb) / 2), cell.y + high, cell.width,
                       high};
    }
    draw_chip(draw, box);
    label_draw_serviced(draw->canvas, style, (Label){words, i18n_text((StringId)hint->verb)},
                        draw->hints.service);
    if (draw->hints.service != NULL) {
        draw->hints.service();
    }
    box.x += FOOTER_CHIP_PADDING;
    box.width -= 2 * FOOTER_CHIP_PADDING;
#if BOARD_INPUT_HAS_WHEEL
    const char *key = size.key;
    if (wheel_turn((FooterKey)hint->key) && box.width >= FOOTER_TURN_WIDTH) {
        draw_turn(draw->canvas, box, (FooterKey)hint->key, style.color);
        box.width -= FOOTER_TURN_WIDTH;
    }
#else
    const char *key = footer_hints_key_name((FooterKey)hint->key);
#endif
    label_draw_serviced(draw->canvas, style, (Label){box, key}, draw->hints.service);
}

static void footer_service(void (*service)(void))
{
    if (service != NULL) {
        service();
    }
}

static void draw_hint_row(const FooterDraw *draw, Rect row, int first, int end)
{
    const FooterPlan *plan = draw->plan;
    Rect clip = draw->canvas->clip;
    if (row.y >= clip.y + clip.height || row.y + row.height <= clip.y) {
        return;
    }
    int right = clip.x + clip.width;
    for (int index = first; index < end; index++) {
        Rect cell = {row.x, row.y, min_of(plan->cells[index].width, row.width), row.height};
        if (cell.x < right && cell.x + cell.width > clip.x) {
            draw_cell(draw, cell, index);
            footer_service(draw->hints.service);
        }
        row.x += cell.width;
        if (index + 1 < end && !plan->stacked && !draw->grid) {
            Rect mark = {row.x + FOOTER_HINT_GAP, row.y, plan->gap - 2 * FOOTER_HINT_GAP,
                         row.height};
            if (mark.x < right && mark.x + mark.width > clip.x) {
                Rect dot = {mark.x + mark.width / 2 - 1, mark.y + mark.height / 2 - 1, 2, 2};
                canvas_fill_rect(draw->canvas, dot, draw->run->ink.text);
                footer_service(draw->hints.service);
            }
        }
        row.x += plan->gap + draw->spread;
    }
}

static void draw_lines(Canvas *canvas, const FooterRun *run, FooterHints hints, int padding)
{
    Canvas clipped = canvas_clipped(canvas, run->area);
    if (rect_is_empty(clipped.clip)) {
        return;
    }
    int font_height = font_line_height(run->font);
    FooterPlan plan;
    plan.count = min_of(hints.count, FOOTER_MEASURED);
    plan.stacked = run->line > 2 * font_height;
    measure(run->font, hints.items, padding, &plan);
    footer_service(hints.service);
    FooterDraw draw = {&clipped, run, &plan, hints, 0, false};
    int width = run->area.width - 2 * run->inset;
    draw.grid = FOOTER_GRID && !plan.stacked && hints.align == FOOTER_ALIGN_START &&
                count_lines(&plan, width) > 1;
#if BOARD_INPUT_HAS_WHEEL
    if (hints.align == FOOTER_ALIGN_HEADER &&
        (plan.cells[0].width > width || run->line < font_height)) {
        return;
    }
#endif
    int high = (plan.stacked ? 2 : 1) * font_height;
    int left = run->area.x + run->inset;
    for (int first = 0, y = run->area.y; first < plan.count; y += run->line) {
        int used;
        int end = line_end(&plan, first, width, &used);
        int spare = width - min_of(used, width);
        int shift = plan.stacked || hints.align == FOOTER_ALIGN_CENTER ? spare / 2
                    : hints.align != FOOTER_ALIGN_START                ? spare
                                                                       : 0;
        Rect row = {left + shift, y + (run->line - high) / 2, width - shift, high};
        draw.spread = draw.grid && end - first > 1 ? spare / (end - first - 1) : 0;
        draw_hint_row(&draw, row, first, end);
        first = end;
    }
}

void footer_hints_draw(Canvas *canvas, const Theme *theme, Rect area, FooterHints hints)
{
    if (theme->hide_hints || hints.count == 0 || rect_is_empty(area)) {
        return;
    }
    const ThemeColors *colors = &theme->colors;
    bool header = BOARD_INPUT_HAS_WHEEL && hints.align == FOOTER_ALIGN_HEADER;
    if (!header) {
        canvas_fill_rect(canvas, area, colors->header_background);
        canvas_fill_rect(canvas, (Rect){area.x, area.y, area.width, 1}, colors->divider);
    }
    Color text = color_blend(colors->header_background, colors->header_text, FOOTER_VERB_ALPHA);
    Color border = color_blend(colors->header_background, colors->header_text, FOOTER_BORDER_ALPHA);
    FooterInk ink = {text, border};
    FooterRun run = {theme->fonts.small, area, header ? 0 : theme->metrics.padding,
                     header ? area.height : line_height(theme, theme_is_portrait(theme)), ink};
    draw_lines(canvas, &run, hints, theme->metrics.padding);
}

void footer_hints_draw_inline(Canvas *canvas, const Theme *theme, Rect area, FooterHints hints)
{
    if (theme->hide_hints) {
        return;
    }
    FooterRun run = {theme->fonts.small,
                     area,
                     0,
                     area.height,
                     {theme->colors.text, theme->colors.text_secondary}};
    draw_lines(canvas, &run, hints, theme->metrics.padding);
}
