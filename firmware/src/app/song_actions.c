#include <stdbool.h>
#include <stddef.h>

#include "browse_screen.h"
#include "core/i18n.h"
#include "core/string_builder.h"
#include "favorite_playlist.h"
#include "hal/storage.h"

enum {
    ACTION_ALWAYS,
    ACTION_INFO,
    ACTION_TAGS,
    ACTION_MANAGE
};

typedef struct SongAction {
    StringId label;
    ScreenAction (*select)(void *context);
    uint8_t needs;
    bool opens;
    ListRowRole role;
    IconId icon;
    const char *(*value)(const void *context);
} SongAction;

static const SongAction SONG_ACTIONS[] = {
    {STR_PLAY_NEXT, browse_song_play_next, ACTION_ALWAYS, false, LIST_ROW_PLAIN, ICON_NEXT, NULL},
    {STR_ADD_TO_UP_NEXT, browse_song_add_to_up_next, ACTION_ALWAYS, false, LIST_ROW_PLAIN,
     ICON_QUEUE, NULL},
    [SONG_ACTION_FAVORITE] = {STR_ADD_TO_FAVORITE_PLAYLIST, browse_song_add_to_favorites,
                              ACTION_MANAGE, false, LIST_ROW_PLAIN, ICON_FAVORITE, NULL},
    {STR_TRACK_INFO, browse_song_open_info, ACTION_INFO, true, LIST_ROW_PLAIN, ICON_INFO, NULL},
    {STR_PERSONAL_TAGS, browse_song_open_tags, ACTION_TAGS, true, LIST_ROW_PLAIN, ICON_TAG, NULL},
    {STR_ADD_TO_TAPE, browse_song_add_to_tape, ACTION_MANAGE, true, LIST_ROW_PLAIN, ICON_MIXTAPE,
     NULL},
    {STR_HIDE_TRACK, browse_song_manage, ACTION_MANAGE, false, LIST_ROW_PLAIN, ICON_HIDE,
     browse_song_keep_file},
    {STR_DELETE_FILE_ASK, browse_song_manage, ACTION_MANAGE, false, LIST_ROW_DANGER_DIVIDED,
     ICON_DELETE, BOARD_COMPACT_DISPLAY ? NULL : browse_song_erase_from_storage},
};

Screen *browse_pool_song_actions(BrowsePool *pool, uint16_t track, const char *name,
                                 uint32_t now_ms)
{
    SongActions *actions = &pool->song_actions;
    actions->track = track;
    actions->remove_favorite = false;
    StringBuilder title = string_builder_make(actions->title, sizeof actions->title);
    string_builder_append(&title, name);
    const bool offered[] = {true, pool->config.info != NULL, pool->config.tags != NULL,
                            pool->config.manage != NULL};
    int count = 0;
    for (size_t index = 0; index < sizeof SONG_ACTIONS / sizeof SONG_ACTIONS[0]; index++) {
        const SongAction *action = &SONG_ACTIONS[index];
        if (offered[action->needs]) {
            actions->items[count++] = (MenuItem){.label = i18n_text(action->label),
                                                 .select = action->select,
                                                 .context = pool,
                                                 .opens = action->opens,
                                                 .role = (uint8_t)action->role,
                                                 .icon = (uint8_t)action->icon,
                                                 .value = action->value};
        }
    }
    MenuConfig config = {.title = actions->title,
                         .items = actions->items,
                         .item_count = count,
                         .theme = pool->config.theme};
    Screen *screen = menu_screen_init(&actions->menu, config);
    actions->menu.list.compact_portrait = true;
    actions->menu.now_ms = now_ms;
    return screen;
}

static ScreenAction skip_song(const BrowsePool *pool, Key key)
{
    Screen *playing = pool->config.now_playing;
    KeyEvent event = {.key = key, .chord = KEY_CHORD_PLAY};
    (void)playing->handle_key(playing->context, event, pool->song_actions.menu.now_ms);
    return screen_action_pop();
}

static ScreenAction next_song(void *context)
{
    return skip_song(context, KEY_VOLUME_UP);
}

static ScreenAction previous_song(void *context)
{
    return skip_song(context, KEY_VOLUME_DOWN);
}

void browse_offer_skipping(BrowsePool *pool)
{
    MenuItem *items = pool->song_actions.items;
    items[0].label = i18n_text(STR_BUTTON_NEXT);
    items[0].select = next_song;
    items[1].label = i18n_text(STR_BUTTON_PREVIOUS);
    items[1].select = previous_song;
    items[1].icon = ICON_PREVIOUS;
}

