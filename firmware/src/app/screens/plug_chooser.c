#include "plug_chooser.h"

#include "core/deadline.h"
#include "core/i18n.h"
#include "core/string_builder.h"
#include "hal/display.h"
#include "ui/footer_hints.h"
#include "ui/header.h"
#include "ui/label.h"
#include "ui/list_navigation.h"
#include "ui/status_bar.h"

enum {
    MILLISECONDS_PER_SECOND = 1000,
    WIDE_LINE_ROWS = 2,
    TALL_LINE_ROWS = 3,
    BESIDE_LINE_ROWS = 6,
    TITLE_ROWS = 2,
    ART_HALF_ROWS = 3,
    COLUMN_SHARE = 4,
    COMPACT_COLUMN_PERCENT = 28,
    BESIDE_FIGURE_PERCENT = 30,
    FULL_PERCENT = 100,
    CUE_TEXT_CAPACITY = 24,
    TURNED_WIDE = 13,
    TURNED_TALL = 8,
    STROKE_SHARE = 4,
    BALANCE_STEP = 4
};

static const char CHECK_MARK[] = "\xE2\x9C\x93";
static const char FOLD_SEPARATOR[] = " \xC2\xB7 ";
static const FooterHint ALWAYS_HINT[] = {{FOOTER_KEY_HOLD_PLAY, STR_HINT_ALWAYS}};
static const FooterHints ALWAYS_FOOTER = {.items = ALWAYS_HINT,
                                          .count = 1,
                                          .align = BOARD_COMPACT_DISPLAY ? FOOTER_ALIGN_CENTER
                                                                         : FOOTER_ALIGN_END};

typedef struct RowRoom {
    int all;
    int scrolled;
} RowRoom;

PlugMode plug_chooser_mode(const PlugChooser *chooser, int row)
{
    return (PlugMode)chooser->choices.modes[row];
}

static PlugMode selected_mode(const PlugChooser *chooser)
{
    return plug_chooser_mode(chooser, chooser->list.selected);
}

static bool asks_again(const PlugChooser *chooser, PlugMode mode)
{
    return mode == PLUG_MODE_ASK && chooser->config.state.place != PLUG_PLACE_SETTINGS;
}

const char *plug_chooser_row_line(const PlugChooser *chooser, int row, PlugLine *line)
{
    PlugMode mode = plug_chooser_mode(chooser, row);
    if (!asks_again(chooser, mode)) {
        return i18n_text(plug_mode_line(mode, chooser->config.state.battery));
    }
    if (BOARD_COMPACT_DISPLAY) {
        return i18n_text(STR_PLUG_ASK_LINE);
    }
    StringBuilder text = string_builder_make(line->text, sizeof line->text);
    i18n_format_text(&text, STR_PLUG_ASK_AGAIN_LINE,
                     i18n_text(plug_mode_name(chooser->config.state.saved)));
    return line->text;
}

const char *plug_chooser_line(const PlugChooser *chooser, PlugLine *line)
{
    const char *text = plug_chooser_row_line(chooser, chooser->list.selected, line);
    if (!BOARD_COMPACT_DISPLAY || !chooser->folded || !plug_chooser_hold_saves(chooser)) {
        return text;
    }
    StringBuilder builder = string_builder_make(line->text, sizeof line->text);
    string_builder_append(&builder, text);
    string_builder_append(&builder, FOLD_SEPARATOR);
    string_builder_append(&builder, footer_hints_key_name(FOOTER_KEY_HOLD_PLAY));
    string_builder_append_char(&builder, ' ');
    string_builder_append(&builder, i18n_text(STR_HINT_ALWAYS));
    return line->text;
}

static bool countdown_titled(const PlugChooser *chooser)
{
    return BOARD_COMPACT_DISPLAY && HAL_DISPLAY_SHORT_SIDE < 200 && chooser->screen.status_in_body;
}

const char *plug_chooser_note(const PlugChooser *chooser, PlugLine *note)
{
    if (BOARD_COMPACT_DISPLAY && chooser->screen.status_in_body && !countdown_titled(chooser)) {
        return chooser->countdown;
    }
    if (chooser->paused && chooser->screen.header_status == NULL) {
        return i18n_text(STR_PLUG_PAUSED);
    }
    PlugMode saved = chooser->config.state.saved;
    if (chooser->config.state.place == PLUG_PLACE_SETTINGS || saved == PLUG_MODE_ASK) {
        return NULL;
    }
    StringBuilder text = string_builder_make(note->text, sizeof note->text);
    i18n_format_text(&text, STR_PLUG_ALWAYS, i18n_text(plug_mode_name(saved)));
    return note->text;
}

bool plug_chooser_has_footer(const PlugChooser *chooser)
{
    return chooser->config.state.place != PLUG_PLACE_SETTINGS;
}

