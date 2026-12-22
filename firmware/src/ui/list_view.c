#include "ui/list_view.h"

#include <stddef.h>

#include "core/deadline.h"
#include "core/i18n.h"
#include "core/seam.h"
#include "gfx/text.h"
#include "ui/label.h"

enum {
    MIN_THUMB_HEIGHT = 6,
    NARROW_DETAIL_SHARE = 40,
    PERCENT = 100,
    ICON_BOX = LIST_VIEW_ICON_BOX,
    ICON_MIN_GAP = LIST_VIEW_ICON_MIN_GAP,
    DETAIL_LINE_GAP = LIST_VIEW_DETAIL_LINE_GAP,
    FOCUS_BAR = 2,
    CHEVRON_WIDTH = 8,
    CHEVRON_LARGE_WIDTH = 10,
    WIDE_PORTRAIT = 240,
    LARGE_TEXT = 2
};
static const char SECTION_LABELS[][2] = {"#", "A", "B", "C", "D", "E", "F", "G", "H", "I",
                                         "J", "K", "L", "M", "N", "O", "P", "Q", "R", "S",
                                         "T", "U", "V", "W", "X", "Y", "Z", "#"};

typedef struct Row {
    int index;
    Rect area;
    Rect text;
    bool selected;
    ListRowRole role;
} Row;

static int item_count(const ListView *view)
{
    return view->model->count(view->model->context);
}

static int min_of(int first, int second)
{
    return first < second ? first : second;
}

static int max_of(int first, int second)
{
    return first > second ? first : second;
}

static int row_padding(const ListView *view)
{
    const Theme *theme = view->theme;
    bool compact = (view->background == THEME_ART_HOME || view->compact_portrait) &&
                   view->model->icon != NULL && theme->metrics.text_size == LARGE_TEXT &&
                   theme_is_portrait(theme);
    int padding = theme->metrics.padding;
    return compact ? padding / 2 : padding;
}

static bool details_below(const ListView *view)
{
    return (BOARD_DISPLAY_HEIGHT < WIDE_PORTRAIT || !view->model->wraps) &&
           view->model->detail_below && theme_is_portrait(view->theme);
}

static bool one_line_page(const ListView *view)
{
    return BOARD_DISPLAY_HEIGHT >= WIDE_PORTRAIT && view->model->detail_below &&
           theme_is_portrait(view->theme);
}

static ListRowRole role_of(const ListView *view, int index)
{
    return view->model->role != NULL ? view->model->role(view->model->context, index)
                                     : LIST_ROW_PLAIN;
}

int list_view_row_height(const ListView *view)
{
    const Theme *theme = view->theme;
    if (view->lines == LIST_LINES_WRAPPED) {
        return 2 * (font_line_height(theme->fonts.title) + DETAIL_LINE_GAP);
    }
    return theme->metrics.row_height + (details_below(view) || view->lines != LIST_LINES_ONE
                                            ? font_line_height(theme->fonts.small) + DETAIL_LINE_GAP
                                            : 0);
}

static int icon_gap(int padding)
{
    return max_of(ICON_MIN_GAP, padding - ICON_MIN_GAP);
}

static int icon_room(const ListView *view, int padding)
{
    return view->model->icon != NULL ? ICON_BOX + icon_gap(padding) : 0;
}

static int danger_inset(const Theme *theme, ListRowRole role)
{
    return BOARD_DISPLAY_HEIGHT == 170 && theme_is_portrait(theme) &&
                   theme->metrics.text_size == LARGE_TEXT && role == LIST_ROW_DANGER_DIVIDED
               ? 3 * theme->metrics.padding
               : 0;
}

static int lines_needed(const ListView *view, int index, int room)
{
    const ListModel *model = view->model;
    const Theme *theme = view->theme;
    const char *label = model->label(model->context, index);
    int width = label != NULL ? text_width(theme->fonts.title, label) : 0;
    if (model->opens != NULL && model->opens(model->context, index)) {
        width += list_view_chevron_width(theme) + theme->metrics.detail_gap;
    }
    const char *detail = model->detail != NULL ? model->detail(model->context, index) : NULL;
    if (detail != NULL) {
        bool small = BOARD_DISPLAY_HEIGHT >= WIDE_PORTRAIT && theme_is_portrait(theme);
        width += theme->metrics.detail_gap +
                 text_width(small ? theme->fonts.small : theme->fonts.body, detail);
    }
    if (width <= room) {
        return LIST_LINES_ONE;
    }
    if (detail != NULL) {
        return LIST_LINES_VALUE_UNDER;
    }
    return LIST_LINES_WRAPPED;
}

