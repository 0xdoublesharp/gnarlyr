#include "app_screens.h"

#include <stdbool.h>
#include <stddef.h>

#include "board_layout.h"
#include "core/i18n.h"
#include "core/seam.h"
#include "diagnostics_values.h"
#include "favorite_playlist.h"
#include "hal/clock.h"
#include "hal/power.h"
#include "hal/system.h"
#include "modules/modules.h"

typedef enum MusicSource {
    MUSIC_SEARCH,
    MUSIC_TAGS,
    MUSIC_COVER_FLOW,
    MUSIC_LIBRARY,
    MUSIC_FAVORITES,
    MUSIC_SMART
} MusicSource;

typedef struct MusicEntry {
    uint8_t source;
    uint8_t kind;
} MusicEntry;

enum {
    MUSIC_ALBUMS_ENTRY = 0,
    MUSIC_ARTISTS_ENTRY = 1,
    MUSIC_FAVORITES_ENTRY = 2,
    MUSIC_PLAYLISTS_ENTRY = 3,
    MUSIC_COVER_FLOW_ENTRY = 5,
    HOME_AUDIOBOOKS_ITEM = 1,
    HOME_PODCASTS_ITEM = 2,
    HOME_UP_NEXT_ITEM = 5,
    HOME_USB_ITEM = 8
};

static const MusicEntry MUSIC_ENTRIES[MUSIC_ITEM_COUNT] = {
    {MUSIC_LIBRARY, BROWSE_ALBUMS},        {MUSIC_LIBRARY, BROWSE_ARTISTS},
    {MUSIC_FAVORITES, BROWSE_ALBUMS},      {MUSIC_LIBRARY, BROWSE_PLAYLISTS},
    {MUSIC_LIBRARY, BROWSE_FOLDER},        {MUSIC_COVER_FLOW, BROWSE_ALBUMS},
    {MUSIC_SMART, BROWSE_ALL_SONGS},       {MUSIC_LIBRARY, BROWSE_ALL_SONGS},
    {MUSIC_LIBRARY, BROWSE_ALBUM_ARTISTS}, {MUSIC_LIBRARY, BROWSE_GENRES},
    {MUSIC_TAGS, BROWSE_ALL_SONGS},        {MUSIC_SEARCH, BROWSE_ALL_SONGS},
};

static bool player_has_track(const void *context)
{
    return player_status(context).has_track;
}

MenuItem app_screens_open_item(StringId label, Screen *target)
{
    return (MenuItem){.label = i18n_text(label),
                      .select = menu_open_screen,
                      .context = target,
                      .value = NULL,
                      .opens = true};
}

Screen *app_screens_build_menu(MenuScreen *menu, StringId title, const MenuItem *items, int count,
                               const Theme *theme)
{
    return menu_screen_init(
        menu, (MenuConfig){
                  .title = i18n_text(title), .items = items, .item_count = count, .theme = theme});
}

static Screen *browse_screen_for(const BrowseEntry *entry)
{
    AppScreens *screens = entry->screens;
    if (!screens->context.store->available) {
        return &screens->no_library.screen;
    }
    if (entry->source == MUSIC_COVER_FLOW) {
        return &screens->modules.playing.cover_flow.screen;
    }
    if (entry->source == MUSIC_FAVORITES) {
        return browse_pool_open_favorites(&screens->browse, 0);
    }
    if (entry->shelf != SPOKEN_NONE) {
        return browse_pool_open_shelf(&screens->browse, 0, entry->shelf);
    }
    BrowseQuery query = browse_root_query((BrowseKind)entry->kind);
    if (query.kind == BROWSE_GENRES && screens->context.settings->settings.genre_view_artists) {
        query.group = LIBRARY_ARTISTS;
    }
    return browse_pool_open(&screens->browse, 0, query);
}

static ScreenAction open_browse(void *context)
{
    return screen_action_push(browse_screen_for(context));
}