bool plug_chooser_hold_saves(const PlugChooser *chooser)
{
    PlugMode mode = selected_mode(chooser);
    return plug_chooser_has_footer(chooser) && mode != PLUG_MODE_ASK && mode != PLUG_MODE_FULL_ONCE;
}

static int row_count(const void *context)
{
    const PlugChooser *chooser = context;
    return chooser->choices.count;
}

static const char *row_label(const void *context, int index)
{
    PlugMode mode = plug_chooser_mode(context, index);
    return i18n_text(asks_again(context, mode) ? STR_PLUG_ASK_AGAIN : plug_mode_name(mode));
}

static IconId row_icon(const void *context, int index)
{
    return plug_mode_icon(plug_chooser_mode(context, index));
}

int plug_chooser_shown_rows(const PlugChooser *chooser)
{
    int room = chooser->list_area.height;
    int row = chooser->list.top;
    if (row < 0) {
        return 0;
    }
    while (row < chooser->choices.count &&
           (row == chooser->list.top || chooser->heights[row] <= room)) {
        room -= chooser->heights[row];
        row++;
    }
    return row - chooser->list.top;
}

static void keep_focus_shown(PlugChooser *chooser)
{
    ListView *list = &chooser->list;
    if (list->selected < list->top) {
        list->top = list->selected;
    }
    while (list->top < list->selected &&
           list->top + plug_chooser_shown_rows(chooser) <= list->selected) {
        list->top++;
    }
}

static int small_line(const Theme *theme)
{
    return font_line_height(theme->fonts.small);
}

static bool title_in_body(const PlugChooser *chooser)
{
    const Theme *theme = chooser->config.theme;
    if (!theme_is_portrait(theme) || chooser->timed) {
        return theme_is_portrait(theme);
    }
    int pad = theme->metrics.padding;
    int room = theme->metrics.screen_width - 4 * pad - status_bar_battery_width(theme) -
               theme->metrics.status_icon_size;
    return text_width(theme->fonts.header, chooser->config.title) > room;
}

static bool paused_in_header(const PlugChooser *chooser)
{
    if (title_in_body(chooser)) {
        return false;
    }
    const Theme *theme = chooser->config.theme;
    StatusBarState bar = {.battery_known = true,
                          .battery_percent = 100,
                          .usb_power = true,
                          .position = i18n_text(STR_PLUG_PAUSED),
                          .title_width = text_width(theme->fonts.header, chooser->config.title),
                          .logo = true,
                          .hides_charging = true};
    return (status_bar_items(theme, &bar) & STATUS_BAR_POSITION) != 0;
}

static int mark_width(const PlugChooser *chooser)
{
    if (chooser->choices.marked == PLUG_NOT_MARKED) {
        return 0;
    }
    const Theme *theme = chooser->config.theme;
    return text_width(theme->fonts.body, CHECK_MARK) + theme->metrics.padding;
}

static int row_mark_width(const PlugChooser *chooser, int index)
{
    return !BOARD_COMPACT_DISPLAY || index == chooser->choices.marked ? mark_width(chooser) : 0;
}

static int row_height(const PlugChooser *chooser, int row, int width)
{
    const Theme *theme = chooser->config.theme;
    int pad = theme->metrics.padding;
    int gap = pad - LIST_VIEW_ICON_MIN_GAP;
    int room = width - 2 * pad - LIST_VIEW_ICON_BOX -
               (gap > LIST_VIEW_ICON_MIN_GAP ? gap : LIST_VIEW_ICON_MIN_GAP);
    const Font *font = theme->fonts.title;
    const char *label = row_label(chooser, row);
    if (text_width(font, label) <= room) {
        return theme->metrics.row_height;
    }
    int lines = label_wrap_count(font, label, room);
    lines = lines < 2                             ? 2
            : lines > LIST_VIEW_MAX_WRAPPED_LINES ? LIST_VIEW_MAX_WRAPPED_LINES
                                                  : lines;
    return lines * (font_line_height(font) + LIST_VIEW_DETAIL_LINE_GAP);
}

static int rows_total(PlugChooser *chooser, int width)
{
    chooser->row_width = width;
    chooser->list.lines = LIST_LINES_WRAPPED;
    int total = 0;
    for (int row = 0; row < chooser->choices.count; row++) {
        int height = row_height(chooser, row, width - row_mark_width(chooser, row));
        chooser->heights[row] = (uint8_t)height;
        total += height;
    }
    return total;
}

static int window_height(const PlugChooser *chooser, int first, int room)
{
    int height = 0;
    for (int row = first; row < chooser->choices.count && height + chooser->heights[row] <= room;
         row++) {
        height += chooser->heights[row];
    }
    return height;
}

