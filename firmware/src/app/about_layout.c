#include "about_layout.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app_screens.h"
#include "core/hash.h"
#include "core/i18n.h"
#include "core/string_builder.h"
#include "core/utf8.h"
#include "gfx/font.h"
#include "gfx/text.h"
#include "ui/brand_mark.h"
#include "ui/header.h"
#include "ui/label.h"
#include "ui/list_view.h"
#include "ui/theme.h"

enum {
    ABOUT_NOTICE_BYTES = 128,
    ABOUT_VALUE_LINES = 3
};

static const uint32_t *notice_names;
static uint8_t value_lines[DIAGNOSTICS_ITEM_COUNT];
static uint32_t fit_keys[DIAGNOSTICS_ITEM_COUNT];

static int row_count(const MenuScreen *menu)
{
    int count = menu->config.item_count;
    return count < DIAGNOSTICS_ITEM_COUNT ? count : DIAGNOSTICS_ITEM_COUNT;
}

static int value_room(const ListView *list, int index, int width)
{
    const ListModel *model = list->model;
    if (model->opens(model->context, index)) {
        width -= list_view_chevron_width(list->theme) + list->theme->metrics.detail_gap;
    }
    return width;
}

static uint32_t mix_text(uint32_t key, const char *text)
{
    for (; *text != '\0'; text++) {
        key = hash_mix_byte(key, (uint8_t)*text);
    }
    return hash_mix_byte(key, 0);
}

static uint32_t fit_key(const Theme *theme, const char *label, const char *detail, int width)
{
    uint32_t key = (uint32_t)width ^ (uint32_t)(uintptr_t)theme->fonts.body ^
                   (uint32_t)(uintptr_t)theme->fonts.title * HASH_PRIME;
    key = mix_text(mix_text(key ^ (uint32_t)theme_is_portrait(theme), label), detail);
    return key | 1u;
}

static int lines_needed(const ListView *list, int index, const char *detail, int room)
{
    const Theme *theme = list->theme;
    const char *label = list->model->label(list->model->context, index);
    const Font *beside = theme_is_portrait(theme) ? theme->fonts.small : theme->fonts.body;
    if (text_width(theme->fonts.title, label) + theme->metrics.detail_gap +
            text_width(beside, detail) <=
        room) {
        return 0;
    }
    int lines = label_wrap_count(theme->fonts.small, detail, room);
    return lines < ABOUT_VALUE_LINES ? lines : ABOUT_VALUE_LINES;
}

static void fit_row(const ListView *list, int index, int width)
{
    const ListModel *model = list->model;
    const char *detail = model->detail(model->context, index);
    if (detail == NULL) {
        value_lines[index] = 0;
        fit_keys[index] = 0;
        return;
    }
    uint32_t key = fit_key(list->theme, model->label(model->context, index), detail, width);
    if (fit_keys[index] != key) {
        fit_keys[index] = key;
        value_lines[index] =
            (uint8_t)lines_needed(list, index, detail, value_room(list, index, width));
    }
}

static int height_at(const ListView *list, int index)
{
    int lines = value_lines[index];
    int under = lines * font_line_height(list->theme->fonts.small);
    return list_view_row_height(list) + (lines > 0 ? under + LIST_VIEW_DETAIL_LINE_GAP : 0);
}

static int rows_height(const ListView *list, int first, int last)
{
    int height = 0;
    for (int index = first; index <= last; index++) {
        height += height_at(list, index);
    }
    return height;
}

static int measure(const ListView *list, int count, int width)
{
    for (int index = 0; index < count; index++) {
        fit_row(list, index, width);
    }
    return rows_height(list, 0, count - 1);
}

static int bar_width(const Theme *theme)
{
    return theme->metrics.scrollbar_width + theme->metrics.scrollbar_inset;
}