static const LibraryModuleEntry *library_tools(AppScreens *screens)
{
    const LibraryModuleEntry *entry =
        (const LibraryModuleEntry *)screen_modules_use(screens, SCREEN_MODULE_LIBRARY);
    if (entry == NULL && screens->context.toast != NULL) {
        StringId message =
            hal_system_restart_pending() ? STR_RESTART_TO_FINISH : STR_SCREEN_MISSING;
        toast_show(screens->context.toast, i18n_text(message), hal_clock_milliseconds());
    }
    return entry;
}

static ScreenAction open_search(void *context)
{
    AppScreens *screens = context;
    if (!screens->context.store->available) {
        return screen_action_push(&screens->no_library.screen);
    }
    const LibraryModuleEntry *entry = library_tools(screens);
    return entry != NULL
               ? screen_action_push(entry->open(screens, browse_root_query(BROWSE_ALL_SONGS), true))
               : screen_action_none();
}

static ScreenAction open_my_tags(void *context)
{
    AppScreens *screens = context;
    const LibraryModuleEntry *entry = library_tools(screens);
    return entry != NULL ? screen_action_push(entry->tags(screens, LIBRARY_NONE))
                         : screen_action_none();
}

static ScreenAction open_smart_lists(void *context)
{
    AppScreens *screens = context;
    return screen_action_push(screens->context.store->available
                                  ? &screens->modules.listening.smart_lists.menu.screen
                                  : &screens->no_library.screen);
}

static Screen *browse_library(void *context, BrowseScreen *browse, LibraryBrowseMode mode)
{
    AppScreens *screens = context;
    const LibraryModuleEntry *entry = library_tools(screens);
    return entry != NULL ? entry->browse(screens, browse, mode) : NULL;
}

static Screen *browse_options(void *context, BrowseScreen *browse)
{
    return browse_library(context, browse, LIBRARY_BROWSE_OPTIONS);
}

static Screen *browse_play_group(void *context, BrowseScreen *browse)
{
    return browse_library(context, browse, LIBRARY_BROWSE_HOLD);
}

ScreenAction app_screens_artist_keys(void *context, KeyEvent event, uint32_t now_ms)
{
    CoverFlowScreen *strip = context;
    if (event.key != KEY_PLAY || event.gesture != KEY_GESTURE_LONG_PRESS ||
        event.chord != KEY_CHORD_NONE) {
        return strip->keys(context, event, now_ms);
    }
    Screen *screen = browse_library(strip->config.browse->config.tools_context, strip->parent,
                                    LIBRARY_BROWSE_STRIP);
    return screen != NULL ? screen_action_push(screen) : screen_action_none();
}

static Screen *track_manage(void *context, uint16_t track, SongManage manage)
{
    AppScreens *screens = context;
    const ViewsModuleEntry *entry =
        (const ViewsModuleEntry *)screen_modules_use(screens, SCREEN_MODULE_VIEWS);
    if (entry == NULL && manage == SONG_MANAGE_FAVORITE && screens->context.toast != NULL) {
        FavoritePlaylistResult failure = screens->browse.song_actions.remove_favorite
                                             ? FAVORITE_PLAYLIST_NOT_SAVED
                                             : FAVORITE_PLAYLIST_FAILED;
        toast_show(screens->context.toast, favorite_playlist_message(failure),
                   hal_clock_milliseconds());
    }
    return entry != NULL ? entry->manage(screens, track, manage) : NULL;
}

static Screen *browse_song_actions(BrowseScreen *browse, uint16_t track, const char *name)
{
    AppScreens *screens = browse->pool->config.tools_context;
    const PlayingModuleEntry *entry =
        (const PlayingModuleEntry *)screen_modules_use(screens, screen_modules_playing(screens));
    return entry != NULL ? entry->song_actions(browse, track, name) : NULL;
}

static const PlayingModuleEntry *browse_tools(const BrowseScreen *browse)
{
    AppScreens *screens = browse->pool->config.tools_context;
    return (const PlayingModuleEntry *)screen_modules_use(screens, screen_modules_playing(screens));
}

