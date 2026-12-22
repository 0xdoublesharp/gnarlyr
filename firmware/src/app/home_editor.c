#include "home_editor.h"

#include <stddef.h>

#include "core/string_builder.h"
#include "gfx/text.h"
#include "hal/clock.h"
#include "ui/footer_hints.h"
#include "ui/header.h"
#include "ui/list_navigation.h"
#include "ui/navigation.h"

static int row_count(const void *context)
{
    const HomeEditor *editor = context;
    return editor->config.music ? SETTINGS_MUSIC_ITEM_COUNT + 1 : HOME_EDITOR_ROWS;
}

static bool is_item_row(const HomeEditor *editor, int index)
{
    return index < row_count(editor) - 1;
}

static const HomeItem *item_at(const HomeEditor *editor, int index)
{
    return &editor->config.items[editor->order[index]];
}

static bool item_hidden(const HomeEditor *editor, int item)
{
    const Settings *settings = editor->config.settings;
    unsigned hidden = editor->config.music ? settings->music_hidden : settings->home_hidden;
    return ((hidden >> item) & 1u) != 0;
}

static bool required_item(const HomeEditor *editor, int item)
{
    if (!editor->config.music) {
        return item == SETTINGS_HOME_SETTINGS_ITEM;
    }
    unsigned hidden = editor->config.settings->music_hidden & SETTINGS_MUSIC_CORE_MASK;
    return (hidden ^ SETTINGS_MUSIC_CORE_MASK) == (1u << item);
}

static StringId place_label(void)
{
    return BOARD_INPUT_HAS_WHEEL ? STR_DONE : STR_HOME_PLACE;
}

static StringId moving_label(void)
{
    return BOARD_INPUT_HAS_WHEEL ? STR_HOME_MOVE : STR_HOME_MOVING;
}

static const char *row_label(const void *context, int index)
{
    return is_item_row(context, index) ? i18n_text(item_at(context, index)->label)
                                       : i18n_text(STR_HOME_RESET);
}

static const char *row_detail(const void *context, int index)
{
    const HomeEditor *editor = context;
    if (!is_item_row(context, index)) {
        return NULL;
    }
    int item = editor->order[index];
    StringId detail = editor->moving && index == editor->list.selected ? place_label()
                      : required_item(editor, item)                    ? STR_HOME_ALWAYS
                      : item_hidden(editor, item)                      ? STR_HOME_HIDDEN
                                                                       : STR_HOME_SHOWN;
    return i18n_text(detail);
}

static ListRowRole row_role(const void *context, int index)
{
    return is_item_row(context, index) ? LIST_ROW_PLAIN : LIST_ROW_DANGER_DIVIDED;
}

static IconId row_icon(const void *context, int index)
{
    return is_item_row(context, index) ? item_at(context, index)->icon : ICON_NONE;
}

static void announce(HomeEditor *editor, StringId pattern, int item)
{
    StringBuilder message = string_builder_make(editor->message, sizeof editor->message);
    i18n_format_text(&message, pattern, i18n_text(editor->config.items[item].label));
    toast_show(editor->config.toast, editor->message, hal_clock_milliseconds());
}

static bool commit(HomeEditor *editor, Settings *next, StringId pattern, int item)
{
    if (editor->config.music) {
        next->music_custom = true;
    }
    if (!editor->config.changed(editor->config.context, next)) {
        return false;
    }
    announce(editor, pattern, item);
    return true;
}

static void sync_order(HomeEditor *editor)
{
    if (editor->config.music) {
        __builtin_memcpy(editor->order, editor->config.settings->music_order, sizeof editor->order);
        return;
    }
    int count = 0;
    for (int index = 0; index < SETTINGS_HOME_ITEM_COUNT; index++) {
        int item = editor->config.settings->home_order[index];
        if (item != SETTINGS_HOME_NOW_PLAYING_ITEM) {
            editor->order[count++] = (uint8_t)item;
        }
    }
}