static int fit_rows(PlugChooser *chooser, int width, RowRoom room)
{
    int total = rows_total(chooser, width);
    if (total <= room.all) {
        return total;
    }
    if (BOARD_COMPACT_DISPLAY) {
        const ThemeMetrics *metrics = &chooser->config.theme->metrics;
        rows_total(chooser,
                   chooser->row_width - metrics->scrollbar_width - metrics->scrollbar_inset);
    }
    int fill = 0;
    for (int first = 0; first < chooser->choices.count; first++) {
        int height = window_height(chooser, first, room.scrolled);
        fill = height > fill ? height : fill;
    }
    return fill;
}

static bool scrolls(const PlugChooser *chooser, int region)
{
    int total = 0;
    for (int row = 0; row < chooser->choices.count; row++) {
        total += chooser->heights[row];
    }
    return total > region;
}

static int column_width(Rect body)
{
    return BOARD_COMPACT_DISPLAY ? body.width * COMPACT_COLUMN_PERCENT / FULL_PERCENT
                                 : body.width / COLUMN_SHARE;
}

static int balanced_width(const Font *font, const char *text, int width)
{
    int lines = label_wrap_count(font, text, width);
    int balanced = text_width(font, text) / (lines > 0 ? lines : 1);
    while (balanced < width && label_wrap_count(font, text, balanced) > lines) {
        balanced += BALANCE_STEP;
    }
    return balanced < width ? balanced : width;
}

static Rect title_area(const PlugChooser *chooser, Rect body)
{
    const Theme *theme = chooser->config.theme;
    int pad = theme->metrics.padding;
    if (!title_in_body(chooser)) {
        return (Rect){body.x + pad, body.y + pad / 2, body.width - 2 * pad, 0};
    }
    const Font *font = theme->fonts.header;
    int width = balanced_width(font, chooser->config.title, body.width - 2 * pad);
    int lines = label_wrap_count(font, chooser->config.title, width);
    lines = lines > TITLE_ROWS ? TITLE_ROWS : lines;
    return (Rect){body.x + (body.width - width) / 2, body.y + pad / 2, width,
                  lines * font_line_height(font)};
}

static int hint_height(const PlugChooser *chooser, int width)
{
    if (!BOARD_COMPACT_DISPLAY || chooser->folded || !plug_chooser_has_footer(chooser)) {
        return 0;
    }
    const Font *font = chooser->config.theme->fonts.small;
    int inline_width = text_width(font, footer_hints_key_name(FOOTER_KEY_HOLD_PLAY)) +
                       2 * FOOTER_CHIP_PADDING + FOOTER_CHIP_GAP +
                       text_width(font, i18n_text(STR_HINT_ALWAYS));
    int lines = inline_width <= width ? 1 : 2;
    return lines * (font_line_height(font) + FOOTER_LINE_SPACE);
}

static int hint_height_unfolded(PlugChooser *chooser, int width)
{
    bool folded = chooser->folded;
    chooser->folded = false;
    int height = hint_height(chooser, width);
    chooser->folded = folded;
    return height;
}

static bool fold_hint(PlugChooser *chooser, int region, int width)
{
    bool fold = BOARD_COMPACT_DISPLAY && chooser->line_rows == 1 && scrolls(chooser, region) &&
                hint_height(chooser, width) > 0;
    chooser->folded = fold;
    return fold;
}

static int line_rows_needed(const PlugChooser *chooser, int width, int most)
{
    if (!BOARD_COMPACT_DISPLAY) {
        return most;
    }
    int need = 1;
    for (int row = 0; row < chooser->choices.count; row++) {
        PlugLine scratch;
        const char *text = plug_chooser_row_line(chooser, row, &scratch);
        int lines = label_wrap_count(chooser->config.theme->fonts.small, text, width);
        need = lines > need ? lines : need;
    }
    return need < most ? need : most;
}

static int figure_height(const Theme *theme)
{
    return ART_HALF_ROWS * theme->metrics.row_height / 2;
}

static int beside_figure(int width)
{
    return width * BESIDE_FIGURE_PERCENT / FULL_PERCENT;
}

static int beside_note_height(const PlugChooser *chooser, int width)
{
    PlugLine scratch;
    const char *note = plug_chooser_note(chooser, &scratch);
    const Theme *theme = chooser->config.theme;
    if (!BOARD_COMPACT_DISPLAY || note == NULL || !theme_is_portrait(theme)) {
        return 0;
    }
    int room = width - beside_figure(width) - theme->metrics.padding;
    return label_wrap_count(theme->fonts.small, note, room) * small_line(theme);
}

static int note_height(const PlugChooser *chooser, int width)
{
    PlugLine scratch;
    const char *note = plug_chooser_note(chooser, &scratch);
    if (note == NULL) {
        return 0;
    }
    const Theme *theme = chooser->config.theme;
    return label_wrap_count(theme->fonts.small, note, width + theme->metrics.padding) *
               small_line(theme) +
           theme->metrics.padding / 2;
}