static int browse_section(const BrowseScreen *browse, int index)
{
    const PlayingModuleEntry *entry = browse_tools(browse);
    return entry != NULL ? entry->section(browse, index) : LIST_SECTION_BEFORE_LETTERS;
}

static ListSections browse_sections(const BrowseScreen *browse, int index)
{
    const PlayingModuleEntry *entry = browse_tools(browse);
    return entry != NULL ? entry->sections(browse, index) : (ListSections){0, 0};
}

static Screen *browse_artist(void *context, BrowseScreen *browse, BrowseQuery albums)
{
    BrowseQuery album = albums;
    if (browse->query.genre_plus_one != 0 ||
        (browse->query.kind != BROWSE_ARTISTS && browse->query.kind != BROWSE_ALBUM_ARTISTS)) {
        return NULL;
    }
    const PlayingModuleEntry *entry = browse_tools(browse);
    if (entry != NULL && entry->only_album(browse, albums, &album)) {
        return browse_pool_open(browse->pool, browse->level + 1, album);
    }
    entry = (const PlayingModuleEntry *)screen_modules_use(context, SCREEN_MODULE_PLAYING);
    return entry != NULL ? entry->artist_strip(context, browse, albums) : NULL;
}

static Screen *track_info(void *context, uint16_t track)
{
    AppScreens *screens = context;
    const LibraryModuleEntry *entry = library_tools(screens);
    return entry != NULL ? entry->info(screens, track) : NULL;
}

static Screen *track_tags(void *context, uint16_t track)
{
    AppScreens *screens = context;
    const LibraryModuleEntry *entry = library_tools(screens);
    return entry != NULL ? entry->tags(screens, track) : NULL;
}

static bool shelf_present(const void *context)
{
    const BrowseEntry *entry = context;
    return entry->present;
}

const HomeItem APP_MUSIC_ITEMS[MUSIC_MENU_ITEM_COUNT] = {
    {STR_ALBUMS, ICON_ALBUM},
    {STR_ARTISTS, ICON_ARTIST},
    {STR_FAVORITES, ICON_FAVORITE},
    {STR_PLAYLISTS, ICON_PLAYLIST},
    {STR_FOLDERS, ICON_FOLDER},
    {STR_COVER_FLOW, ICON_COVER_FLOW},
    {STR_SMART_LISTS, ICON_QUEUE},
    {STR_ALL_SONGS, ICON_SONG},
    {STR_ALBUM_ARTISTS, ICON_ALBUM_ARTIST},
    {STR_GENRES, ICON_GENRE},
    {STR_PERSONAL_TAGS, ICON_TAG},
    {STR_SEARCH, ICON_SEARCH},
    {STR_AUDIOBOOKS, ICON_AUDIOBOOK},
    {STR_PODCASTS, ICON_PODCAST},
};

static void fill_item(MenuItem *item, HomeItem look, ScreenAction (*select)(void *), void *context)
{
    *item = (MenuItem){.label = i18n_text(look.label),
                       .select = select,
                       .context = context,
                       .opens = true,
                       .icon = (uint8_t)look.icon};
}

static void show_with_shelf(MenuItem *item)
{
    item->shown = shelf_present;
    item->shown_context = item->context;
}

static void fill_music(AppScreens *screens, int index, MenuItem *item)
{
    HomeItem look = APP_MUSIC_ITEMS[index];
    if (index >= MUSIC_ITEM_COUNT) {
        fill_item(item, look, open_browse, &screens->shelf_entries[index - MUSIC_ITEM_COUNT]);
        show_with_shelf(item);
        return;
    }
    uint8_t source = MUSIC_ENTRIES[index].source;
    screens->browse_entries[index] = (BrowseEntry){.screens = screens,
                                                   .source = source,
                                                   .kind = MUSIC_ENTRIES[index].kind,
                                                   .shelf = SPOKEN_NONE};
    fill_item(item, look, open_browse, &screens->browse_entries[index]);
    if (source == MUSIC_SEARCH || source == MUSIC_TAGS || source == MUSIC_SMART) {
        item->context = screens;
        item->select = source == MUSIC_SEARCH ? open_search
                       : source == MUSIC_TAGS ? open_my_tags
                                              : open_smart_lists;
    }
}