void list_view_measure(ListView *view, int width)
{
    const ThemeMetrics *metrics = &view->theme->metrics;
    int count = view->model->wraps && !one_line_page(view) ? item_count(view) : 0;
    int padding = row_padding(view);
    int room = width - 2 * padding - icon_room(view, padding);
    if (count > view->visible_rows) {
        room -= metrics->scrollbar_width + metrics->scrollbar_inset;
    }
    view->lines = LIST_LINES_ONE;
    for (int index = 0; !details_below(view) && index < count; index++) {
        if (role_of(view, index) != LIST_ROW_SECTION) {
            int lines =
                lines_needed(view, index, room - danger_inset(view->theme, role_of(view, index)));
            if (lines != LIST_LINES_WRAPPED || !list_view_keeps_one_line(view->theme)) {
                view->lines = (uint8_t)max_of(view->lines, lines);
            }
        }
    }
}

int list_view_rows_in(const ListView *view, int height)
{
    return min_of(THEME_MAX_ROWS, max_of(0, height) / list_view_row_height(view));
}

static void keep_selection_visible(ListView *view)
{
    int first = view->selected;
    if (first > 0 && role_of(view, first - 1) == LIST_ROW_SECTION) {
        first--;
    }
    if (first < view->top) {
        view->top = first;
    } else if (view->selected >= view->top + view->visible_rows) {
        view->top = view->selected - view->visible_rows + 1;
    }
}

static int wrapped_target(int target, int count, bool wrap)
{
    if (target < 0) {
        return wrap ? count - 1 : 0;
    }
    if (target >= count) {
        return wrap ? 0 : count - 1;
    }
    return target;
}

static int focusable(const ListView *view, int target, int direction, bool wrap)
{
    int count = item_count(view);
    for (int step = 0; step < 2 * count && role_of(view, target) == LIST_ROW_SECTION; step++) {
        int next = wrapped_target(target + direction, count, wrap);
        direction = next == target ? -direction : direction;
        target = next;
    }
    return target;
}

void list_view_init(ListView *view, const ListModel *model, const Theme *theme, uint32_t now_ms)
{
    *view = (ListView){
        .model = model,
        .theme = theme,
        .visible_rows = 0,
        .selection_changed_ms = now_ms,
    };
    view->visible_rows = list_view_rows_in(view, theme_content_area(theme).height);
    view->selected = focusable(view, 0, 1, false);
}

#if BOARD_INPUT_HAS_WHEEL
bool list_view_at_edge;
#endif

void list_view_move(ListView *view, int delta, bool wrap, uint32_t now_ms)
{
    int count = item_count(view);
#if BOARD_INPUT_HAS_WHEEL
    list_view_at_edge = true;
#endif
    if (count == 0) {
        return;
    }
    int target = focusable(view, wrapped_target(view->selected + delta, count, wrap),
                           delta < 0 ? -1 : 1, wrap);
    if (target == view->selected) {
        return;
    }
#if BOARD_INPUT_HAS_WHEEL
    list_view_at_edge = false;
#endif
    view->selected = target;
    view->selection_changed_ms = now_ms;
    view->section_shown_until_ms = 0;
    keep_selection_visible(view);
}

CORE_SEAM void list_view_start_scroll(ListView *view, int direction, bool wrap, uint32_t now_ms)
{
    view->scroll_started_ms = now_ms;
    list_view_move(view, direction, wrap, now_ms);
}

static int section_at(const ListView *view, int index)
{
    int section = view->model->section(view->model->context, index);
    return view->model->section_reverse ? LIST_SECTION_AFTER_LETTERS - section : section;
}

static int first_of_section_at_least(const ListView *view, int section, int low, int high)
{
    while (low < high) {
        int middle = low + (high - low) / 2;
        if (section_at(view, middle) >= section) {
            high = middle;
        } else {
            low = middle + 1;
        }
    }
    return low;
}

static int section_jump_target(const ListView *view, int direction, ListSections sections)
{
    int count = sections.end;
    int current = view->selected;
    int section = section_at(view, current);
    if (direction > 0) {
        return first_of_section_at_least(view, section + 1, current + 1, count);
    }
    int start = first_of_section_at_least(view, section, sections.first, current);
    if (current == sections.first) {
        return max_of(0, current - 1);
    }
    if (start < current) {
        return start;
    }
    return first_of_section_at_least(view, section_at(view, current - 1), sections.first,
                                     current - 1);
}