static int whole_lines(const Font *font, const char *text, int width)
{
    int lines = 0;
    while (*text != 0) {
        size_t length = label_wrap_line(font, text, width);
        if (length == 0 || text_width_until(font, text, text + length) > width) {
            return BESIDE_LINE_ROWS + 1;
        }
        text += length;
        while (*text == ' ') {
            text++;
        }
        lines++;
    }
    return lines;
}

static int beside_lines(const PlugChooser *chooser, Rect body)
{
    const Theme *theme = chooser->config.theme;
    int pad = theme->metrics.padding;
    int width = column_width(body) - pad;
    int most = 0;
    for (int row = 0; row < chooser->choices.count; row++) {
        PlugLine scratch;
        int lines =
            whole_lines(theme->fonts.small, plug_chooser_row_line(chooser, row, &scratch), width);
        most = lines > most ? lines : most;
    }
    int room = body.height - 2 * pad - note_height(chooser, width - pad) - pad / 2 -
               theme->metrics.row_height;
    return most <= BESIDE_LINE_ROWS && most * small_line(theme) <= room ? most : 0;
}

static int fit_wide(PlugChooser *chooser, Rect pane)
{
    const Theme *theme = chooser->config.theme;
    int words = pane.width - theme->metrics.padding;
    int spare = pane.height - hint_height(chooser, words);
    int lines = line_rows_needed(chooser, words, WIDE_LINE_ROWS);
    int room = spare - lines * small_line(theme);
    int region = fit_rows(chooser, pane.width, (RowRoom){room, room});
    if (BOARD_COMPACT_DISPLAY && lines > 1 && scrolls(chooser, region)) {
        lines = 1;
        room = spare - small_line(theme);
        region = fit_rows(chooser, pane.width, (RowRoom){room, room});
    }
    chooser->line_rows = (uint8_t)lines;
    if (fold_hint(chooser, region, words)) {
        room += hint_height_unfolded(chooser, words);
        region = fit_rows(chooser, pane.width, (RowRoom){room, room});
    }
    return region;
}

static void lay_out_wide(PlugChooser *chooser, Rect body)
{
    const Theme *theme = chooser->config.theme;
    int column = column_width(body);
    Rect pane = {body.x + column + 1, body.y, body.width - column - 1, body.height};
    int room = pane.height - WIDE_LINE_ROWS * small_line(theme);
    int region = fit_wide(chooser, pane);
    chooser->beside = 0;
    if (!BOARD_COMPACT_DISPLAY && scrolls(chooser, region)) {
        int full = fit_rows(chooser, pane.width, (RowRoom){pane.height, pane.height});
        chooser->beside = scrolls(chooser, full) ? 0 : (uint8_t)beside_lines(chooser, body);
        region = chooser->beside > 0 ? full : fit_rows(chooser, pane.width, (RowRoom){room, room});
    }
    chooser->list_area = (Rect){pane.x, pane.y, pane.width, region};
    int cue = scrolls(chooser, region) ? small_line(theme) : 0;
    int bottom = body.y + body.height - theme->metrics.padding - cue;
    chooser->cue_area = (Rect){body.x, bottom, column, cue};
}

static int tall_art(const PlugChooser *chooser, int width)
{
    int figure = figure_height(chooser->config.theme);
    int beside = beside_note_height(chooser, width);
    if (beside > 0) {
        return beside > figure ? beside : figure;
    }
    return figure + note_height(chooser, width);
}

static int fit_tall(PlugChooser *chooser, Rect body, int spare)
{
    const Theme *theme = chooser->config.theme;
    int cue = small_line(theme);
    int width = body.width - 2 * theme->metrics.padding;
    int lines = line_rows_needed(chooser, width, TALL_LINE_ROWS);
    int room = spare - lines * small_line(theme);
    int region = fit_rows(chooser, body.width, (RowRoom){room, room - cue});
    if (BOARD_COMPACT_DISPLAY && lines > 1 && scrolls(chooser, region)) {
        lines = 1;
        room = spare - small_line(theme);
        region = fit_rows(chooser, body.width, (RowRoom){room, room - cue});
    }
    chooser->line_rows = (uint8_t)lines;
    if (fold_hint(chooser, region, width)) {
        room += hint_height_unfolded(chooser, width);
        region = fit_rows(chooser, body.width, (RowRoom){room, room - cue});
    }
    return region;
}

static void lay_out_tall(PlugChooser *chooser, Rect body)
{
    const Theme *theme = chooser->config.theme;
    int pad = theme->metrics.padding;
    int width = body.width - 2 * pad;
    Rect title = title_area(chooser, body);
    int top = title.y + title.height + pad / 2;
    chooser->beside = 0;
    int bottom = body.y + body.height - hint_height(chooser, width);
    int region = fit_tall(chooser, body, bottom - top - tall_art(chooser, width) - pad / 2 - pad);
    bottom = body.y + body.height - hint_height(chooser, width);
    int line = chooser->line_rows * small_line(theme) + pad;
    int cue = scrolls(chooser, region) ? small_line(theme) : 0;
    int art = bottom - top - pad / 2 - region - cue - line;
    chooser->list_area = (Rect){body.x, top + art + pad / 2, body.width, region};
    chooser->cue_area = (Rect){body.x + pad, chooser->list_area.y + region, width, cue};
}

