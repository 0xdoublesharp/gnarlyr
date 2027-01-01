#include "discovery_draw.h"

#include "core/i18n.h"
#include "core/string_builder.h"
#include "ui/footer_hints.h"
#include "ui/label.h"

static void draw_line(Canvas *canvas, const Theme *theme, Rect area, const char *text, bool small)
{
    TextStyle style = {.font = small ? theme->fonts.small : theme->fonts.body,
                       .color = small ? theme->colors.text_secondary : theme->colors.text};
    label_draw(canvas, style, (Label){area, text});
}

static void draw_letters(Canvas *canvas, const Theme *theme, Rect area, const DiscoveryText *editor)
{
    char selected[] = {' ', ' ', ' ', ' ', '[', ' ', ']', ' ', ' ', ' ', ' ', 0};
    DiscoveryText choice = *editor;
    KeyEvent step = {.key = KEY_VOLUME_DOWN, .gesture = KEY_GESTURE_PRESS};
    selected[5] = discovery_text_character(&choice);
    discovery_text_key(&choice, step);
    selected[2] = discovery_text_character(&choice);
    discovery_text_key(&choice, step);
    selected[0] = discovery_text_character(&choice);
    choice = *editor;
    step.key = KEY_VOLUME_UP;
    discovery_text_key(&choice, step);
    selected[8] = discovery_text_character(&choice);
    discovery_text_key(&choice, step);
    selected[10] = discovery_text_character(&choice);
    draw_line(canvas, theme, area, selected, false);
}

void discovery_draw_editor(const DiscoveryScreen *screen, Canvas *canvas, const LibraryView *view,
                           const char *title)
{
    const Theme *theme = screen->config.theme;
    Rect content = theme_content_area(theme);
    Rect area = content;
    area.x += theme->metrics.padding;
    area.width -= 2 * theme->metrics.padding;
    area.y += theme->metrics.padding;
    area.height = theme->metrics.row_height;
    bool search = view != NULL;
    bool empty = screen->editor.text[0] == 0;
    const char *hint =
        i18n_text(BOARD_INPUT_HAS_WHEEL ? STR_SEARCH_LETTERS_WHEEL : STR_SEARCH_LETTERS_VOLUME);
    if (search && empty) {
        draw_line(canvas, theme, area, hint, true);
    } else {
        draw_line(canvas, theme, area,
                  discovery_text_tail(screen->editor.text, theme->fonts.body, area.width), false);
    }
    area.y += area.height;
    draw_letters(canvas, theme, area, &screen->editor);
    const FooterHint hints[] = {
        {FOOTER_KEY_PLAY, STR_HINT_ADD},
        {FOOTER_KEY_MENU, STR_HINT_ERASE},
        {FOOTER_KEY_HOLD_PLAY, search ? STR_HINT_SHOW_RESULTS : STR_HINT_SAVE}};
    FooterHints footer = {
        .items = hints, .count = sizeof hints / sizeof *hints, .align = FOOTER_ALIGN_START};
    Rect footer_area = footer_hints_area(theme, content, footer);
    if (search && !empty) {
        area.y += area.height;
        area.height = font_line_height(theme->fonts.small);
        bool shown = view->state != LIBRARY_VIEW_IDLE && view->state != LIBRARY_VIEW_CANCELLED;
        if (area.y + area.height <= footer_area.y &&
            (!shown || area.y + 2 * area.height <= footer_area.y)) {
            draw_line(canvas, theme, area, hint, true);
            area.y += area.height;
        }
        if (shown && area.y + area.height <= footer_area.y) {
            const char *preview =
                view->count ? title
                            : i18n_text(view->state == LIBRARY_VIEW_SCANNING ? STR_SEARCHING_MUSIC
                                        : view->state == LIBRARY_VIEW_READY  ? STR_NO_MATCHES
                                                                             : STR_SEARCH_FAILED);
            draw_line(canvas, theme, area, preview, true);
        }
    }
    footer_hints_draw(canvas, theme, footer_area, footer);
}

static bool filtered(const DiscoveryScreen *screen)
{
    return screen->query.artist != LIBRARY_NONE || screen->query.album != LIBRARY_NONE ||
           screen->query.genre != LIBRARY_NONE || screen->query.year_min != 0 ||
           screen->query.year_max != 0 || screen->query.duration_min_ms != 0 ||
           screen->query.duration_max_ms != 0 || screen->required_tags != 0;
}

void discovery_draw_summary(const DiscoveryScreen *screen, Canvas *canvas, Rect area,
                            const LibraryView *view)
{
    const Theme *theme = screen->config.theme;
    char text[128];
    StringBuilder builder = string_builder_make(text, sizeof text);
    if (view->state == LIBRARY_VIEW_READY) {
        string_builder_append_unsigned(&builder, view->count);
    } else {
        string_builder_append_unsigned(&builder, view->scanned);
        string_builder_append_char(&builder, '/');
        string_builder_append_unsigned(&builder, view->total);
    }
    string_builder_append_char(&builder, ' ');
    const char *scope =
        screen->config.scope_title != NULL ? screen->config.scope_title : i18n_text(STR_ALL_SONGS);
    string_builder_append(&builder, screen->query.text[0] != 0 ? screen->query.text : scope);
    area.x += theme->metrics.padding;
    area.width -= 2 * theme->metrics.padding;
    area.height = DISCOVERY_SUMMARY_HEIGHT;
    if (filtered(screen)) {
        const char *active = i18n_text(STR_FILTER_ACTIVE);
        int width = text_width(theme->fonts.small, active);
        Rect badge = {area.x + area.width - width, area.y, width, area.height};
        draw_line(canvas, theme, badge, active, true);
        area.width -= width + theme->metrics.padding;
    }
    draw_line(canvas, theme, area, text, true);
}

StringId discovery_group_action_label(const DiscoveryScreen *screen, uint8_t action)
{
    switch ((DiscoveryGroupAction)action) {
    case DISCOVERY_GROUP_PLAY_ALL:
        return STR_PLAY_ALL_ALBUMS;
    case DISCOVERY_GROUP_SHUFFLE_ALBUMS:
        return STR_SHUFFLE_ALL_ALBUMS;
    case DISCOVERY_GROUP_PLAY_LIST:
    case DISCOVERY_GROUP_PLAY_SCAN:
        return STR_PLAY;
    case DISCOVERY_GROUP_FAVORITE:
        return screen->config.favorites != NULL &&
                       favorites_store_contains_album(screen->config.favorites, screen->group_album)
                   ? STR_REMOVE_FROM_FAVORITE_PLAYLIST
                   : STR_ADD_TO_FAVORITE_PLAYLIST;
    case DISCOVERY_GROUP_ADD:
        return STR_ADD_TO_PLAYLIST;
    case DISCOVERY_GROUP_OPTIONS:
        return STR_VIEW_OPTIONS;
    }
    return STR_PLAY;
}
