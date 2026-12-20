#include "about_layout.h"

#include <stdbool.h>
#include <stddef.h>

#include "core/i18n.h"
#include "core/string_builder.h"
#include "gfx/font.h"
#include "gfx/text.h"
#include "ui/brand_mark.h"
#include "ui/header.h"
#include "ui/label.h"
#include "ui/list_view.h"
#include "ui/theme.h"

enum {
    ABOUT_NOTICE_BYTES = 128
};

static const uint32_t *notice_names;

static bool row_wraps(const ListView *list, int index, int width)
{
    const ListModel *model = list->model;
    const Theme *theme = list->theme;
    const char *detail = model->detail(model->context, index);
    if (detail == NULL) {
        return false;
    }
    if (model->opens(model->context, index)) {
        width -= list_view_chevron_width(theme) + theme->metrics.detail_gap;
    }
    return text_width(theme->fonts.title, model->label(model->context, index)) +
               theme->metrics.detail_gap + text_width(theme->fonts.small, detail) >
           width;
}

static int height_at(const ListView *list, int index, int width)
{
    int under = font_line_height(list->theme->fonts.small) + LIST_VIEW_DETAIL_LINE_GAP;
    return list_view_row_height(list) + (row_wraps(list, index, width) ? under : 0);
}

static int rows_height(const ListView *list, int first, int last, int width)
{
    int height = 0;
    for (int index = first; index <= last; index++) {
        height += height_at(list, index, width);
    }
    return height;
}

static int bar_width(const Theme *theme)
{
    return theme->metrics.scrollbar_width + theme->metrics.scrollbar_inset;
}

static int text_width_of(const MenuScreen *menu, Rect content)
{
    const ListView *list = &menu->list;
    int count = menu->config.item_count;
    int wide = content.width - 2 * list->theme->metrics.padding;
    bool scrolls = rows_height(list, 0, count - 1, wide) > content.height;
    return scrolls ? wide - bar_width(list->theme) : wide;
}

static bool any_wraps(const ListView *list, int count, int width)
{
    for (int index = 0; index < count; index++) {
        if (row_wraps(list, index, width)) {
            return true;
        }
    }
    return false;
}

static int last_top(const ListView *list, int count, int width, int room)
{
    int top = count - 1;
    while (top > 0 && rows_height(list, top - 1, count - 1, width) <= room) {
        top--;
    }
    return top;
}

static void draw_rows(MenuScreen *menu, Canvas *canvas, Rect rows, int width)
{
    ListView *list = &menu->list;
    int bottom = rows.y + rows.height;
    for (int index = list->top; index < menu->config.item_count; index++) {
        int height = height_at(list, index, width);
        if (rows.y + height > bottom) {
            break;
        }
        list_view_draw_row(list, canvas, index, (Rect){rows.x, rows.y, rows.width, height},
                           menu->now_ms);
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
    brand_mark_draw(canvas, (BrandMark){mark, behind, UINT8_MAX, brand_mark_needs_tile(behind)});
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
    int last = last_top(list, menu->config.item_count, width, content.height);
    list->top = list->top > last ? last : list->top;
    while (list->top < list->selected &&
           rows_height(list, list->top, list->selected, width) > content.height) {
        list->top++;
    }
    theme_background_draw(theme, canvas, THEME_ART_LIST, content);
    Rect rows = content;
    if (width < content.width - 2 * theme->metrics.padding) {
        rows = list_view_row_area(list, content);
        list_view_draw_scrollbar(list, canvas, content, last);
    }
    draw_rows(menu, canvas, rows, width);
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
    if (theme_is_portrait(theme) && any_wraps(list, menu->config.item_count, width)) {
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
    menu->model.wraps = false;
    menu->screen.draw = draw;
    menu->screen.brand_header = true;
    fit_header(menu);
}