CORE_COLD int app_screens_arrange_music_items(AppScreens *screens)
{
    const Settings *settings = &screens->context.settings->settings;
    int count = 0;
    for (int row = 0; row < MUSIC_MENU_ITEM_COUNT; row++) {
        int item = settings->music_order[row];
        fill_music(screens, item, &screens->music_items[count]);
        count += ((settings->music_hidden >> item) & 1u) == 0 ? 1 : 0;
    }
    return count;
}

static ScreenAction music_key(void *context, KeyEvent event, uint32_t now_ms)
{
    if (event.key != KEY_PLAY || event.gesture != KEY_GESTURE_LONG_PRESS) {
        return menu_screen_handle_key(context, event, now_ms);
    }
    AppScreens *screens = (AppScreens *)(void *)((char *)context - offsetof(AppScreens, music));
    if (screen_modules_use(screens, SCREEN_MODULE_SETTINGS) == NULL) {
        return screen_action_none();
    }
    MenuItem *item = &screens->modules.settings.settings.items[SETTINGS_MUSIC_ITEM];
    return item->select(item->context);
}

static void build_music(AppScreens *screens, AppScreensContext context)
{
    BrowsePoolConfig browse = {
        .library = &context.store->library,
        .theme = context.theme,
        .player = context.player,
        .now_playing = &screens->now_playing.screen,
        .favorites = context.favorites,
        .toast = context.toast,
        .spoken = context.spoken,
        .options = browse_options,
        .info = track_info,
        .tags = track_tags,
        .manage = track_manage,
        .song_actions = browse_song_actions,
        .play_group = browse_play_group,
        .section = browse_section,
        .sections = browse_sections,
        .artist = browse_artist,
        .tools_context = screens,
    };
    browse_pool_init(&screens->browse, browse);
    for (int index = 0; index < SHELF_COUNT; index++) {
        SpokenKind shelf = index == 0 ? SPOKEN_AUDIOBOOK : SPOKEN_PODCAST;
        screens->shelf_entries[index] = (BrowseEntry){
            .screens = screens,
            .source = MUSIC_LIBRARY,
            .shelf = shelf,
            .present =
                context.store->available && spoken_shelf_present(&context.store->library, shelf),
        };
    }
    app_screens_build_menu(&screens->music, STR_MUSIC, screens->music_items,
                           app_screens_arrange_music_items(screens), context.theme);
    screens->music.screen.handle_key = music_key;
    screens->music.screen.rests = true;
}

Screen *app_screens_usb_modes(AppScreens *screens, bool prompt)
{
    const SettingsModuleEntry *entry =
        (const SettingsModuleEntry *)screen_modules_use(screens, SCREEN_MODULE_SETTINGS);
    return entry != NULL ? entry->usb_modes(screens, prompt) : NULL;
}

static ScreenAction push_optional(Screen *screen)
{
    return screen != NULL ? screen_action_push(screen) : screen_action_none();
}

static ScreenAction open_usb_modes(void *context)
{
    return push_optional(app_screens_usb_modes(context, false));
}

static CORE_COLD ScreenAction open_shuffle_all(void *context)
{
    AppScreens *screens = (AppScreens *)(void *)((char *)context - offsetof(AppScreens, home));
    const SettingsModuleEntry *entry =
        (const SettingsModuleEntry *)screen_modules_use(screens, SCREEN_MODULE_SETTINGS);
    return push_optional(entry != NULL ? entry->shuffle_all(screens) : NULL);
}