static Rect body_area(const PlugChooser *chooser, int *band)
{
    const Theme *theme = chooser->config.theme;
    Rect content = theme_content_area(theme);
    *band = !BOARD_COMPACT_DISPLAY && plug_chooser_has_footer(chooser)
                ? footer_hints_height(theme, ALWAYS_FOOTER)
                : 0;
    return (Rect){content.x, content.y, content.width, content.height - *band};
}

static void derive_tall(const PlugChooser *chooser, Rect body, PlugChooserLayout *layout)
{
    const Theme *theme = chooser->config.theme;
    int pad = theme->metrics.padding;
    int width = body.width - 2 * pad;
    layout->title = title_area(chooser, body);
    int top = layout->title.y + layout->title.height + pad / 2;
    layout->art = (Rect){body.x + pad, top, width, layout->list.y - pad / 2 - top};
    layout->line = (Rect){body.x + pad, layout->cue.y + layout->cue.height, width,
                          chooser->line_rows * small_line(theme) + pad};
    int hint = hint_height(chooser, width);
    layout->hint = (Rect){body.x + pad, body.y + body.height - hint, width, hint};
}

static void derive_beside(const PlugChooser *chooser, Rect body, PlugChooserLayout *layout)
{
    const Theme *theme = chooser->config.theme;
    int pad = theme->metrics.padding;
    int column = column_width(body);
    int height = chooser->beside * small_line(theme);
    int bottom = body.y + body.height - pad;
    layout->line = (Rect){body.x + pad / 2, bottom - height, column - pad, height};
    layout->art = (Rect){body.x + pad, body.y + pad, column - 2 * pad,
                         layout->line.y - pad / 2 - body.y - pad};
}

static void derive_wide(const PlugChooser *chooser, Rect body, PlugChooserLayout *layout)
{
    int pad = chooser->config.theme->metrics.padding;
    int column = column_width(body);
    Rect list = layout->list;
    layout->title = title_area(chooser, body);
    layout->column = body.x + column;
    int inset = BOARD_COMPACT_DISPLAY ? pad / 2 : pad;
    int hint = hint_height(chooser, list.width - pad);
    layout->hint =
        (Rect){list.x + inset, body.y + body.height - hint, list.width - 2 * inset, hint};
    layout->line = (Rect){list.x + inset, list.y + list.height, list.width - 2 * inset,
                          layout->hint.y - list.y - list.height};
    int bottom = body.y + body.height - pad;
    int art_bottom = layout->cue.height > 0 ? layout->cue.y - pad / 2 : bottom;
    layout->art = (Rect){body.x + pad, body.y + pad, column - 2 * pad, art_bottom - body.y - pad};
    if (chooser->beside > 0) {
        derive_beside(chooser, body, layout);
    }
}

PlugChooserLayout plug_chooser_layout(const PlugChooser *chooser)
{
    int band = 0;
    Rect body = body_area(chooser, &band);
    PlugChooserLayout layout = {.list = chooser->list_area,
                                .cue = chooser->cue_area,
                                .footer = {body.x, body.y + body.height, body.width, band}};
    if (theme_is_portrait(chooser->config.theme)) {
        derive_tall(chooser, body, &layout);
    } else {
        derive_wide(chooser, body, &layout);
    }
    return layout;
}

static void lay_out(PlugChooser *chooser)
{
    const Theme *theme = chooser->config.theme;
    int band = 0;
    Rect body = body_area(chooser, &band);
    list_view_fit_rows(&chooser->list, chooser->choices.count);
    chooser->folded = false;
    if (theme_is_portrait(theme)) {
        lay_out_tall(chooser, body);
    } else {
        lay_out_wide(chooser, body);
    }
    keep_focus_shown(chooser);
}

static void count_down(PlugChooser *chooser, uint32_t now_ms)
{
    if (!chooser->timed || chooser->paused) {
        return;
    }
    chooser->expired = deadline_reached(now_ms, chooser->until_ms);
    uint32_t left = chooser->expired ? 0
                                     : (chooser->until_ms - now_ms + MILLISECONDS_PER_SECOND - 1) /
                                           MILLISECONDS_PER_SECOND;
    if (left == chooser->seconds) {
        return;
    }
    chooser->seconds = left;
    chooser->redraw = true;
    StringBuilder text = string_builder_make(chooser->countdown, sizeof chooser->countdown);
    i18n_format_counts(&text, STR_PLUG_COUNTDOWN, left, 0);
    chooser->screen.header_status = chooser->countdown;
    chooser->screen.status_in_body =
        BOARD_COMPACT_DISPLAY && !theme_is_portrait(chooser->config.theme);
}

