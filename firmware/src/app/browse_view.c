#include "browse_screen.h"

#include <stddef.h>

#include "core/deadline.h"
#include "core/i18n.h"
#include "core/string_builder.h"
#include "library/library_names.h"
#include "settings/settings.h"
#include "ui/header.h"
#include "ui/label.h"
#include "ui/marquee.h"
#include "ui/message_screen.h"

static const char STAR[] = "\xE2\x98\x85";

enum {
    BROWSE_GENRE_MARK_LAG = 8,
    BROWSE_ARTIST_CAPACITY = 64,
    TRACK_GAP = 2,
    TRACK_LIFT = 3,
    FOCUS_BAR = 2
};

typedef struct SongArtists {
    const BrowseScreen *owner;
    int first;
    int count;
    char artists[BROWSE_ROWS][BROWSE_ARTIST_CAPACITY];
} SongArtists;

static SongArtists song_artists;

static int min_of(int first, int second)
{
    return first < second ? first : second;
}

static bool folder_titles_shown(const BrowseScreen *browse)
{
    const Settings *settings = browse->pool->config.settings;
    return browse->query.kind == BROWSE_FOLDER && settings != NULL && settings->folder_titles;
}

static bool song_artists_shown(const BrowseScreen *browse)
{
    const Settings *settings = browse->pool->config.settings;
    return settings != NULL && settings->song_list_artists &&
           (browse->query.kind == BROWSE_ALL_SONGS || browse->query.kind == BROWSE_PLAYLIST_TRACKS);
}

static int track_row_height(const Theme *theme)
{
    int pad = BOARD_COMPACT_DISPLAY && !theme_is_portrait(theme) ? -TRACK_LIFT : TRACK_GAP;
    return theme->metrics.row_height + font_line_height(theme->fonts.small) + pad;
}

static void load_folder_title(const Library *library, uint16_t track_index, char *label,
                              size_t capacity)
{
    LibraryTrack track;
    char title[BROWSE_LABEL_CAPACITY];
    if (!library_read_track(library, track_index, &track) || track.start_ms != 0 ||
        track.end_ms != 0 || !library_read_string(library, track.title, title, sizeof title) ||
        title[0] == '\0') {
        return;
    }
    StringBuilder builder = string_builder_make(label, capacity);
    string_builder_append(&builder, title);
}

static void load_artist(const Library *library, uint16_t track_index, char *artist, size_t capacity)
{
    LibraryTrack track;
    LibraryGroup group;
    artist[0] = '\0';
    if (library_read_track(library, track_index, &track) &&
        library_read_group(library, LIBRARY_ARTISTS, track.artist, &group)) {
        (void)library_shown_name(library, group.name, artist, capacity);
    }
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

static void load_row(BrowseScreen *browse, BrowseRows *rows, SongArtists *artists, int row,
                     int index)
{
    const Library *library = browse->pool->config.library;
    BrowseText text = {rows->labels[row], BROWSE_LABEL_CAPACITY, rows->details[row],
                       BROWSE_DETAIL_CAPACITY};
    BrowseItem item;
    rows->details[row][0] = '\0';
    rows->opens[row] = false;
    if (artists != NULL) {
        artists->artists[row][0] = '\0';
    }
    if (!browse_screen_item(browse, index, &item) ||
        !browse_item_text(library, browse->query, item, text)) {
        rows->labels[row][0] = '\0';
        rows->details[row][0] = '\0';
        return;
    }
    rows->opens[row] = item.kind != BROWSE_ITEM_TRACK;
    if (item.kind == BROWSE_ITEM_TRACK && folder_titles_shown(browse)) {
        load_folder_title(library, item.index, rows->labels[row], BROWSE_LABEL_CAPACITY);
    }
    if (item.kind == BROWSE_ITEM_TRACK && artists != NULL) {
        load_artist(library, item.index, artists->artists[row], BROWSE_ARTIST_CAPACITY);
    }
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
    SongArtists *artists = song_artists_shown(browse) ? &song_artists : NULL;
    bool artists_ready = artists == NULL || (artists->owner == browse && artists->first == top);
    BrowseRows *rows = browse_rows_find(pool, browse->level);
    if (rows != NULL && rows->first == top && artists_ready) {
        return;
    }
    if (rows == NULL) {
        rows = least_recent_rows(pool);
    }
    rows->used = ++pool->row_uses;
    rows->level = BROWSE_NO_LEVEL;
    int count = min_of(min_of(browse->list.visible_rows, BROWSE_ROWS), (int)browse->count - top);
    for (int row = 0; row < count; row++) {
        load_row(browse, rows, artists, row, top + row);
    }
    rows->level = browse->level;
    rows->first = top;
    rows->count = count;
    if (artists != NULL) {
        artists->owner = browse;
        artists->first = top;
        artists->count = count;
    }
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
    if (song_artists.owner == browse) {
        song_artists.owner = NULL;
    }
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
    int row_height =
        song_artists_shown(browse) ? track_row_height(theme) : list_view_row_height(&browse->list);
    int rows = theme_content_area(theme).height / row_height;
    int capacity = theme->metrics.text_size == TEXT_SIZE_SMALL ? BROWSE_ROWS : THEME_MAX_ROWS;
    list_view_fit_rows(&browse->list, min_of(rows > 0 ? rows : 1, capacity));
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
        return i18n_text(BOARD_INPUT_HAS_WHEEL ? STR_NO_FAVORITES_CENTER_HINT
                                               : STR_NO_FAVORITES_HINT);
    }
    if (browse->shelf_root) {
        return i18n_text(browse->shelf == SPOKEN_PODCAST ? STR_NO_SHOWS_HINT : STR_NO_BOOKS_HINT);
    }
    return i18n_text(browse->pool->config.library->sections[LIBRARY_TRACKS].count == 0
                         ? STR_NO_LIBRARY_HINT
                         : STR_NOTHING_HERE);
}