const HomeItem APP_HOME_ITEMS[HOME_ITEM_COUNT] = {{STR_MUSIC, ICON_MUSIC},
                                                  {STR_AUDIOBOOKS, ICON_AUDIOBOOK},
                                                  {STR_PODCASTS, ICON_PODCAST},
                                                  {STR_SETTINGS, ICON_SETTINGS},
                                                  {STR_NOW_PLAYING, ICON_NOW_PLAYING},
                                                  {STR_UP_NEXT, ICON_QUEUE},
                                                  {STR_MIXTAPES, ICON_MIXTAPE},
                                                  {STR_LISTENING_STATS, ICON_DIAGNOSTICS},
                                                  {STR_USB_MODE, ICON_USB},
                                                  {STR_CLOCK, ICON_TIMEOUT},
                                                  {STR_SHUFFLE_ALL_SONGS, ICON_SHUFFLE},
                                                  {STR_BOOKS, ICON_BOOK}};

static const uint16_t HOME_TARGETS[HOME_ITEM_COUNT] = {
    offsetof(AppScreens, music.screen),
    offsetof(AppScreens, shelf_entries[0]),
    offsetof(AppScreens, shelf_entries[1]),
    offsetof(AppScreens, modules.settings.settings.menu.screen),
    offsetof(AppScreens, now_playing.screen),
    offsetof(AppScreens, modules.playing.up_next.screen),
    offsetof(AppScreens, modules.views.mixtapes.screen),
    offsetof(AppScreens, modules.listening.listening.screen),
    0,
    offsetof(AppScreens, modules.views.clock.screen),
    offsetof(AppScreens, home),
    offsetof(AppScreens, modules.format.books),
};

/* An empty path makes the list start at the book read last. */
static ScreenAction open_books(void *context)
{
    BooksUi *books = context;
    books->path[0] = '\0';
    return screen_action_push(&books->books.screen);
}

static void fill_home(AppScreens *screens, int index, MenuItem *item)
{
    bool shelf = index == HOME_AUDIOBOOKS_ITEM || index == HOME_PODCASTS_ITEM;
    ScreenAction (*select)(void *) = shelf                                 ? open_browse
                                     : index == HOME_USB_ITEM              ? open_usb_modes
                                     : index == SETTINGS_HOME_SHUFFLE_ITEM ? open_shuffle_all
                                     : index == SETTINGS_HOME_BOOKS_ITEM   ? open_books
                                                                           : menu_open_screen;
    fill_item(item, APP_HOME_ITEMS[index], select, (char *)screens + HOME_TARGETS[index]);
    if (shelf) {
        show_with_shelf(item);
    }
    if (index == SETTINGS_HOME_NOW_PLAYING_ITEM || index == HOME_UP_NEXT_ITEM) {
        item->shown = player_has_track;
        item->shown_context = screens->context.player;
    }
}

CORE_COLD int app_screens_arrange_home_items(AppScreens *screens)
{
    const Settings *settings = &screens->context.settings->settings;
    unsigned hidden = settings->home_hidden & ~(1u << SETTINGS_HOME_SETTINGS_ITEM);
    int count = 1;
    fill_home(screens, SETTINGS_HOME_NOW_PLAYING_ITEM, &screens->home_items[0]);
    for (int index = 0; index < HOME_ITEM_COUNT; index++) {
        int item = settings->home_order[index];
        if (item != SETTINGS_HOME_NOW_PLAYING_ITEM && ((hidden >> item) & 1u) == 0) {
            fill_home(screens, item, &screens->home_items[count++]);
        }
    }
    return count;
}

static bool home_shown(const MenuItem *item)
{
    return item->shown == NULL || item->shown(item->shown_context);
}

int app_screens_menu_position(const MenuScreen *menu, const void *context)
{
    int position = 0;
    for (int index = 0; index < menu->config.item_count; index++) {
        const MenuItem *item = &menu->config.items[index];
        if (item->context == context) {
            return position;
        }
        position += home_shown(item) ? 1 : 0;
    }
    return 0;
}