static int text_width_of(const MenuScreen *menu, Rect content)
{
    const ListView *list = &menu->list;
    int count = row_count(menu);
    int wide = content.width - 2 * list->theme->metrics.padding;
    int narrow = wide - bar_width(list->theme);
    return measure(list, count, narrow) > content.height ? narrow : wide;
}

static bool any_wraps(int count)
{
    for (int index = 0; index < count; index++) {
        if (value_lines[index] > 0) {
            return true;
        }
    }
    return false;
}

static int last_top(const ListView *list, int count, int room)
{
    int top = count - 1;
    while (top > 0 && rows_height(list, top - 1, count - 1) <= room) {
        top--;
    }
    return top;
}

static void draw_rtl_value(Canvas *canvas, TextStyle style, Rect lines, const char *text, int count)
{
    int line_height = font_line_height(style.font);
    const char *cursor = text;
    for (int line = 0; line < count && *cursor != '\0'; line++, lines.y += line_height) {
        char piece[ABOUT_NOTICE_BYTES];
        const char *shown = cursor;
        int width = text_width(style.font, cursor);
        if (line + 1 < count) {
            size_t taken = label_wrap_line(style.font, cursor, lines.width);
            size_t copy = taken < sizeof piece - 1 ? taken : sizeof piece - 1;
            copy = utf8_complete_length(cursor, copy);
            __builtin_memcpy(piece, cursor, copy);
            piece[copy] = '\0';
            shown = piece;
            width = text_width(style.font, shown);
            cursor += copy < taken ? copy : taken;
            while (*cursor == ' ') {
                cursor++;
            }
        } else if (width > lines.width) {
            LabelFit fit = label_fit(style.font, cursor, lines.width);
            width = text_width_until(style.font, cursor, cursor + fit.byte_count) +
                    (fit.ellipsis ? text_width(style.font, "\xE2\x80\xA6") : 0);
        }
        Rect area = {lines.x, lines.y, lines.width, line_height};
        if (width < area.width) {
            area.x += area.width - width;
            area.width = width;
        }
        label_draw(canvas, style, (Label){area, shown});
    }
}

static void draw_value(const ListView *list, Canvas *canvas, int index, Rect area)
{
    const Theme *theme = list->theme;
    const ListModel *model = list->model;
    int pad = theme->metrics.padding;
    int width = value_room(list, index, area.width - 2 * pad);
    Rect lines = {i18n_is_rtl() ? area.x + area.width - pad - width : area.x + pad,
                  area.y + theme->metrics.row_height + LIST_VIEW_DETAIL_LINE_GAP, width,
                  value_lines[index] * font_line_height(theme->fonts.small)};
    bool selected = list_view_row_selected(list, index);
    Color ink = theme_selected_ink(theme, selected, theme->colors.text_secondary);
    TextStyle style = {theme->fonts.small, ink, false};
    const char *text = model->detail(model->context, index);
    if (i18n_is_rtl()) {
        draw_rtl_value(canvas, style, lines, text, value_lines[index]);
        return;
    }
    label_draw_paragraph(canvas, style, (Label){lines, text});
}

static void draw_row(const MenuScreen *menu, Canvas *canvas, int index, Rect area)
{
    const ListView *list = &menu->list;
    if (value_lines[index] == 0) {
        list_view_draw_row(list, canvas, index, area, menu->now_ms);
        return;
    }
    ListModel model = *list->model;
    ListView shown = *list;
    model.detail = NULL;
    shown.model = &model;
    list_view_draw_row(&shown, canvas, index, area, menu->now_ms);
    draw_value(list, canvas, index, area);
}

static void draw_rows(MenuScreen *menu, Canvas *canvas, Rect rows)
{
    ListView *list = &menu->list;
    int bottom = rows.y + rows.height;
    for (int index = list->top; index < row_count(menu); index++) {
        int height = height_at(list, index);
        if (rows.y + height > bottom) {
            break;
        }
        draw_row(menu, canvas, index, (Rect){rows.x, rows.y, rows.width, height});
        rows.y += height;
    }
}