static MenuItem *repeat_action(BrowsePool *pool, int row)
{
    SongActions *actions = &pool->song_actions;
    for (int last = actions->menu.config.item_count++; last > row; last--) {
        actions->items[last] = actions->items[last - 1];
    }
    return &actions->items[row + 1];
}

void browse_offer_folder(BrowsePool *pool)
{
    const Library *library = pool->config.library;
    uint16_t track = pool->song_actions.track;
    LibraryTrack song;
    LibraryFolder folder;
    if (!library_hidden(library, track) && library_read_track(library, track, &song) &&
        library_read_folder(library, song.folder, &folder)) {
        MenuItem *item = repeat_action(pool, SONG_ACTION_FOLDER - 1);
        item->label = i18n_text(STR_SHOW_IN_FOLDER);
        item->select = browse_song_manage;
        item->icon = ICON_FOLDER;
    }
}

#if BOARD_INPUT_HAS_WHEEL
static ScreenAction leave_now_playing(void *context)
{
    return screen_action_push(context);
}

static ScreenAction replace_now_playing_menu(void *context)
{
    return context != NULL ? screen_action_replace(context) : screen_action_none();
}

static void insert_front(BrowsePool *pool, StringId label, ScreenAction (*select)(void *context),
                         void *context, IconId icon, bool opens)
{
    MenuItem *item = repeat_action(pool, 0) - 1;
    *item = (MenuItem){.label = i18n_text(label),
                       .select = select,
                       .context = context,
                       .opens = opens,
                       .role = LIST_ROW_PLAIN,
                       .icon = (uint8_t)icon};
}

void browse_offer_leaving(BrowsePool *pool, Screen *below, Screen *quick_settings, Screen *lyrics)
{
    if (lyrics != NULL) {
        insert_front(pool, STR_LYRICS, replace_now_playing_menu, lyrics, ICON_KEY_MENU, true);
    }
    if (quick_settings != NULL) {
        insert_front(pool, STR_QUICK_SETTINGS, replace_now_playing_menu, quick_settings,
                     ICON_SETTINGS, true);
    }
    insert_front(pool, STR_LEAVE_NOW_PLAYING, leave_now_playing, below, ICON_TURN_CCW, false);
}
#endif

static bool editable_favorites(const Library *library, uint16_t track)
{
    LibraryTrack record;
    char prefix[3];
    if (!library_read_track(library, track, &record) ||
        !library_read_string(library, record.path, prefix, sizeof prefix)) {
        return false;
    }
    bool internal = prefix[0] == DRIVE_PATH_INTERNAL && prefix[1] == '/';
    HalFile file;
    if (!hal_file_open(&file, internal ? FAVORITE_PLAYLIST_INTERNAL : FAVORITE_PLAYLIST_PATH)) {
        return false;
    }
    char signature[sizeof FAVORITE_PLAYLIST_SIGNATURE - 1];
    bool owned = file.size == FAVORITE_PLAYLIST_BYTES &&
                 hal_file_read(file, FAVORITE_PLAYLIST_BYTES - sizeof signature, signature,
                               sizeof signature) &&
                 __builtin_memcmp(signature, FAVORITE_PLAYLIST_SIGNATURE, sizeof signature) == 0;
    hal_file_close(&file);
    return owned;
}

void browse_offer_favorite_removal(BrowsePool *pool)
{
    const Library *library = pool->config.library;
    SongActions *menu = &pool->song_actions;
    uint16_t track = menu->track;
    if (pool->config.manage != NULL && library->extra != NULL &&
        favorite_playlist_contains(library->extra, track)) {
        MenuItem *favorite = &menu->items[SONG_ACTION_FAVORITE];
        if (editable_favorites(library, track)) {
            menu->remove_favorite = true;
            favorite->label = i18n_text(STR_REMOVE_FROM_FAVORITE_PLAYLIST);
        } else {
            favorite->label = i18n_text(STR_FAVORITE_ALREADY);
            favorite->select = NULL;
        }
    }
}

Screen *browse_track_actions(BrowseScreen *browse, uint16_t track, const char *name)
{
    BrowsePool *pool = browse->pool;
    Screen *screen = browse_pool_song_actions(pool, track, name, browse->now_ms);
    const LibraryExtraPlaylist *extra = pool->config.library->extra;
    if (browse->query.kind == BROWSE_PLAYLIST_TRACKS && extra != NULL &&
        browse->query.subject == extra->playlist) {
        browse_offer_favorite_removal(pool);
    }
    return screen;
}
