#include "usb_screen_parts.h"

#include "ui/icons.h"
#include "usb_dac_looks.h"

enum {
    MENU_FOCUS_BAR = 2,
    MENU_DETAIL_SHARE = 3
};

static int smaller_of(int first, int second)
{
    return first < second ? first : second;
}

static int larger_of(int first, int second)
{
    return first > second ? first : second;
}

static __attribute__((noinline)) int
menu_rows_area(const Theme *theme, const UsbScreenLayout *layout, const ListView *view, Rect *rows)
{
    int top = layout->header.height;
    *rows = (Rect){0, top, theme->metrics.screen_width,
                   layout->detail.y - theme->metrics.padding - top};
    int count = view->model->count(view->model->context);
    if (count > view->visible_rows) {
        *rows = list_view_row_area(view, *rows);
    }
    return count;
}

Rect usb_screen_dac_menu_row_area(const Theme *theme, const UsbScreenLayout *layout,
                                  const ListView *view, int index)
{
    Rect rows;
    int count = menu_rows_area(theme, layout, view, &rows);
    int position = index - view->top;
    if (position < 0 || position >= view->visible_rows || index < 0 || index >= count) {
        return (Rect){0, 0, 0, 0};
    }
    int height = theme->metrics.row_height;
    return (Rect){rows.x, rows.y + position * height, rows.width, height};
}

static int menu_detail_width(const UsbPainter *painter, int width, int room, const char *name)
{
    int share = room / MENU_DETAIL_SHARE;
    if (width <= share) {
        return width;
    }
    int left = room - text_width(painter->theme->fonts.body, name);
    usb_screen_service(painter->scene);
    return smaller_of(width, larger_of(share, left));
}

static void draw_menu_row(const UsbPainter *painter, const ListView *view, int index, Rect row)
{
    const Theme *theme = painter->theme;
    const ThemeColors *colors = &theme->colors;
    const ListModel *model = view->model;
    bool selected = index == view->selected;
#if BOARD_INPUT_HAS_WHEEL
    selected = selected && !painter->scene->back_focused;
#endif
    if (selected) {
        canvas_fill_rect(painter->canvas, row, theme_selection_fill(theme));
        canvas_fill_rect(painter->canvas, (Rect){row.x, row.y, MENU_FOCUS_BAR, row.height},
                         colors->accent);
    }
    int padding = theme->metrics.padding;
    Rect text = {row.x + padding, row.y, row.width - 2 * padding, theme->metrics.row_height};
    if (model->icon != NULL) {
        int box_size = BOARD_COMPACT_DISPLAY && theme_is_portrait(theme) ? ICON_SMALL_GRID
                                                                         : LIST_VIEW_ICON_BOX;
        int size = smaller_of(box_size, smaller_of(text.width, text.height));
        int gap = larger_of(LIST_VIEW_ICON_MIN_GAP, padding - LIST_VIEW_ICON_MIN_GAP);
        Rect box = {text.x, text.y + (text.height - size) / 2, size, size};
        if (usb_screen_touches(painter, box)) {
            Color main = selected ? colors->selection_text : colors->text_secondary;
            usb_screen_service(painter->scene);
            icon_draw(painter->canvas, model->icon(model->context, index), box,
                      (IconInk){main, selected ? main : colors->accent});
            usb_screen_service(painter->scene);
        }
        int taken = smaller_of(text.width, size + gap);
        text.x += taken;
        text.width -= taken;
    }
    const char *name = model->label(model->context, index);
    const char *detail = model->detail != NULL ? model->detail(model->context, index) : NULL;
    if (detail != NULL) {
        usb_screen_service(painter->scene);
        TextStyle style = {theme_is_portrait(theme) ? theme->fonts.small : theme->fonts.body,
                           theme_selected_ink(theme, selected, colors->text_secondary), false};
        int width = menu_detail_width(painter, text_width(style.font, detail),
                                      text.width - theme->metrics.detail_gap, name);
        Rect box = {text.x + text.width - width, text.y, width, text.height};
        if (usb_screen_touches(painter, box)) {
            usb_screen_text(painter, box, style, detail);
        }
        text.width -= width + theme->metrics.detail_gap;
    }
    if (text.width > 0 && usb_screen_touches(painter, text)) {
        TextStyle style = {theme->fonts.body, selected ? colors->selection_text : colors->text,
                           false};
        usb_screen_text(painter, text, style, name);
    }
}

static void draw_menu(const UsbPainter *painter)
{
    const Theme *theme = painter->theme;
    const ListView *view = painter->scene->menu;
    Rect rows;
    int count = menu_rows_area(theme, &painter->layout, view, &rows);
    Rect area = {0, rows.y, theme->metrics.screen_width, rows.height};
    if (!usb_screen_touches(painter, area)) {
        return;
    }
    canvas_fill_rect(painter->canvas, area, theme->colors.background);
    usb_screen_service(painter->scene);
    if (count > view->visible_rows) {
        list_view_draw_scrollbar(view, painter->canvas, area, count - view->visible_rows);
    }
    int height = theme->metrics.row_height;
    int shown = smaller_of(view->visible_rows, (painter->layout.detail.y - rows.y) / height);
    for (int position = 0; position < shown && view->top + position < count; position++) {
        Rect row = {rows.x, rows.y + position * height, rows.width, height};
        if (usb_screen_touches(painter, row)) {
            draw_menu_row(painter, view, view->top + position, row);
        }
    }
}

void usb_screen_draw_dac(const UsbPainter *painter)
{
    usb_screen_draw_frame(painter, charge_screen_usb_title(painter->status.view));
    usb_screen_service(painter->scene);
    if (painter->scene->menu != NULL) {
        draw_menu(painter);
    } else if (painter->details) {
        usb_screen_draw_stats(painter);
    } else {
        usb_dac_look_draw(painter);
    }
}