static int header_step(const Theme *theme)
{
    return brand_mark_lead_step(
        brand_mark_lead_area(header_title_bounds(theme), theme->fonts.header));
}

static void fit_header(MenuScreen *menu)
{
    const Theme *theme = menu->config.theme;
    menu->screen.header_title_width =
        (uint16_t)(header_step(theme) + text_width(theme->fonts.header, FIRMWARE_NAME));
}

static void draw_header(Canvas *canvas, const Theme *theme)
{
    header_draw(canvas, theme, NULL);
    const Font *font = theme->fonts.header;
    Rect name = header_title_bounds(theme);
    Rect mark = brand_mark_lead_area(name, font);
    int step = header_step(theme);
    Color behind = theme->colors.header_background;
    brand_mark_draw(canvas, (BrandMark){mark, behind, UINT8_MAX, theme->colors.header_text});
    name.x += step;
    name.width -= step;
    label_draw(canvas, (TextStyle){font, theme->colors.header_text, false},
               (Label){name, FIRMWARE_NAME});
}

static Rect draw_notice(Canvas *canvas, const Theme *theme, Rect content)
{
    uint32_t names = notice_names != NULL ? *notice_names : 0;
    if (names == 0) {
        return content;
    }
    char notice[ABOUT_NOTICE_BYTES];
    StringBuilder text = string_builder_make(notice, sizeof notice);
    i18n_format_counts(&text, names == 1 ? STR_NAMES_NEED_FONTS_ONE : STR_NAMES_NEED_FONTS, names,
                       0);
    const Font *font = theme->fonts.small;
    int pad = theme->metrics.padding;
    Rect lines = {content.x + 2 * pad, 0, content.width - 3 * pad, 0};
    lines.height = label_wrap_count(font, notice, lines.width) * font_line_height(font);
    content.height -= lines.height + pad;
    lines.y = content.y + content.height + pad / 2;
    theme_background_draw(theme, canvas, THEME_ART_LIST,
                          (Rect){content.x, lines.y - pad / 2, content.width, lines.height + pad});
    canvas_fill_rect(canvas, (Rect){content.x + pad, lines.y + pad / 2, pad / 2, pad / 2},
                     theme->colors.accent_alt);
    label_draw_paragraph(canvas, (TextStyle){.font = font, .color = theme->colors.text_secondary},
                         (Label){lines, notice});
    return content;
}

static void draw_wrapped(MenuScreen *menu, Canvas *canvas, Rect content, int width)
{
    ListView *list = &menu->list;
    const Theme *theme = menu->config.theme;
    int last = last_top(list, row_count(menu), content.height);
    list->top = list->top > last ? last : list->top;
    while (list->top < list->selected &&
           rows_height(list, list->top, list->selected) > content.height) {
        list->top++;
    }
    theme_background_draw(theme, canvas, THEME_ART_LIST, content);
    Rect rows = content;
    if (width < content.width - 2 * theme->metrics.padding) {
        rows = list_view_row_area(list, content);
        list_view_draw_scrollbar(list, canvas, content, last);
    }
    draw_rows(menu, canvas, rows);
}

static void draw(void *context, Canvas *canvas)
{
    MenuScreen *menu = context;
    ListView *list = &menu->list;
    const Theme *theme = menu->config.theme;
    fit_header(menu);
    draw_header(canvas, theme);
    Rect content = draw_notice(canvas, theme, theme_content_area(theme));
    int width = text_width_of(menu, content);
    if (any_wraps(row_count(menu))) {
        draw_wrapped(menu, canvas, content, width);
        return;
    }
    list_view_fit_rows(list, list_view_rows_in(list, content.height));
    list_view_draw(list, canvas, content, menu->now_ms);
}

void about_layout_notice(const uint32_t *names)
{
    notice_names = names;
}

void about_layout_attach(MenuScreen *menu)
{
    menu->screen.draw = draw;
    menu->screen.brand_header = true;
    fit_header(menu);
}