CORE_SEAM void list_view_keep_scrolling(ListView *view, int direction, uint32_t now_ms)
{
    uint32_t held_ms = now_ms - view->scroll_started_ms;
    if (held_ms < LIST_FAST_SCROLL_AFTER_MS || item_count(view) <= view->visible_rows) {
        list_view_move(view, direction, false, now_ms);
        return;
    }
    ListSections sections = view->model->sections != NULL
                                ? view->model->sections(view->model->context, view->selected)
                                : (ListSections){0, item_count(view)};
    bool sectioned = view->model->section != NULL && view->selected >= sections.first &&
                     view->selected < sections.end;
    int step =
        held_ms < LIST_SECTION_JUMP_AFTER_MS ? LIST_FAST_SCROLL_ROWS : LIST_FASTEST_SCROLL_ROWS;
    if (sectioned) {
        view->section_shown_until_ms = now_ms + LIST_SECTION_SHOWN_MS;
        int boundary = section_jump_target(view, direction, sections);
        int target = view->selected + direction * step;
        if (held_ms >= LIST_SECTION_JUMP_AFTER_MS ||
            (direction > 0 ? target > boundary : target < boundary)) {
            target = boundary;
        }
        list_view_select(view, target, now_ms);
        view->section = (uint8_t)view->model->section(view->model->context, view->selected);
    } else {
        view->section_shown_until_ms = 0;
        list_view_move(view, direction * step, false, now_ms);
    }
}

int list_section_of_key(const char *key)
{
    unsigned char first = (unsigned char)key[0];
    if (first < 'a') {
        return LIST_SECTION_BEFORE_LETTERS;
    }
    if (first > 'z') {
        return LIST_SECTION_AFTER_LETTERS;
    }
    return LIST_SECTION_FIRST_LETTER + (first - 'a');
}

const char *list_section_label(int section)
{
    if (section < LIST_SECTION_BEFORE_LETTERS || section > LIST_SECTION_AFTER_LETTERS) {
        return SECTION_LABELS[LIST_SECTION_BEFORE_LETTERS];
    }
    return SECTION_LABELS[section];
}

void list_view_select(ListView *view, int index, uint32_t now_ms)
{
    int count = item_count(view);
    if (count == 0) {
        return;
    }
    int target = index < 0 ? 0 : index >= count ? count - 1 : index;
    view->selected = focusable(view, target, 1, false);
    view->selection_changed_ms = now_ms;
    keep_selection_visible(view);
}

void list_view_fit_rows(ListView *view, int rows)
{
    int count = item_count(view);
    view->visible_rows = rows;
    if (view->top > count - view->visible_rows) {
        view->top = max_of(0, count - view->visible_rows);
    }
    keep_selection_visible(view);
}

void list_view_restart_marquee(ListView *view, uint32_t now_ms)
{
    view->selection_changed_ms = now_ms;
}

static bool row_danger(ListRowRole role)
{
    return role == LIST_ROW_DANGER || role == LIST_ROW_DANGER_DIVIDED;
}

static TextStyle row_style(const ListView *view, bool selected, Color normal)
{
    Color color = selected ? view->theme->colors.selection_text : normal;
    return (TextStyle){.font = selected ? view->theme->fonts.title : view->theme->fonts.body,
                       .color = color};
}

int list_view_chevron_width(const Theme *theme)
{
    return theme->metrics.text_size == LARGE_TEXT ? CHEVRON_LARGE_WIDTH : CHEVRON_WIDTH;
}

static void draw_icon(const ListView *view, Canvas *canvas, Row *row)
{
    const ListModel *model = view->model;
    if (model->icon == NULL) {
        return;
    }
    bool rtl = i18n_is_rtl();
    int size = min_of(ICON_BOX, min_of(row->text.width, row->text.height));
    int gap = icon_gap(row_padding(view));
    Rect box = {rtl ? row->text.x + row->text.width - size : row->text.x,
                row->text.y + (row->text.height - size) / 2, size, size};
    Color main =
        row->selected ? view->theme->colors.selection_text : view->theme->colors.text_secondary;
    Color accent = row->selected ? main : view->theme->colors.accent;
    if (row_danger(row->role)) {
        main = view->theme->colors.danger;
        accent = main;
    }
    Canvas clipped = canvas_clipped(canvas, row->area);
    IconId icon = model->icon(model->context, row->index);
    if (view->background != THEME_ART_HOME ||
        !theme_art_draw(view->theme, &clipped, THEME_ART_ICON + (int)icon, box)) {
        icon_draw(&clipped, icon, box, (IconInk){main, accent});
    }
    int taken = min_of(max_of(0, row->text.width), max_of(0, size + gap));
    if (!rtl) {
        row->text.x += taken;
    }
    row->text.width -= taken;
}

