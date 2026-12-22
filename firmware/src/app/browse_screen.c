#include "browse_screen.h"

#include <stdbool.h>
#include <stddef.h>

#include "core/i18n.h"
#include "core/string_builder.h"
#include "favorite_playlist.h"
#include "hal/audio.h"
#include "hal/clock.h"
#if defined(ECHO_DEVICE_OVERLAYS)
#include "hal/system.h"
#include "modules/modules.h"
#endif
#include "settings/settings.h"
#include "ui/label.h"
#include "ui/list_navigation.h"

BrowseRows *browse_rows_find(BrowsePool *pool, int level)
{
    for (int slot = 0; slot < BROWSE_ROW_CACHES; slot++) {
        if (pool->rows[slot].level == level) {
            return &pool->rows[slot];
        }
    }
    return NULL;
}

static const BrowseRows *cached_rows(const BrowseScreen *browse)
{
    return browse_rows_find(browse->pool, browse->level);
}

void browse_forget_rows(BrowseScreen *browse)
{
    BrowseRows *rows = browse_rows_find(browse->pool, browse->level);
    if (rows != NULL) {
        rows->level = BROWSE_NO_LEVEL;
    }
}

static uint32_t source_position(const BrowseScreen *browse, int index)
{
    return browse->favorites_only ? browse->pool->favorite_albums[index] : (uint32_t)index;
}

#if defined(ECHO_DEVICE_OVERLAYS)
static const PlayingModuleEntry *browse_module(void);
#endif

bool browse_screen_item(const BrowseScreen *browse, int index, BrowseItem *item)
{
    if (browse_genre_list(browse->query)) {
#if defined(ECHO_DEVICE_OVERLAYS)
        const PlayingModuleEntry *entry = browse_module();
        return entry != NULL && entry->genre_item(browse, index, item);
#else
        return browse_genre_view_item(browse, index, item);
#endif
    }
    if (browse->shelf_root) {
        return spoken_shelf_item(browse->pool->config.library, &browse->pool->shelf_cursor,
                                 (uint32_t)index, item);
    }
    return browse_item(browse->pool->config.library, browse->query, source_position(browse, index),
                       item);
}

#if defined(ECHO_DEVICE_OVERLAYS)
static const PlayingModuleEntry *browse_module(void)
{
    const PlayingModuleEntry *entry = hal_system_loaded_module();
    if (entry != NULL && (entry->module.magic == SCREEN_MODULE_MAGIC(SCREEN_MODULE_PLAYING) ||
                          entry->module.magic == SCREEN_MODULE_MAGIC(SCREEN_MODULE_STAGE))) {
        return entry;
    }
    return NULL;
}
#endif

static void update_rows(BrowseScreen *browse, bool entering)
{
#if defined(ECHO_DEVICE_OVERLAYS)
    const PlayingModuleEntry *entry = browse_module();
    if (entry != NULL) {
        entry->update_browse_rows(browse, entering);
    }
#else
    browse_update_rows(browse, entering);
#endif
}

static const char *cached_text(const BrowseScreen *browse, int index, bool detail)
{
    const BrowseRows *rows = cached_rows(browse);
    int row = rows != NULL ? index - rows->first : -1;
    if (rows == NULL || row < 0 || row >= rows->count) {
        return "";
    }
    return detail ? rows->details[row] : rows->labels[row];
}

static int row_count(const void *context)
{
    const BrowseScreen *browse = context;
    return (int)browse->count;
}

static const char *row_label(const void *context, int index)
{
    return cached_text(context, index, false);
}

static const char *row_detail(const void *context, int index)
{
    const char *detail = cached_text(context, index, true);
    return detail[0] != '\0' ? detail : NULL;
}

static bool row_opens(const void *context, int index)
{
    const BrowseRows *rows = cached_rows(context);
    int row = rows != NULL ? index - rows->first : -1;
    return rows != NULL && row >= 0 && row < rows->count && rows->opens[row];
}

static int row_section(const void *context, int index)
{
    const BrowseScreen *browse = context;
    return browse->pool->config.section(browse, index);
}

static ListSections row_sections(const void *context, int index)
{
    const BrowseScreen *browse = context;
    return browse->pool->config.sections(browse, index);
}

ScreenAction browse_start_list(BrowseScreen *browse, BrowseQuery source, uint32_t position)
{
    BrowsePoolConfig *config = &browse->pool->config;
    BrowseQuery played = browse_play_source(config->library, source, &position);
    PlayerListStart start = {.source = played,
                             .position = position,
                             .seed = hal_clock_microseconds(),
                             .in_order = browse->shelf != SPOKEN_NONE};
    if (!player_play_from(config->player, start)) {
        return screen_action_none();
    }
    return screen_action_push(config->now_playing);
}

