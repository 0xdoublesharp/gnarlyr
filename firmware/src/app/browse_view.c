#include "browse_screen.h"

#include <stddef.h>

#include "core/i18n.h"
#include "core/string_builder.h"
#include "hal/clock.h"
#include "settings/settings.h"
#include "ui/footer_hints.h"
#include "ui/header.h"
#include "ui/message_screen.h"

static const char STAR[] = "\xE2\x98\x85";

enum {
    BROWSE_GENRE_MARK_LAG = 8
};

static int min_of(int first, int second)
{
    return first < second ? first : second;
}

static BrowseRows *least_recent_rows(BrowsePool *pool)
{
    BrowseRows *rows = &pool->rows[0];
    for (int slot = 1; slot < BROWSE_ROW_CACHES; slot++) {
        if (pool->rows[slot].used < rows->used) {
            rows = &pool->rows[slot];
        }
    }
    return rows;
}

static bool is_favorite(const BrowseScreen *browse, BrowseItem item)
{
    const FavoritesStore *favorites = browse->pool->config.favorites;
    return item.kind == BROWSE_ITEM_ALBUM && favorites != NULL &&
           favorites_store_contains_album(favorites, item.index);
}

static void mark_favorite(char *detail)
{
    char year[BROWSE_DETAIL_CAPACITY];
    StringBuilder copy = string_builder_make(year, sizeof year);
    string_builder_append(&copy, detail);
    StringBuilder builder = string_builder_make(detail, BROWSE_DETAIL_CAPACITY);
    string_builder_append(&builder, STAR);
    if (year[0] != '\0') {
        string_builder_append_char(&builder, ' ');
        string_builder_append(&builder, year);
    }
}

static void describe_spoken(const BrowseScreen *browse, BrowseItem item, char *detail)
{
    const SpokenStore *spoken = browse->pool->config.spoken;
    if (browse->shelf == SPOKEN_NONE || spoken == NULL) {
        return;
    }
    SpokenRow row = {
        .shelf = browse->shelf, .item = item, .detail = detail, .capacity = BROWSE_DETAIL_CAPACITY};
    spoken_store_describe(spoken, row);
}

static void load_row(BrowseScreen *browse, BrowseRows *rows, int row, int index)
{
    BrowseText text = {rows->labels[row], BROWSE_LABEL_CAPACITY, rows->details[row],
                       BROWSE_DETAIL_CAPACITY};
    BrowseItem item;
    rows->details[row][0] = '\0';
    rows->opens[row] = false;
    if (!browse_screen_item(browse, index, &item) ||
        !browse_item_text(browse->pool->config.library, browse->query, item, text)) {
        rows->labels[row][0] = '\0';
        rows->details[row][0] = '\0';
        return;
    }
    rows->opens[row] = item.kind != BROWSE_ITEM_TRACK;
    if (item.kind == BROWSE_ITEM_FOLDER) {
        browse_drive_label(rows->labels[row], BROWSE_LABEL_CAPACITY);
    }
    if (is_favorite(browse, item)) {
        mark_favorite(rows->details[row]);
    }
    describe_spoken(browse, item, rows->details[row]);
}

static void refresh_rows(BrowseScreen *browse)
{
    BrowsePool *pool = browse->pool;
    int top = browse->list.top;
    BrowseRows *rows = browse_rows_find(pool, browse->level);
    if (rows != NULL && rows->first == top) {
        return;
    }
    if (rows == NULL) {
        rows = least_recent_rows(pool);
    }
    rows->used = ++pool->row_uses;
    rows->level = BROWSE_NO_LEVEL;
    int count = min_of(min_of(browse->list.visible_rows, BROWSE_ROWS), (int)browse->count - top);
    for (int row = 0; row < count; row++) {
        load_row(browse, rows, row, top + row);
    }
    rows->level = browse->level;
    rows->first = top;
    rows->count = count;
}

bool browse_genre_view_item(const BrowseScreen *browse, int index, BrowseItem *item)
{
    BrowsePool *pool = browse->pool;
    const BrowseGenreCursor start = {.scan = {.service = hal_audio_service}, .position = -1};
    if (index < 0 || (uint32_t)index >= browse->count) {
        return false;
    }
    if (pool->scanned_query.genre_plus_one != browse->query.genre_plus_one ||
        pool->scanned_query.kind != browse->query.kind ||
        pool->scanned_query.subject != browse->query.subject) {
        pool->scanned_query = browse->query;
        pool->genre_mark = start;
        pool->genre = start;
    }
    if (index < pool->genre.position) {
        pool->genre = pool->genre_mark.position <= index ? pool->genre_mark : start;
    }
    while (pool->genre.position < index) {
        if (!browse_genre_next(pool->config.library, browse->query, &pool->genre.scan,
                               &pool->genre.item)) {
            return false;
        }
        if (++pool->genre.position == index - BROWSE_GENRE_MARK_LAG) {
            pool->genre_mark = pool->genre;
        }
    }
    *item = pool->genre.item;
    return true;
}

