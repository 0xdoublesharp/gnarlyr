#pragma once

#include <stdint.h>

#include "core/i18n.h"
#include "favorites_store.h"
#include "library/favorites.h"
#include "library/library_browse.h"
#include "playback/spoken_shelf.h"
#include "player.h"
#include "settings/settings.h"
#include "spoken_store.h"
#include "ui/list_view.h"
#include "ui/menu_screen.h"
#include "ui/screen.h"
#include "ui/theme.h"
#include "ui/toast.h"

enum {
    BROWSE_NO_LEVEL = -1,
    BROWSE_DEPTH = 6,
    BROWSE_ROWS = 14,
    BROWSE_ROW_CACHES = 2,
    BROWSE_LABEL_CAPACITY = 128,
    BROWSE_DETAIL_CAPACITY = 32,
    BROWSE_TITLE_CAPACITY = 96,
    SONG_ACTION_FAVORITE = 2,
    SONG_ACTION_FOLDER = 5,
    SONG_ACTION_ROWS = 9,
    SONG_ACTION_WHEEL_ROWS = 3 * BOARD_INPUT_HAS_WHEEL,
    SONG_ACTION_EXTRA_ROWS = BOARD_INPUT_HAS_WHEEL ? SONG_ACTION_WHEEL_ROWS : 1,
    SONG_ACTION_COUNT = SONG_ACTION_ROWS + SONG_ACTION_EXTRA_ROWS
};

typedef enum SongManage {
    SONG_MANAGE_FOLDER = SONG_ACTION_FOLDER + 2 - SONG_ACTION_ROWS,
    SONG_MANAGE_HIDE = 0,
    SONG_MANAGE_ASK,
    SONG_MANAGE_DELETE,
    SONG_MANAGE_TAPE,
    SONG_MANAGE_FAVORITE
} SongManage;

typedef struct BrowseRows {
    int level;
    uint32_t used;
    int first;
    int count;
    char labels[BROWSE_ROWS][BROWSE_LABEL_CAPACITY];
    char details[BROWSE_ROWS][BROWSE_DETAIL_CAPACITY];
    bool opens[BROWSE_ROWS];
} BrowseRows;

typedef struct BrowsePool BrowsePool;

typedef struct BrowseScreen {
    Screen screen;
    BrowsePool *pool;
    int level;
    BrowseQuery query;
    uint32_t count;
    bool favorites_only;
    SpokenKind shelf;
    bool shelf_root;
    char title[BROWSE_TITLE_CAPACITY];
    ListModel model;
    ListView list;
    uint32_t now_ms;
} BrowseScreen;

typedef struct BrowsePoolConfig {
    const Library *library;
    const Theme *theme;
    const Settings *settings;
    Player *player;
    Screen *now_playing;
    FavoritesStore *favorites;
    Toast *toast;
    SpokenStore *spoken;
    Screen *(*options)(void *context, BrowseScreen *browse);
    Screen *(*info)(void *context, uint16_t track);
    Screen *(*tags)(void *context, uint16_t track);
    Screen *(*play_group)(void *context, BrowseScreen *browse);
    int (*section)(const BrowseScreen *browse, int index);
    ListSections (*sections)(const BrowseScreen *browse, int index);
    Screen *(*artist)(void *context, BrowseScreen *browse, BrowseQuery albums);
    void *tools_context;
    Screen *(*manage)(void *context, uint16_t track, SongManage manage);
    Screen *(*song_actions)(BrowseScreen *browse, uint16_t track, const char *name);
} BrowsePoolConfig;

typedef struct SongActions {
    MenuScreen menu;
    MenuItem items[SONG_ACTION_COUNT];
    uint16_t track;
    bool remove_favorite;
    char title[BROWSE_LABEL_CAPACITY];
} SongActions;

typedef struct BrowseGenreCursor {
    BrowseGenreScan scan;
    BrowseItem item;
    int position;
} BrowseGenreCursor;

struct BrowsePool {
    BrowsePoolConfig config;
    BrowseRows rows[BROWSE_ROW_CACHES];
    uint32_t row_uses;
    BrowseGenreCursor genre;
    BrowseGenreCursor genre_mark;
    BrowseQuery scanned_query;
    SpokenShelf shelf_cursor;
    BrowseScreen screens[BROWSE_DEPTH];
    uint16_t favorite_albums[FAVORITES_CAPACITY];
    uint16_t favorite_count;
    bool favorites_collected;
    uint32_t favorites_revision;
    SongActions song_actions;
};

void browse_pool_init(BrowsePool *pool, BrowsePoolConfig config);
BrowseRows *browse_rows_find(BrowsePool *pool, int level);
bool browse_screen_item(const BrowseScreen *browse, int index, BrowseItem *item);
void browse_forget_rows(BrowseScreen *browse);
void browse_collect_favorites(BrowseScreen *browse);
StringId browse_up_next_message(PlayerUpNextResult result, bool next);
bool browse_genre_view_item(const BrowseScreen *browse, int index, BrowseItem *item);
void browse_update_rows(BrowseScreen *browse, bool entering);
void browse_draw_rows(const BrowseScreen *browse, Canvas *canvas);
ScreenAction browse_start_list(BrowseScreen *browse, BrowseQuery source, uint32_t position);
ScreenAction browse_open_child(BrowseScreen *browse, BrowseItem item);
ScreenAction browse_play_item(BrowseScreen *browse, int index, BrowseItem item);
Screen *browse_pool_open(BrowsePool *pool, int level, BrowseQuery query);
Screen *browse_pool_open_favorites(BrowsePool *pool, int level);
Screen *browse_pool_open_shelf(BrowsePool *pool, int level, SpokenKind shelf);
void browse_offer_favorite_removal(BrowsePool *pool);
void browse_offer_skipping(BrowsePool *pool);
void browse_offer_folder(BrowsePool *pool);
void browse_offer_leaving(BrowsePool *pool, Screen *below, Screen *quick_settings, Screen *lyrics);
Screen *browse_track_actions(BrowseScreen *browse, uint16_t track, const char *name);
Screen *browse_pool_song_actions(BrowsePool *pool, uint16_t track, const char *name,
                                 uint32_t now_ms);
ScreenAction browse_song_play_next(void *context);
ScreenAction browse_song_add_to_up_next(void *context);
ScreenAction browse_song_add_to_favorites(void *context);
ScreenAction browse_song_add_to_tape(void *context);
ScreenAction browse_song_open_info(void *context);
ScreenAction browse_song_open_tags(void *context);
ScreenAction browse_song_manage(void *context);
const char *browse_song_keep_file(const void *context);
const char *browse_song_erase_from_storage(const void *context);