static void pause_countdown(PlugChooser *chooser)
{
    if (!chooser->timed || chooser->paused) {
        return;
    }
    chooser->paused = true;
    chooser->screen.status_in_body = false;
    chooser->redraw = true;
    chooser->screen.header_status = paused_in_header(chooser) ? i18n_text(STR_PLUG_PAUSED) : NULL;
    if (chooser->screen.header_status == NULL) {
        lay_out(chooser);
    }
}

static ScreenAction choose_row(PlugChooser *chooser, int index, bool always)
{
    chooser->config.choose(chooser->config.context, plug_chooser_mode(chooser, index), always);
    return screen_action_pop();
}

static ScreenAction select_row(void *context, int index)
{
    return choose_row(context, index, false);
}

static ScreenAction hold_row(void *context, int index)
{
    PlugChooser *chooser = context;
    if (chooser->config.state.place == PLUG_PLACE_SETTINGS) {
        return screen_action_none();
    }
    return choose_row(chooser, index, true);
}

static void enter(void *context, uint32_t now_ms)
{
    PlugChooser *chooser = context;
    chooser->now_ms = now_ms;
    chooser->until_ms = now_ms + PLUG_PROMPT_MS;
    chooser->seconds = 0;
    list_view_select(&chooser->list, chooser->choices.cursor, now_ms);
    lay_out(chooser);
    count_down(chooser, now_ms);
}

static ScreenAction handle_key(void *context, KeyEvent event, uint32_t now_ms)
{
    PlugChooser *chooser = context;
    chooser->now_ms = now_ms;
    if (event.key == KEY_VOLUME_UP || event.key == KEY_VOLUME_DOWN) {
        pause_countdown(chooser);
    }
    ListSelection selection = {.select = select_row, .hold = hold_row, .context = chooser};
    ScreenAction action = list_navigation_handle(&chooser->list, event, now_ms, selection);
    keep_focus_shown(chooser);
    if (event.key == KEY_BACK && action.type == SCREEN_ACTION_POP &&
        chooser->config.state.place == PLUG_PLACE_PROMPT) {
        chooser->config.choose(chooser->config.context, PLUG_MODE_CHARGE, false);
    }
    return action;
}

static void update(void *context, uint32_t now_ms)
{
    PlugChooser *chooser = context;
    chooser->now_ms = now_ms;
    count_down(chooser, now_ms);
}

static void draw_drain(const PlugChooser *chooser, Canvas *canvas)
{
    if (!chooser->timed || chooser->paused) {
        return;
    }
    const Theme *theme = chooser->config.theme;
    Rect rule = {0, theme->metrics.header_height - 1, theme->metrics.screen_width, 1};
    canvas_fill_rect(canvas, rule, theme->colors.divider);
    rule.width = rule.width * (int)chooser->seconds * MILLISECONDS_PER_SECOND / PLUG_PROMPT_MS;
    canvas_fill_rect(canvas, rule, theme->colors.accent);
}

static void draw_mark(const PlugChooser *chooser, Canvas *canvas, Rect row, int index)
{
    const Theme *theme = chooser->config.theme;
    Rect cell = {row.x + row.width, row.y, row_mark_width(chooser, index), row.height};
    if (cell.width == 0) {
        return;
    }
    if (index == chooser->list.selected) {
        canvas_fill_rect(canvas, cell, theme_selection_fill(theme));
    }
    if (index == chooser->choices.marked) {
        label_draw(canvas, (TextStyle){theme->fonts.body, theme->colors.accent, false},
                   (Label){cell, CHECK_MARK});
    }
}

static void draw_rows(const PlugChooser *chooser, Canvas *whole)
{
    Rect area = chooser->list_area;
    Canvas clipped = canvas_clipped(whole, area);
    Canvas *canvas = &clipped;
    theme_background_draw(chooser->config.theme, canvas, THEME_ART_LIST, area);
    int shown = plug_chooser_shown_rows(chooser);
    bool scrolled = shown < chooser->choices.count;
    Rect rows = scrolled ? list_view_row_area(&chooser->list, area) : area;
    int width = chooser->row_width < rows.width ? chooser->row_width : rows.width;
    Rect row = {rows.x, rows.y, width, 0};
    for (int index = chooser->list.top; index < chooser->list.top + shown; index++) {
        row.width = width - row_mark_width(chooser, index);
        row.height = chooser->heights[index];
        list_view_draw_row(&chooser->list, canvas, index, row, chooser->now_ms);
        draw_mark(chooser, canvas, row, index);
        row.y += row.height;
    }
    if (scrolled) {
        list_view_draw_scrollbar(&chooser->list, canvas, area, chooser->choices.count - shown);
    }
}