__attribute__((noinline)) static void draw_chevron(const ListView *view, Canvas *canvas, Row *row)
{
    const ListModel *model = view->model;
    if ((BOARD_OPEN_REEL && view->background == THEME_ART_HOME) || model->opens == NULL ||
        !model->opens(model->context, row->index)) {
        return;
    }
    bool rtl = i18n_is_rtl();
    int width = list_view_chevron_width(view->theme);
    Rect box = {rtl ? row->text.x : row->text.x + row->text.width - width, row->text.y, width,
                row->text.height};
    Color color = row->selected && view->theme->draw_art == NULL ? view->theme->colors.accent
                                                                 : view->theme->colors.chevron;
    icon_draw(canvas, ICON_CHEVRON, box, (IconInk){color, color});
    int taken = width + view->theme->metrics.detail_gap;
    if (rtl) {
        row->text.x += taken;
    }
    row->text.width -= taken;
    if (model->icon != NULL) {
        row->text.width = max_of(0, row->text.width);
    }
}

static void draw_detail(const ListView *view, Canvas *canvas, Row *row)
{
    const ListModel *model = view->model;
    const char *detail = model->detail != NULL ? model->detail(model->context, row->index) : NULL;
    if (detail == NULL) {
        return;
    }
    bool rtl = i18n_is_rtl();
    TextStyle style = {.font = view->theme->fonts.body,
                       .color = row->selected ? view->theme->colors.selection_text
                                              : view->theme->colors.text_secondary};
    if (row->role == LIST_ROW_NEEDS) {
        style =
            (TextStyle){.font = view->theme->fonts.small, .color = view->theme->colors.accent_alt};
    } else if (row->role == LIST_ROW_ACTIVE) {
        style.color = view->theme->colors.accent;
    }
    bool narrow = theme_is_portrait(view->theme);
    if (narrow || (BOARD_COMPACT_DISPLAY && model->detail_below &&
                   view->theme->metrics.text_size == LARGE_TEXT)) {
        style.font = view->theme->fonts.small;
    }
    int width = text_width(style.font, detail);
    if (model->detail_max_width > 0 && width > model->detail_max_width) {
        width = model->detail_max_width;
    }
    if (narrow) {
        int label_width =
            text_width(view->theme->fonts.title, model->label(model->context, row->index));
        int room = row->text.width - label_width - view->theme->metrics.detail_gap;
        int smallest = row->text.width * NARROW_DETAIL_SHARE / PERCENT;
        width = min_of(width, max_of(room, smallest));
    }
    if (model->icon != NULL) {
        width = min_of(width, max_of(0, row->text.width - view->theme->metrics.detail_gap));
    }
    Rect area = {rtl ? row->text.x : row->text.x + row->text.width - width, row->text.y, width,
                 row->text.height};
    label_draw(canvas, style, (Label){.area = area, .text = detail});
    int taken = width + view->theme->metrics.detail_gap;
    if (rtl) {
        row->text.x += taken;
    }
    row->text.width -= taken;
}

static void draw_row_text(const ListView *view, Canvas *canvas, TextStyle style, Rect area,
                          const char *text, bool selected, uint32_t now_ms)
{
    Label label = {.area = area, .text = text};
    if (!selected) {
        label_draw(canvas, style, label);
        return;
    }
    label_draw_marquee(canvas, style, label, &view->theme->marquee,
                       now_ms - view->selection_changed_ms, theme_selection_fill(view->theme),
                       MARQUEE_DRAW_FADES);
}

static void draw_detail_below(const ListView *view, Canvas *canvas, const Row *base,
                              uint32_t now_ms)
{
    const ListModel *model = view->model;
    const Theme *theme = view->theme;
    Row row = *base;
    TextStyle style = {.font = theme->fonts.small, .color = theme->colors.text_secondary};
    if (row.role == LIST_ROW_ACTIVE) {
        style.color = theme->colors.accent;
    }
    row.text.y = row.area.y + theme->metrics.row_height + DETAIL_LINE_GAP;
    row.text.height = font_line_height(style.font);
    draw_chevron(view, canvas, &row);
    const char *detail = model->detail != NULL ? model->detail(model->context, row.index) : NULL;
    if (detail != NULL) {
        draw_row_text(view, canvas, style, row.text, detail, row.selected, now_ms);
    }
}