static void begin_move(HomeEditor *editor, int index)
{
    editor->moving = true;
    editor->picked_from = (int8_t)index;
    list_view_select(&editor->list, index, editor->now_ms);
}

static void shift(HomeEditor *editor, int direction)
{
    int from = editor->list.selected;
    int to = from + direction;
    if (to < 0 || !is_item_row(editor, to)) {
        return;
    }
    uint8_t item = editor->order[from];
    editor->order[from] = editor->order[to];
    editor->order[to] = item;
    list_view_select(&editor->list, to, editor->now_ms);
}

static bool place_item(HomeEditor *editor, int item)
{
    Settings next = *editor->config.settings;
    if (editor->config.music) {
        __builtin_memcpy(next.music_order, editor->order, sizeof next.music_order);
    } else {
        __builtin_memcpy(next.home_order, editor->order, HOME_EDITOR_ITEM_COUNT);
        next.home_order[HOME_EDITOR_ITEM_COUNT] = SETTINGS_HOME_NOW_PLAYING_ITEM;
    }
    return commit(editor, &next, STR_HOME_PLACED, item);
}

static void finish_move(HomeEditor *editor, bool place)
{
    int item = editor->order[editor->list.selected];
    editor->moving = false;
    if (place && place_item(editor, item)) {
        return;
    }
    sync_order(editor);
    list_view_select(&editor->list, editor->picked_from, editor->now_ms);
    if (!place) {
        announce(editor, STR_HOME_MOVE_CANCELLED, item);
    }
}

static ScreenAction handle_move(HomeEditor *editor, KeyEvent event)
{
    switch (navigation_from_key(event).intent) {
    case NAVIGATION_NEXT:
        shift(editor, 1);
        break;
    case NAVIGATION_PREVIOUS:
        shift(editor, -1);
        break;
    case NAVIGATION_SELECT:
    case NAVIGATION_BACK:
        finish_move(editor, navigation_from_key(event).intent == NAVIGATION_SELECT);
        break;
    case NAVIGATION_HOME:
        return screen_action_pop_to_root();
    case NAVIGATION_OPTIONS:
    case NAVIGATION_NONE:
        break;
    }
    return screen_action_none();
}

static void toggle_hidden(HomeEditor *editor, int item)
{
    Settings next = *editor->config.settings;
    uint16_t bit = (uint16_t)(1u << item);
    StringId pattern;
    if (editor->config.music) {
        next.music_hidden ^= bit;
        pattern = (next.music_hidden & bit) != 0 ? STR_HOME_HIDDEN : STR_HOME_SHOWN;
    } else {
        next.home_hidden ^= bit;
        pattern = (next.home_hidden & bit) != 0 ? STR_HOME_WAS_HIDDEN : STR_HOME_WAS_SHOWN;
    }
    commit(editor, &next, pattern, item);
}

static ScreenAction reset(HomeEditor *editor)
{
    Settings next = *editor->config.settings;
    Settings defaults = settings_defaults();
    if (editor->config.music) {
        next.music_hidden = defaults.music_hidden;
        __builtin_memcpy(next.music_order, defaults.music_order, sizeof next.music_order);
    } else {
        next.home_hidden = defaults.home_hidden;
        __builtin_memcpy(next.home_order, defaults.home_order, sizeof next.home_order);
    }
    StringId pattern = editor->config.music ? STR_DONE : STR_HOME_WAS_RESET;
    if (commit(editor, &next, pattern, SETTINGS_HOME_SETTINGS_ITEM)) {
        sync_order(editor);
    }
    return screen_action_none();
}

static ScreenAction select_row(void *context, int index)
{
    HomeEditor *editor = context;
    if (!is_item_row(context, index)) {
        return reset(editor);
    }
    int item = editor->order[index];
    if (!required_item(editor, item)) {
        toggle_hidden(editor, item);
    }
    return screen_action_none();
}

static ScreenAction pick_row(void *context, int index)
{
    if (is_item_row(context, index)) {
        begin_move(context, index);
    }
    return screen_action_none();
}