static void draw_turned(Canvas *canvas, Rect box, bool down, Color ink)
{
    int stroke = box.width / STROKE_SHARE;
    for (int row = 0; row < box.height; row++) {
        int step = (down ? row : box.height - 1 - row) * (box.width - stroke) / 2 / box.height;
        canvas_fill_rect(canvas, (Rect){box.x + step, box.y + row, stroke, 1}, ink);
        canvas_fill_rect(canvas, (Rect){box.x + box.width - step - stroke, box.y + row, stroke, 1},
                         ink);
    }
}

typedef struct CuePlan {
    bool up;
    bool down;
    int gap;
    int width;
    Rect turned;
} CuePlan;

static CuePlan cue_plan(const PlugChooser *chooser, const char *text, int shown)
{
    const Theme *theme = chooser->config.theme;
    Rect cue = chooser->cue_area;
    int tall = list_view_chevron_width(theme);
    CuePlan plan = {.up = chooser->list.top > 0,
                    .down = chooser->list.top + shown < chooser->choices.count,
                    .gap = theme->metrics.padding / 2};
    plan.turned =
        (Rect){0, cue.y + (cue.height - tall) / 2, tall * TURNED_WIDE / TURNED_TALL, tall};
    int chevron = plan.turned.width + plan.gap;
    plan.width =
        text_width(theme->fonts.small, text) + (plan.up ? chevron : 0) + (plan.down ? chevron : 0);
    return plan;
}

static void draw_cue(const PlugChooser *chooser, Canvas *canvas)
{
    const Theme *theme = chooser->config.theme;
    Rect cue = chooser->cue_area;
    int shown = plug_chooser_shown_rows(chooser);
    if (cue.height == 0 || shown >= chooser->choices.count) {
        return;
    }
    char text[CUE_TEXT_CAPACITY];
    StringBuilder builder = string_builder_make(text, sizeof text);
    i18n_format_counts(&builder, STR_PLACE, (uint32_t)chooser->list.selected + 1,
                       chooser->choices.count);
    CuePlan plan = cue_plan(chooser, text, shown);
    bool centred = !theme_is_portrait(theme);
    plan.turned.x = cue.x + (centred ? (cue.width - plan.width) / 2 : cue.width - plan.width);
    Color ink = theme->colors.text_secondary;
    if (plan.up) {
        draw_turned(canvas, plan.turned, false, ink);
        plan.turned.x += plan.turned.width + plan.gap;
    }
    Rect words = {plan.turned.x, cue.y, text_width(theme->fonts.small, text), cue.height};
    label_draw(canvas, (TextStyle){theme->fonts.small, ink, false}, (Label){words, text});
    plan.turned.x = words.x + words.width + plan.gap;
    if (plan.down) {
        draw_turned(canvas, plan.turned, true, ink);
    }
}

static void draw_line(const PlugChooser *chooser, Canvas *canvas)
{
    const Theme *theme = chooser->config.theme;
    Rect line = plug_chooser_layout(chooser).line;
    Rect list = chooser->list_area;
    if (chooser->beside == 0) {
        canvas_fill_rect(canvas, (Rect){list.x, line.y, list.width, 1}, theme->colors.divider);
    }
    PlugLine scratch;
    const char *text = plug_chooser_line(chooser, &scratch);
    int height = small_line(theme);
    int room = chooser->beside > 0 ? chooser->beside : chooser->line_rows;
    int lines = label_wrap_count(theme->fonts.small, text, line.width);
    lines = lines > room ? room : lines;
    int top = chooser->beside > 0 ? line.y : line.y + (line.height - lines * height) / 2;
    Rect words = {line.x, top, line.width, lines * height};
    TextStyle style = {theme->fonts.small, theme->colors.text_secondary, false};
    if (BOARD_COMPACT_DISPLAY && room == 1) {
        label_draw_marquee(canvas, style, (Label){words, text}, &theme->marquee,
                           chooser->now_ms - chooser->list.selection_changed_ms,
                           theme->colors.background, MARQUEE_DRAW_FADES);
        return;
    }
    label_draw_paragraph(canvas, style, (Label){words, text});
}

static Rect draw_beside_note(const PlugChooser *chooser, Canvas *canvas, Rect art, const char *note)
{
    const Theme *theme = chooser->config.theme;
    int figure = beside_figure(art.width);
    int gap = theme->metrics.padding;
    Rect words = {art.x + figure + gap, art.y, art.width - figure - gap, 0};
    words.height = beside_note_height(chooser, art.width);
    words.height = words.height < art.height ? words.height : art.height;
    words.y = art.y + (art.height - words.height) / 2;
    label_draw_paragraph(canvas,
                         (TextStyle){theme->fonts.small, theme->colors.text_secondary, false},
                         (Label){words, note});
    return (Rect){art.x, art.y, figure, art.height};
}