static TextStyle label_style(const ListView *view, const Row *row)
{
    const ThemeColors *colors = &view->theme->colors;
    TextStyle style = row_style(view, row->selected, colors->text);
    if (row->role == LIST_ROW_NEEDS) {
        style.color = row->selected ? colors->text_secondary : colors->text_tertiary;
    }
    if (row_danger(row->role)) {
        style.color = colors->danger;
    }
    return style;
}

static void draw_wrapped_label(const ListView *view, Canvas *canvas, const Row *row)
{
    TextStyle style = label_style(view, row);
    int line = font_line_height(style.font);
    const char *text = view->model->label(view->model->context, row->index);
    int lines =
        min_of(row->area.height / line, label_wrap_count(style.font, text, row->text.width));
    lines = max_of(2, lines);
    Rect area = {row->text.x, row->area.y + (row->area.height - lines * line) / 2, row->text.width,
                 lines * line};
    label_draw_paragraph(canvas, style, (Label){area, text});
}

static void draw_label(const ListView *view, Canvas *canvas, const Row *row, uint32_t now_ms)
{
    if (row->text.width <= 0) {
        return;
    }
    const char *text = view->model->label(view->model->context, row->index);
    draw_row_text(view, canvas, label_style(view, row), row->text, text, row->selected, now_ms);
}

static void draw_section_label(const ListView *view, Canvas *canvas, const Row *row)
{
    const Theme *theme = view->theme;
    TextStyle style = {.font = theme->fonts.small, .color = theme->colors.accent};
    int height = font_line_height(style.font);
    Rect area = {row->text.x, row->area.y + row->area.height - height - DETAIL_LINE_GAP,
                 row->text.width, height};
    label_draw(canvas, style, (Label){area, view->model->label(view->model->context, row->index)});
}

static void draw_row(const ListView *view, Canvas *canvas, Row *row, uint32_t now_ms)
{
    if (row->role == LIST_ROW_SECTION) {
        draw_section_label(view, canvas, row);
        return;
    }
    const ThemeColors *colors = &view->theme->colors;
    if (row->selected) {
        canvas_fill_rect(canvas, row->area, theme_selection_fill(view->theme));
    }
    if (row->selected && !view->theme->solid_selection) {
        int bar_x = i18n_is_rtl() ? row->area.x + row->area.width - FOCUS_BAR : row->area.x;
        canvas_fill_rect(canvas, (Rect){bar_x, row->area.y, FOCUS_BAR, row->area.height},
                         row_danger(row->role) ? colors->danger : colors->accent);
    }
    if (row->role == LIST_ROW_DANGER_DIVIDED) {
        canvas_fill_rect(canvas, (Rect){row->area.x, row->area.y, row->area.width, 1},
                         colors->divider);
    }
    int lines =
        view->lines == LIST_LINES_ONE
            ? LIST_LINES_ONE
            : lines_needed(view, row->index, row->text.width - icon_room(view, row_padding(view)));
    if (lines == LIST_LINES_WRAPPED && view->lines != LIST_LINES_WRAPPED) {
        lines = LIST_LINES_ONE;
    }
    if (view->lines != LIST_LINES_ONE && lines == LIST_LINES_ONE) {
        row->text.y = row->area.y + (row->area.height - row->text.height) / 2;
    }
    draw_icon(view, canvas, row);
    if (lines == LIST_LINES_WRAPPED) {
        draw_chevron(view, canvas, row);
        draw_wrapped_label(view, canvas, row);
    } else if (lines == LIST_LINES_VALUE_UNDER || details_below(view) ||
               row->area.height > list_view_row_height(view)) {
        draw_detail_below(view, canvas, row, now_ms);
        draw_label(view, canvas, row, now_ms);
    } else {
        draw_chevron(view, canvas, row);
        draw_detail(view, canvas, row);
        draw_label(view, canvas, row, now_ms);
    }
}