static ScreenAction handle_key(void *context, KeyEvent event, uint32_t now_ms)
{
    HomeEditor *editor = context;
    editor->now_ms = now_ms;
    if (editor->moving) {
        return handle_move(editor, event);
    }
    ListSelection selection = {.select = select_row, .hold = pick_row, .context = editor};
    return list_navigation_handle(&editor->list, event, now_ms, selection);
}

static void enter(void *context, uint32_t now_ms)
{
    HomeEditor *editor = context;
    editor->now_ms = now_ms;
    editor->moving = false;
    sync_order(editor);
    list_view_restart_marquee(&editor->list, now_ms);
}

static FooterHints editor_hints(const HomeEditor *editor, FooterHint *hints)
{
    int count = 0;
    if (editor->moving) {
        hints[count++] = (FooterHint){FOOTER_KEY_PLAY, (uint16_t)place_label()};
        hints[count++] = (FooterHint){FOOTER_KEY_CANCEL, STR_CANCEL};
    } else if (is_item_row(editor, editor->list.selected)) {
        int item = editor->order[editor->list.selected];
        if (!required_item(editor, item)) {
            StringId show = editor->config.music ? STR_SHOW_TRACK : STR_HOME_SHOW;
            StringId hide = editor->config.music ? STR_HIDE : STR_HOME_HIDE;
            StringId action = item_hidden(editor, item) ? show : hide;
            hints[count++] = (FooterHint){FOOTER_KEY_PLAY, (uint16_t)action};
        }
        hints[count++] = (FooterHint){FOOTER_KEY_HOLD_PLAY, STR_HOME_MOVE};
    }
    return (FooterHints){.items = hints, .count = (uint8_t)count};
}

static Rect editor_footer(const HomeEditor *editor, FooterHints hints)
{
    const Theme *theme = editor->config.theme;
    return footer_hints_area(theme, theme_content_area(theme), hints);
}

static void update(void *context, uint32_t now_ms)
{
    HomeEditor *editor = context;
    editor->now_ms = now_ms;
#if BOARD_INPUT_HAS_WHEEL
    editor->screen.hold_back = editor->moving;
#endif
    const Theme *theme = editor->config.theme;
    FooterHint hints[2];
    Rect footer = editor_footer(editor, editor_hints(editor, hints));
    list_view_fit_rows(&editor->list,
                       list_view_rows_in(&editor->list, footer.y - theme_content_area(theme).y));
    const Font *font = theme->fonts.header;
    editor->screen.header_title_width =
        editor->moving ? (uint16_t)text_width(font, i18n_text(moving_label())) : 0;
}

static void draw(void *context, Canvas *canvas)
{
    const HomeEditor *editor = context;
    const Theme *theme = editor->config.theme;
    header_draw(canvas, theme, editor->moving ? i18n_text(moving_label()) : editor->screen.title);
    FooterHint storage[2];
    FooterHints hints = editor_hints(editor, storage);
    Rect footer = editor_footer(editor, hints);
    Rect content = theme_content_area(theme);
    content.height = footer.y - content.y;
    list_view_draw(&editor->list, canvas, content, editor->now_ms);
    footer_hints_draw(canvas, theme, footer, hints);
}

Screen *home_editor_init(HomeEditor *editor, HomeEditorConfig config)
{
    *editor = (HomeEditor){.config = config};
    editor->model = (ListModel){.context = editor,
                                .count = row_count,
                                .label = row_label,
                                .detail = row_detail,
                                .role = row_role,
                                .icon = row_icon,
                                .detail_below = true,
                                .wraps = LIST_VIEW_WIDE_PORTRAIT};
    list_view_init(&editor->list, &editor->model, config.theme, 0);
    editor->screen = (Screen){.title = i18n_text(config.music ? STR_MUSIC : STR_HOME_SCREEN),
                              .context = editor,
                              .enter = enter,
                              .handle_key = handle_key,
                              .update = update,
                              .draw = draw};
    return &editor->screen;
}