static Rect draw_note_below(const PlugChooser *chooser, Canvas *canvas, Rect art, const char *note)
{
    const Theme *theme = chooser->config.theme;
    int pad = theme->metrics.padding;
    Rect words = {art.x - pad / 2, 0, art.width + pad, 0};
    words.height = label_wrap_count(theme->fonts.small, note, words.width) * small_line(theme);
    if (words.height > art.height) {
        words.height = art.height;
    }
    int taken = words.height + pad / 2;
    words.y = art.y + art.height - words.height;
    art.height = taken < art.height ? art.height - taken : 0;
    if (BOARD_COMPACT_DISPLAY && chooser->screen.status_in_body && !countdown_titled(chooser)) {
        label_draw_wrapped(canvas, (TextStyle){theme->fonts.small, theme->colors.accent, false},
                           (Label){words, note});
    } else {
        label_draw_paragraph(canvas,
                             (TextStyle){theme->fonts.small, theme->colors.text_secondary, false},
                             (Label){words, note});
    }
    return art;
}

static void draw_body(const PlugChooser *chooser, Canvas *canvas)
{
    const Theme *theme = chooser->config.theme;
    PlugChooserLayout shown = plug_chooser_layout(chooser);
    const PlugChooserLayout *layout = &shown;
    if (layout->title.height > 0) {
        label_draw_wrapped(canvas, (TextStyle){theme->fonts.header, theme->colors.text, false},
                           (Label){layout->title, chooser->config.title});
    }
    if (layout->column > 0) {
        Rect content = theme_content_area(theme);
        canvas_fill_rect(canvas, (Rect){layout->column, content.y, 1, layout->footer.y - content.y},
                         theme->colors.divider);
    }
    Rect art = layout->art;
    PlugLine scratch;
    const char *note = plug_chooser_note(chooser, &scratch);
    if (beside_note_height(chooser, art.width) > 0) {
        art = draw_beside_note(chooser, canvas, art, note);
    } else if (note != NULL) {
        art = draw_note_below(chooser, canvas, art, note);
    }
    plug_art_draw(canvas, theme, art, selected_mode(chooser));
}

static void draw_hint(const PlugChooser *chooser, Canvas *canvas)
{
    const Theme *theme = chooser->config.theme;
    PlugChooserLayout layout = plug_chooser_layout(chooser);
    Rect footer = layout.footer;
    if (BOARD_COMPACT_DISPLAY) {
        if (plug_chooser_hold_saves(chooser)) {
            footer_hints_draw_inline(canvas, theme, layout.hint, ALWAYS_FOOTER);
        }
    } else if (plug_chooser_hold_saves(chooser)) {
        footer_hints_draw(canvas, theme, footer, ALWAYS_FOOTER);
    } else if (plug_chooser_has_footer(chooser)) {
        canvas_fill_rect(canvas, footer, theme->colors.header_background);
        canvas_fill_rect(canvas, (Rect){footer.x, footer.y, footer.width, 1},
                         theme->colors.divider);
    }
}

static void draw(void *context, Canvas *canvas)
{
    const PlugChooser *chooser = context;
    const Theme *theme = chooser->config.theme;
    canvas_fill_rect(canvas,
                     (Rect){0, 0, theme->metrics.screen_width, theme->metrics.screen_height},
                     theme->colors.background);
    const char *title = countdown_titled(chooser) ? chooser->countdown : chooser->config.title;
    header_draw(canvas, theme, chooser->screen.untitled_header ? NULL : title);
    draw_drain(chooser, canvas);
    draw_body(chooser, canvas);
    draw_rows(chooser, canvas);
    draw_cue(chooser, canvas);
    draw_line(chooser, canvas);
    draw_hint(chooser, canvas);
}

static void reset(PlugChooser *chooser, PlugChooserConfig config)
{
    chooser->config = config;
    chooser->choices = plug_modes_choices(config.state);
    chooser->now_ms = 0;
    chooser->timed = config.state.place == PLUG_PLACE_PROMPT;
    chooser->paused = false;
    chooser->expired = false;
    chooser->redraw = false;
    chooser->countdown[0] = '\0';
    chooser->beside = 0;
    chooser->line_rows = 0;
    chooser->folded = false;
    chooser->model = (ListModel){.context = chooser,
                                 .count = row_count,
                                 .label = row_label,
                                 .icon = row_icon,
                                 .wraps = true};
    list_view_init(&chooser->list, &chooser->model, config.theme, 0);
}

Screen *plug_chooser_init(PlugChooser *chooser, PlugChooserConfig config)
{
    reset(chooser, config);
    chooser->screen = (Screen){
        .title = config.title,
        .context = chooser,
        .paints_every_pixel = true,
        .keys = config.state.place != PLUG_PLACE_SETTINGS ? SCREEN_KEYS_ALL : SCREEN_KEYS_SHARED,
        .stays_on_wake = true,
        .untitled_header = title_in_body(chooser),
        .hides_charging = chooser->timed,
        .enter = enter,
        .handle_key = handle_key,
        .update = update,
        .draw = draw};
    lay_out(chooser);
    return &chooser->screen;
}