static void enter_rows(BrowseScreen *browse)
{
    browse_forget_rows(browse);
    if (!browse->favorites_only && !browse->shelf_root) {
        browse_title(browse->pool->config.library, browse->query, browse->title,
                     sizeof browse->title);
    }
    if (browse->favorites_only) {
        browse_collect_favorites(browse);
    } else if (browse_genre_list(browse->query)) {
        browse->pool->scanned_query.genre_plus_one = 0;
        browse->count =
            browse_genre_list_count(browse->pool->config.library, browse->query, hal_audio_service);
    } else if (!browse->shelf_root) {
        browse->count = browse_count(browse->pool->config.library, browse->query);
    }
    const Theme *theme = browse->pool->config.theme;
    Rect content = theme_content_area(theme);
#if BOARD_INPUT_HAS_WHEEL
    content = footer_hints_back_list(NULL, theme, content);
#endif
    int rows = content.height / list_view_row_height(&browse->list);
    int capacity = theme->metrics.text_size == TEXT_SIZE_SMALL ? BROWSE_ROWS : THEME_MAX_ROWS;
    list_view_fit_rows(&browse->list, min_of(rows, capacity));
    browse->screen.fast_list = browse->count > (uint32_t)browse->list.visible_rows;
    list_view_select(&browse->list, browse->list.selected, browse->now_ms);
}

void browse_update_rows(BrowseScreen *browse, bool entering)
{
    if (entering) {
        enter_rows(browse);
    }
    browse->screen.redraw |= list_view_section_ended(&browse->list, browse->now_ms);
    refresh_rows(browse);
}

static const char *empty_message(const BrowseScreen *browse)
{
    if (browse->favorites_only) {
        return i18n_text(STR_NO_FAVORITES_HINT);
    }
    if (browse->shelf_root) {
        return i18n_text(browse->shelf == SPOKEN_PODCAST ? STR_NO_SHOWS_HINT : STR_NO_BOOKS_HINT);
    }
    return i18n_text(browse->pool->config.library->sections[LIBRARY_TRACKS].count == 0
                         ? STR_NO_LIBRARY_HINT
                         : STR_NOTHING_HERE);
}

void browse_draw_rows(const BrowseScreen *browse, Canvas *canvas)
{
    const Theme *theme = browse->pool->config.theme;
    Rect content = theme_content_area(theme);
    header_draw(canvas, theme, browse->title);
    if (browse->count == 0) {
        message_draw_panel(canvas, theme, content, empty_message(browse));
        return;
    }
#if BOARD_INPUT_HAS_WHEEL
    content = footer_hints_back_list(canvas, theme, content);
#endif
    list_view_draw(&browse->list, canvas, content, browse->now_ms);
}

static ScreenAction play_track(BrowseScreen *browse, int index, BrowseItem item)
{
    const BrowsePoolConfig *config = &browse->pool->config;
    PlayerStatus status = player_status(config->player);
    if (status.has_track && status.state != PLAYER_IDLE && status.track == item.index) {
        if (status.state == PLAYER_PAUSED) {
            player_toggle_pause(config->player);
        }
        return screen_action_push(config->now_playing);
    }
    if (browse->shelf_root) {
        BrowseQuery source = browse_root_query(BROWSE_SINGLE_TRACK);
        source.subject = item.index;
        return browse_start_list(browse, source, 0);
    }
    return browse_start_list(browse, browse->query, (uint32_t)index);
}

static ScreenAction play_folder(BrowseScreen *browse, BrowseItem item)
{
    BrowsePoolConfig *config = &browse->pool->config;
    BrowseQuery tree;
    if (!browse_child(browse->query, item, &tree)) {
        return screen_action_none();
    }
    tree.kind = BROWSE_FOLDER_TREE;
    uint32_t count = browse_count(config->library, tree);
    if (count == 0) {
        if (config->toast != NULL) {
            toast_show(config->toast, i18n_text(STR_NO_SONGS_IN_FOLDER), browse->now_ms);
        }
        return screen_action_none();
    }
    bool shuffled = player_status(config->player).shuffle == SHUFFLE_SONGS;
    return browse_start_list(browse, tree, shuffled ? hal_clock_microseconds() % count : 0);
}

ScreenAction browse_play_item(BrowseScreen *browse, int index, BrowseItem item)
{
    return item.kind == BROWSE_ITEM_TRACK ? play_track(browse, index, item)
                                          : play_folder(browse, item);
}