void list_view_draw_scrollbar(const ListView *view, Canvas *canvas, Rect area, int hidden)
{
    const Theme *theme = view->theme;
    int count = item_count(view);
    int inset = theme->metrics.scrollbar_inset;
    int track_x = i18n_is_rtl() ? area.x + inset
                                : area.x + area.width - inset - theme->metrics.scrollbar_width;
    Rect track = {track_x, area.y + inset, theme->metrics.scrollbar_width, area.height - 2 * inset};
    canvas_fill_rect(canvas, track,
                     color_between(theme->colors.background, theme->colors.scrollbar_thumb, 1, 3));
    int thumb_height = max_of(MIN_THUMB_HEIGHT, track.height * (count - hidden) / count);
    int thumb_top =
        track.y + (track.height - thumb_height) * min_of(view->top, hidden) / max_of(1, hidden);
    canvas_fill_rect(canvas, (Rect){track.x, thumb_top, track.width, thumb_height},
                     color_between(theme->colors.scrollbar_thumb, theme->colors.text, 1, 3));
}

static Row row_at(const ListView *view, int index, Rect area)
{
    const ThemeMetrics *metrics = &view->theme->metrics;
    int padding = row_padding(view);
    ListRowRole role = role_of(view, index);
    int inset = danger_inset(view->theme, role);
    int width = area.width - 2 * padding - inset;
    Rect text = {area.x + padding + (i18n_is_rtl() ? inset : 0), area.y, width,
                 metrics->row_height};
    return (Row){.index = index,
                 .area = area,
                 .text = text,
                 .selected = list_view_row_selected(view, index),
                 .role = role};
}

static void ink_selection(ListView *view, Theme *inked)
{
    *inked = *view->theme;
    ThemeColors *colors = &inked->colors;
    colors->text_secondary = colors->selection_text;
    colors->accent = colors->selection_shine;
    colors->accent_alt = colors->selection_shine;
    colors->danger = colors->selection_shine;
    view->theme = inked;
}

void list_view_draw_row(const ListView *view, Canvas *canvas, int index, Rect area, uint32_t now_ms)
{
    Row row = row_at(view, index, area);
    ListView shown = *view;
    Theme inked;
    if (row.selected && view->theme->solid_selection) {
        ink_selection(&shown, &inked);
    }
    draw_row(&shown, canvas, &row, now_ms);
}

static void draw_section(const ListView *view, Canvas *canvas, Rect area, uint32_t now_ms)
{
    if (view->model->section == NULL || item_count(view) <= view->visible_rows ||
        view->section_shown_until_ms == 0 ||
        deadline_reached(now_ms, view->section_shown_until_ms)) {
        return;
    }
    const Theme *theme = view->theme;
    int side = area.height * 2 / 3 < area.width ? area.height * 2 / 3 : area.width;
    Rect box = {area.x + (area.width - side) / 2, area.y + (area.height - side) / 2, side, side};
    Rect inner = {box.x + 1, box.y + 1, side - 2, side - 2};
    canvas_fill_rect(canvas, box, theme->colors.divider);
    canvas_fill_rect(canvas, inner, theme->colors.header_background);
    TextStyle style = {.font = theme->fonts.title, .color = theme->colors.header_text};
    int scale = max_of(1, side / (font_line_height(style.font) + 4));
    const char *label = list_section_label(view->section);
    text_draw_glyph_scaled(canvas, style, inner, (uint32_t)(unsigned char)label[0], scale);
}

CORE_SEAM Rect list_view_row_area(const ListView *view, Rect area)
{
    const ThemeMetrics *metrics = &view->theme->metrics;
    bool compact =
        BOARD_COMPACT_DISPLAY && view->compact_portrait && row_padding(view) < metrics->padding;
    int bar = metrics->scrollbar_width + (compact ? 0 : metrics->scrollbar_inset);
    if (i18n_is_rtl()) {
        area.x += bar;
    }
    area.width -= bar;
    return area;
}

CORE_SEAM void list_view_draw(const ListView *view, Canvas *canvas, Rect area, uint32_t now_ms)
{
    theme_background_draw(view->theme, canvas,
                          view->background == 0 ? THEME_ART_LIST : view->background, area);
    Rect rows = area;
    if (item_count(view) > view->visible_rows) {
        rows = list_view_row_area(view, area);
        list_view_draw_scrollbar(view, canvas, area, item_count(view) - view->visible_rows);
    }
    int height = list_view_row_height(view);
    for (int position = 0; position < view->visible_rows; position++) {
        int index = view->top + position;
        Rect row = {rows.x, rows.y + position * height, rows.width, height};
        if (index >= item_count(view)) {
            break;
        }
        if (!rect_is_empty(rect_intersection(row, canvas->clip))) {
            list_view_draw_row(view, canvas, index, row, now_ms);
        }
    }
    draw_section(view, canvas, area, now_ms);
}