static ScreenAction play_item(BrowseScreen *browse, int index, BrowseItem item)
{
#if defined(ECHO_DEVICE_OVERLAYS)
    const PlayingModuleEntry *entry = browse_module();
    return entry != NULL ? entry->play_browse_item(browse, index, item) : screen_action_none();
#else
    return browse_play_item(browse, index, item);
#endif
}

static ScreenAction open_child(BrowseScreen *browse, BrowseItem item)
{
    const BrowsePoolConfig *config = &browse->pool->config;
    BrowseQuery child;
    if (!browse_child(browse->query, item, &child)) {
        return screen_action_none();
    }
    Screen *next =
        config->artist != NULL ? config->artist(config->tools_context, browse, child) : NULL;
    if (next != NULL) {
        return screen_action_push(next);
    }
    next = browse_pool_open(browse->pool, browse->level + 1, child);
    if (next == NULL) {
        return screen_action_none();
    }
    browse->pool->screens[browse->level + 1].shelf = browse->shelf;
    return screen_action_push(next);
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
        return open_child(browse, item);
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

static bool resumes_books(const BrowseScreen *browse, BrowseItem item)
{
    return browse->shelf == SPOKEN_AUDIOBOOK && item.kind == BROWSE_ITEM_FOLDER;
}

static ScreenAction select_row(void *context, int index)
{
    BrowseScreen *browse = context;
    BrowseItem item;
    if (!browse_screen_item(browse, index, &item)) {
        return screen_action_none();
    }
    if (item.kind == BROWSE_ITEM_TRACK) {
        return play_item(browse, index, item);
    }
    if (resumes_books(browse, item)) {
        return resume_book(browse, item);
    }
    return open_child(browse, item);
}

static void keep_audio_fed(void *context)
{
    (void)context;
    hal_audio_service();
}

static void refresh_favorites(BrowsePool *pool)
{
    const FavoritesStore *store = pool->config.favorites;
    if (pool->favorites_collected && pool->favorites_revision == store->revision) {
        return;
    }
    FavoritesCollector collector = {.albums = pool->favorite_albums,
                                    .capacity = FAVORITES_CAPACITY,
                                    .between_albums = keep_audio_fed};
    pool->favorite_count = favorites_collect(&store->favorites, pool->config.library, collector);
    pool->favorites_revision = store->revision;
    pool->favorites_collected = true;
}

void browse_collect_favorites(BrowseScreen *browse)
{
    refresh_favorites(browse->pool);
    browse->count = browse->pool->favorite_count;
    list_view_select(&browse->list, browse->list.selected, browse->now_ms);
}

static ScreenAction toggle_favorite(void *context, int index)
{
    BrowseScreen *browse = context;
    BrowsePoolConfig *config = &browse->pool->config;
    BrowseItem item;
    if (config->favorites == NULL || !browse_screen_item(browse, index, &item) ||
        item.kind != BROWSE_ITEM_ALBUM) {
        return screen_action_none();
    }
    FavoriteResult result = favorites_store_toggle_album(config->favorites, item.index);
    if (config->toast != NULL) {
        toast_show(config->toast, favorites_store_message(result), browse->now_ms);
    }
    browse_forget_rows(browse);
    if (browse->favorites_only) {
        browse_collect_favorites(browse);
    }
    return screen_action_none();
}

StringId browse_up_next_message(PlayerUpNextResult result, bool next)
{
    static const uint16_t MESSAGES[] = {
        [PLAYER_UP_NEXT_ADDED] = STR_ADDED_TO_UP_NEXT,
        [PLAYER_UP_NEXT_STARTED] = STR_PLAYING,
        [PLAYER_UP_NEXT_FULL] = STR_UP_NEXT_FULL,
        [PLAYER_UP_NEXT_SAVE_FAILED] = STR_QUEUE_SAVE_FAILED,
        [PLAYER_UP_NEXT_CHANGED] = STR_QUEUE_CHANGED,
        [PLAYER_UP_NEXT_TAPE] = STR_TAPE_QUEUE_LOCKED,
        [PLAYER_UP_NEXT_DISC] = STR_DISC_QUEUE_LOCKED,
        [PLAYER_UP_NEXT_FAILED] = STR_SONG_FAILED,
        [PLAYER_UP_NEXT_WORKING] = STR_PREPARING_STORAGE,
    };
    return next && result == PLAYER_UP_NEXT_ADDED ? STR_PLAYING_NEXT : (StringId)MESSAGES[result];
}

__attribute__((noinline)) static ScreenAction queue_song(BrowsePool *pool, bool next)
{
    SongActions *actions = &pool->song_actions;
    Player *player = pool->config.player;
    PlayerUpNextResult result = next ? player_play_next(player, actions->track)
                                     : player_add_to_up_next(player, actions->track);
    if (pool->config.toast != NULL) {
        toast_show(pool->config.toast, i18n_text(browse_up_next_message(result, next)),
                   actions->menu.now_ms);
    }
    return screen_action_pop();
}

ScreenAction browse_song_play_next(void *context)
{
    return queue_song(context, true);
}

ScreenAction browse_song_add_to_up_next(void *context)
{
    return queue_song(context, false);
}

ScreenAction browse_song_add_to_favorites(void *context)
{
    BrowsePool *pool = context;
    if (pool->config.manage != NULL) {
        (void)pool->config.manage(pool->config.tools_context, pool->song_actions.track,
                                  SONG_MANAGE_FAVORITE);
    }
    return screen_action_pop();
}

ScreenAction browse_song_add_to_tape(void *context)
{
    BrowsePool *pool = context;
    Screen *screen =
        pool->config.manage(pool->config.tools_context, pool->song_actions.track, SONG_MANAGE_TAPE);
    return screen != NULL ? screen_action_push(screen) : screen_action_none();
}

ScreenAction browse_song_open_info(void *context)
{
    BrowsePool *pool = context;
    Screen *screen = pool->config.info(pool->config.tools_context, pool->song_actions.track);
    return screen != NULL ? screen_action_push(screen) : screen_action_none();
}

ScreenAction browse_song_open_tags(void *context)
{
    BrowsePool *pool = context;
    Screen *screen = pool->config.tags(pool->config.tools_context, pool->song_actions.track);
    return screen != NULL ? screen_action_push(screen) : screen_action_none();
}

ScreenAction browse_song_manage(void *context)
{
    BrowsePool *pool = context;
    SongActions *actions = &pool->song_actions;
    int choice = actions->menu.list.selected + 2 - actions->menu.config.item_count;
    Screen *screen =
        pool->config.manage(pool->config.tools_context, actions->track, (SongManage)choice);
    return screen != NULL ? screen_action_replace(screen) : screen_action_pop();
}

const char *browse_song_keep_file(const void *context)
{
    (void)context;
    return i18n_text(STR_KEEP_FILE);
}

const char *browse_song_erase_from_storage(const void *context)
{
    (void)context;
    return i18n_text(STR_ERASE_FROM_STORAGE);
}

static ScreenAction open_song_actions(BrowseScreen *browse, int index, uint16_t track)
{
    BrowsePool *pool = browse->pool;
    Screen *screen = pool->config.song_actions != NULL
                         ? pool->config.song_actions(browse, track, row_label(browse, index))
                         : NULL;
    return screen != NULL ? screen_action_push(screen) : screen_action_none();
}

static ScreenAction hold_row(void *context, int index)
{
    BrowseScreen *browse = context;
    BrowseItem item;
    if (!browse_screen_item(browse, index, &item)) {
        return screen_action_none();
    }
    if (browse->pool->config.player != NULL && item.kind == BROWSE_ITEM_TRACK) {
        return open_song_actions(browse, index, item.index);
    }
    if (browse->shelf != SPOKEN_NONE && item.kind == BROWSE_ITEM_FOLDER) {
        return open_child(browse, item);
    }
    if (browse->pool->config.player != NULL && item.kind == BROWSE_ITEM_FOLDER) {
        return play_item(browse, index, item);
    }
    if (item.kind == BROWSE_ITEM_GROUP && browse->pool->config.play_group != NULL) {
        Screen *screen =
            browse->pool->config.play_group(browse->pool->config.tools_context, browse);
        return screen != NULL ? screen_action_push(screen) : screen_action_none();
    }
    return toggle_favorite(context, index);
}

static ScreenAction handle_key(void *context, KeyEvent event, uint32_t now_ms)
{
    BrowseScreen *browse = context;
    browse->now_ms = now_ms;
    if (event.key == KEY_MENU &&
        (BOARD_INPUT_HAS_WHEEL || event.gesture == KEY_GESTURE_LONG_PRESS) &&
        browse->pool->config.options != NULL) {
        Screen *screen = browse->pool->config.options(browse->pool->config.tools_context, browse);
        return screen != NULL ? screen_action_push(screen) : screen_action_none();
    }
    ListSelection selection = {.select = select_row, .hold = hold_row, .context = browse};
    return list_navigation_handle(&browse->list, event, now_ms, selection);
}

static void enter(void *context, uint32_t now_ms)
{
    BrowseScreen *browse = context;
    browse->now_ms = now_ms;
    update_rows(browse, true);
}

static void update(void *context, uint32_t now_ms)
{
    BrowseScreen *browse = context;
    browse->now_ms = now_ms;
    update_rows(browse, false);
}

static void draw(void *context, Canvas *canvas)
{
#if defined(ECHO_DEVICE_OVERLAYS)
    const PlayingModuleEntry *entry = browse_module();
    if (entry != NULL) {
        entry->draw_browse_rows(context, canvas);
    }
#else
    browse_draw_rows(context, canvas);
#endif
}

void browse_pool_init(BrowsePool *pool, BrowsePoolConfig config)
{
    pool->config = config;
    pool->row_uses = 0;
    pool->favorites_collected = false;
    for (int slot = 0; slot < BROWSE_ROW_CACHES; slot++) {
        pool->rows[slot] = (BrowseRows){.level = BROWSE_NO_LEVEL};
    }
}

Screen *browse_pool_open(BrowsePool *pool, int level, BrowseQuery query)
{
    if (level < 0 || level >= BROWSE_DEPTH) {
        return NULL;
    }
    BrowseScreen *browse = &pool->screens[level];
    browse->pool = pool;
    browse->level = level;
    browse->query = query;
    browse->favorites_only = false;
    browse->shelf = SPOKEN_NONE;
    browse->shelf_root = false;
    browse->count = browse_genre_list(query) ? 0 : browse_count(pool->config.library, query);
    browse->title[0] = '\0';
    browse->model = (ListModel){.context = browse,
                                .count = row_count,
                                .label = row_label,
                                .detail = row_detail,
                                .opens = row_opens,
                                .section = pool->config.section != NULL ? row_section : NULL,
                                .sections = pool->config.sections != NULL ? row_sections : NULL};
    list_view_init(&browse->list, &browse->model, pool->config.theme, 0);
    browse->screen = (Screen){
        .title = browse->title,
        .context = browse,
        .enter = enter,
        .handle_key = handle_key,
        .update = update,
        .draw = draw,
        .rests = true,
        .keys = BOARD_INPUT_HAS_WHEEL && pool->config.options != NULL ? SCREEN_KEYS_ALL
                                                                      : SCREEN_KEYS_SHARED,
    };
    return &browse->screen;
}

Screen *browse_pool_open_favorites(BrowsePool *pool, int level)
{
    if (pool->config.favorites == NULL) {
        return NULL;
    }
    Screen *screen = browse_pool_open(pool, level, browse_root_query(BROWSE_ALBUMS));
    if (screen == NULL) {
        return NULL;
    }
    BrowseScreen *browse = &pool->screens[level];
    StringBuilder title = string_builder_make(browse->title, sizeof browse->title);
    string_builder_append(&title, i18n_text(STR_FAVORITES));
    browse->favorites_only = true;
    browse_collect_favorites(browse);
    return screen;
}

static BrowseQuery shelf_query(const BrowsePool *pool, SpokenKind shelf, bool *found)
{
    uint16_t folder = 0;
    BrowseQuery query = browse_root_query(BROWSE_FOLDER);
    *found = spoken_shelf_folder(pool->config.library, shelf, &folder);
    if (*found) {
        BrowseItem item = {.kind = BROWSE_ITEM_FOLDER, .index = folder};
        browse_child(query, item, &query);
    }
    return query;
}

Screen *browse_pool_open_shelf(BrowsePool *pool, int level, SpokenKind shelf)
{
    bool found = false;
    Screen *screen = browse_pool_open(pool, level, shelf_query(pool, shelf, &found));
    if (screen == NULL) {
        return NULL;
    }
    BrowseScreen *browse = &pool->screens[level];
    StringBuilder title = string_builder_make(browse->title, sizeof browse->title);
    string_builder_append(&title,
                          i18n_text(shelf == SPOKEN_PODCAST ? STR_PODCASTS : STR_AUDIOBOOKS));
    browse->shelf = shelf;
    browse->shelf_root = true;
    spoken_shelf_init(&pool->shelf_cursor, shelf, keep_audio_fed, NULL);
    browse->count = spoken_shelf_count(pool->config.library, &pool->shelf_cursor);
    return screen;
}