static const char *artist_for_row(const BrowseScreen *browse, int index, char *fallback,
                                  size_t capacity)
{
    int row = song_artists.owner == browse ? index - song_artists.first : -1;
    if (row >= 0 && row < song_artists.count) {
        return song_artists.artists[row];
    }
    BrowseItem item;
    fallback[0] = '\0';
    if (browse_screen_item(browse, index, &item) && item.kind == BROWSE_ITEM_TRACK) {
        load_artist(browse->pool->config.library, item.index, fallback, capacity);
    }
    return fallback;
}

static void draw_section_popup(const ListView *view, Canvas *canvas, Rect area, uint32_t now_ms)
{
    if (view->model->section == NULL ||
        view->model->count(view->model->context) <= view->visible_rows ||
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
    int scale = side / (font_line_height(style.font) + 4);
    const char *label = list_section_label(view->section);
    text_draw_glyph_scaled(canvas, style, inner, (uint32_t)(unsigned char)label[0],
                           scale > 1 ? scale : 1);
}

static void draw_artist_row(const BrowseScreen *browse, Canvas *canvas, int index, Rect row)
{
    const Theme *theme = browse->pool->config.theme;
    const ListView *list = &browse->list;
    bool selected = list_view_row_selected(list, index);
    if (selected) {
        canvas_fill_rect(canvas, row, theme_selection_fill(theme));
        if (!theme->solid_selection) {
            int bar_x = i18n_is_rtl() ? row.x + row.width - FOCUS_BAR : row.x;
            canvas_fill_rect(canvas, (Rect){bar_x, row.y, FOCUS_BAR, row.height},
                             theme->colors.accent);
        }
    }
    Rect title = {row.x, row.y, row.width, theme->metrics.row_height};
    list_view_draw_row(list, canvas, index, title, browse->now_ms);
    char fallback[BROWSE_ARTIST_CAPACITY];
    const char *artist = artist_for_row(browse, index, fallback, sizeof fallback);
    if (artist[0] == '\0') {
        return;
    }
    TextStyle small = {theme->fonts.small,
                       selected ? theme->colors.selection_text : theme->colors.text_secondary,
                       false};
    int padding = theme->metrics.padding;
    int line = font_line_height(small.font);
    Label label = {
        {row.x + padding, row.y + title.height - TRACK_LIFT, row.width - 2 * padding, line},
        artist};
    list_view_draw_text(list, canvas, small, label, selected, browse->now_ms);
}

static void draw_artist_list(const BrowseScreen *browse, Canvas *canvas, Rect content)
{
    const Theme *theme = browse->pool->config.theme;
    const ListView *list = &browse->list;
    int count = (int)browse->count;
    theme_background_draw(theme, canvas, THEME_ART_LIST, content);
    Rect rows = content;
    if (count > list->visible_rows) {
        rows = list_view_row_area(list, content);
        list_view_draw_scrollbar(list, canvas, content, count - list->visible_rows);
    }
    int height = track_row_height(theme);
    for (int position = 0; position < list->visible_rows; position++) {
        int index = list->top + position;
        if (index >= count) {
            break;
        }
        Rect row = {rows.x, rows.y + position * height, rows.width, height};
        if (!rect_is_empty(rect_intersection(row, canvas->clip))) {
            draw_artist_row(browse, canvas, index, row);
        }
    }
    draw_section_popup(list, canvas, content, browse->now_ms);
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
    if (song_artists_shown(browse)) {
        draw_artist_list(browse, canvas, content);
        return;
    }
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

static bool playing_folder(const BrowseScreen *browse, uint16_t folder)
{
    PlayerStatus status = player_status(browse->pool->config.player);
    return status.has_track && status.state != PLAYER_IDLE &&
           spoken_folder_holds(browse->pool->config.library, folder, status.track);
}

static ScreenAction resume_book(BrowseScreen *browse, BrowseItem item)
{
    const BrowsePoolConfig *config = &browse->pool->config;
    LibraryFolder folder;
    BrowseQuery child;
    if (config->spoken == NULL || !library_read_folder(config->library, item.index, &folder) ||
        folder.track_count == 0 || !browse_child(browse->query, item, &child)) {
        return browse_open_child(browse, item);
    }
    if (playing_folder(browse, item.index)) {
        if (player_status(config->player).state == PLAYER_PAUSED) {
            player_toggle_pause(config->player);
        }
        return screen_action_push(config->now_playing);
    }
    uint16_t chapter = spoken_store_resume_chapter(config->spoken, item.index);
    return browse_start_list(browse, child, (uint32_t)folder.subfolder_count + chapter);
}

ScreenAction browse_play_item(BrowseScreen *browse, int index, BrowseItem item)
{
    if (item.kind == BROWSE_ITEM_TRACK) {
        return play_track(browse, index, item);
    }
    return browse->shelf == SPOKEN_AUDIOBOOK && item.kind == BROWSE_ITEM_FOLDER
               ? resume_book(browse, item)
               : screen_action_none();
}