static void build_home(AppScreens *screens, AppScreensContext context)
{
    home_art_init(&screens->home_art, context.covers, context.store, context.player, context.theme);
    MenuConfig home = {.title = i18n_text(STR_HOME),
                       .items = screens->home_items,
                       .item_count = app_screens_arrange_home_items(screens),
                       .theme = context.theme,
                       .panel = {.width = BOARD_LAYOUT.home_art_width,
                                 .min_height = BOARD_LAYOUT.home_art_min_height,
                                 .context = &screens->home_art}};
    menu_screen_init(&screens->home, home);
    screen_modules_prepare_home(screens);
    screens->home.list.background = THEME_ART_HOME;
}

CORE_COLD Screen *app_screens_init(AppScreens *screens, AppScreensContext context)
{
    screens->shortcut_destination = NULL;
    const Theme *theme = context.theme;
    MessageConfig no_library = {.title = i18n_text(STR_NO_LIBRARY),
                                .message = i18n_text(STR_NO_LIBRARY_HINT),
                                .theme = theme};
    NowPlayingConfig now_playing = {.player = context.player,
                                    .settings = &context.settings->settings,
                                    .library = &context.store->library,
                                    .theme = context.theme,
                                    .covers = context.covers,
                                    .toast = context.toast,
                                    .quick_settings =
                                        &screens->modules.equalizer.quick_settings.screen,
                                    .lyrics = &screens->modules.format.lyrics.screen,
                                    .flip = &screens->modules.views.cassette_flip.screen};
    screens->context = context;
    screens->bound_modules = 0;
    message_screen_init(&screens->no_library, no_library);
    now_playing_screen_setup(&screens->now_playing, now_playing);
    build_music(screens, context);
    build_home(screens, context);
    return &screens->home.screen;
}

static int music_path(AppScreens *screens, int entry, Screen **path)
{
    BrowseEntry *browse = &screens->browse_entries[entry];
    if (!screens->context.store->available) {
        return 0;
    }
    list_view_select(&screens->music.list, app_screens_menu_position(&screens->music, browse), 0);
    path[0] = &screens->music.screen;
    path[1] = browse_screen_for(browse);
    return path[1] != NULL ? START_PATH_CAPACITY : 1;
}

CORE_COLD int app_screens_start_path(AppScreens *screens, StartScreen start, Screen **path)
{
    switch (start) {
    case START_MAIN_MENU:
        return 0;
    case START_NOW_PLAYING:
        if (!player_has_track(screens->context.player)) {
            return 0;
        }
        list_view_select(&screens->home.list,
                         app_screens_menu_position(&screens->home, &screens->now_playing.screen),
                         0);
        path[0] = &screens->now_playing.screen;
        return 1;
    case START_ALBUMS:
        return music_path(screens, MUSIC_ALBUMS_ENTRY, path);
    case START_ARTISTS:
        return music_path(screens, MUSIC_ARTISTS_ENTRY, path);
    case START_FAVORITES:
        return music_path(screens, MUSIC_FAVORITES_ENTRY, path);
    case START_PLAYLISTS:
        return music_path(screens, MUSIC_PLAYLISTS_ENTRY, path);
    case START_COVER_FLOW:
        return music_path(screens, MUSIC_COVER_FLOW_ENTRY, path);
    }
    return 0;
}

static Screen *take_slot(Screen **slot)
{
    Screen *destination = *slot;
    *slot = NULL;
    return destination;
}

Screen *app_screens_take_destination(AppScreens *screens, const Screen *top)
{
    if ((screens->bound_modules & (1u << SCREEN_MODULE_VIEWS)) != 0 &&
        screens->modules.views.mixtapes.destination != NULL) {
        return take_slot(&screens->modules.views.mixtapes.destination);
    }
    MomentsScreen *moments = &screens->modules.listening.moments;
    if (top == &moments->screen && moments->destination != NULL) {
        return take_slot(&moments->destination);
    }
    if (top == &screens->now_playing.screen && screens->now_playing.destination != NULL) {
        return take_slot(&screens->now_playing.destination);
    }
    if (screens->shortcut_destination != NULL) {
        return take_slot(&screens->shortcut_destination);
    }
    return NULL;
}
