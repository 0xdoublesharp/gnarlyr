#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "core/deadline.h"
#include "gfx/canvas.h"
#include "ui/icons.h"
#include "ui/label.h"
#include "ui/theme.h"

enum {
    LIST_FAST_SCROLL_AFTER_MS = 400,
    LIST_SECTION_JUMP_AFTER_MS = 600,
    LIST_FAST_SCROLL_ROWS = 4,
    LIST_FASTEST_SCROLL_ROWS = 12,
    LIST_SECTION_SHOWN_MS = 600,
    LIST_REPEAT_DELAY_MS = 240,
    LIST_REPEAT_INTERVAL_MS = 80,
    LIST_SECTION_BEFORE_LETTERS = 0,
    LIST_SECTION_FIRST_LETTER = 1,
    LIST_SECTION_AFTER_LETTERS = 27
};

typedef struct ListSections {
    int first;
    int end;
} ListSections;

enum {
    LIST_VIEW_DETAIL_LINE_GAP = BOARD_COMPACT_DISPLAY ? 1 : 2,
    LIST_LINES_ONE = 0,
    LIST_LINES_VALUE_UNDER = 1,
    LIST_LINES_WRAPPED = 2,
    LIST_VIEW_MAX_WRAPPED_LINES = 3,
    LIST_VIEW_ICON_BOX = 20,
    LIST_VIEW_ICON_MIN_GAP = 4
};

typedef enum ListRowRole {
    LIST_ROW_PLAIN,
    LIST_ROW_NEEDS,
    LIST_ROW_SECTION,
    LIST_ROW_DANGER,
    LIST_ROW_DANGER_DIVIDED,
    LIST_ROW_ACTIVE
} ListRowRole;

typedef struct ListModel {
    const void *context;
    int (*count)(const void *context);
    const char *(*label)(const void *context, int index);
    const char *(*detail)(const void *context, int index);
    bool (*opens)(const void *context, int index);
    int (*section)(const void *context, int index);
    IconId (*icon)(const void *context, int index);
    ListSections (*sections)(const void *context, int index);
    ListRowRole (*role)(const void *context, int index);
    uint16_t detail_max_width;
    bool detail_below : 1;
    bool small_detail : 1;
    bool section_reverse : 1;
    bool wraps;
} ListModel;

typedef struct ListView {
    const ListModel *model;
    const Theme *theme;
    int visible_rows;
    int selected;
    int top;
    uint32_t selection_changed_ms;
    uint32_t scroll_started_ms;
    uint32_t section_shown_until_ms;
    uint8_t background;
    uint8_t lines;
    uint8_t section;
    bool compact_portrait;
} ListView;

void list_view_init(ListView *view, const ListModel *model, const Theme *theme, uint32_t now_ms);
void list_view_move(ListView *view, int delta, bool wrap, uint32_t now_ms);
#if BOARD_INPUT_HAS_WHEEL
extern bool list_view_at_edge;
#endif
static inline bool list_view_section_ended(ListView *view, uint32_t now_ms)
{
    if (view->section_shown_until_ms == 0 ||
        !deadline_reached(now_ms, view->section_shown_until_ms)) {
        return false;
    }
    view->section_shown_until_ms = 0;
    return true;
}
void list_view_start_scroll(ListView *view, int direction, bool wrap, uint32_t now_ms);
void list_view_keep_scrolling(ListView *view, int direction, uint32_t now_ms);
int list_section_of_key(const char *key);
const char *list_section_label(int section);
void list_view_fit_rows(ListView *view, int rows);
void list_view_restart_marquee(ListView *view, uint32_t now_ms);
void list_view_select(ListView *view, int index, uint32_t now_ms);
void list_view_draw(const ListView *view, Canvas *canvas, Rect area, uint32_t now_ms);

int list_view_row_height(const ListView *view);
static inline bool list_view_keeps_one_line(const Theme *theme)
{
    return BOARD_COMPACT_DISPLAY && theme->compact_lists && !theme_is_portrait(theme);
}

void list_view_measure(ListView *view, int width);
int list_view_chevron_width(const Theme *theme);

static inline bool list_view_row_selected(const ListView *view, int index)
{
#if BOARD_INPUT_HAS_WHEEL
    return index == view->selected && !view->theme->back_selected;
#else
    return index == view->selected;
#endif
}

void list_view_draw_row(const ListView *view, Canvas *canvas, int index, Rect area,
                        uint32_t now_ms);
void list_view_draw_text(const ListView *view, Canvas *canvas, TextStyle style, Label label,
                         bool selected, uint32_t now_ms);
Rect list_view_row_area(const ListView *view, Rect area);
void list_view_draw_scrollbar(const ListView *view, Canvas *canvas, Rect area, int hidden);
int list_view_rows_in(const ListView *view, int height);

static inline void list_view_fit(ListView *view)
{
    list_view_fit_rows(view, list_view_rows_in(view, theme_content_area(view->theme).height));
}
