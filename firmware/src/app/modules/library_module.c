#include "modules/modules.h"

#include "core/i18n.h"
#include "core/string_builder.h"
#include "discovery_playback.h"
#include "library/library_names.h"

static DiscoveryScreen *discovery_of(AppScreens *screens)
{
    return &screens->modules.library.discovery;
}

static void open_browse_options(DiscoveryScreen *screen);

static void bind(AppScreens *screens)
{
    const AppScreensContext *context = &screens->context;
    discovery_playback_cancel(discovery_of(screens));
    discovery_screen_init(discovery_of(screens),
                          (DiscoveryScreenConfig){.library = &context->store->library,
                                                  .player = context->player,
                                                  .theme = context->theme,
                                                  .now_playing = &screens->now_playing.screen,
                                                  .favorites = context->favorites,
                                                  .toast = context->toast,
                                                  .motion = context->motion,
                                                  .mixes = &screens->modules.views.mixtapes,
                                                  .open_group_options = open_browse_options});
#ifdef ECHO_DEBUG_LOOP
    key_test_screen_init(&screens->modules.library.key_test, context->theme);
#endif
}

static void reload(AppScreens *screens)
{
    discovery_screen_reload(discovery_of(screens));
}

static void clear_scope(DiscoveryScreen *screen)
{
    discovery_screen_restore_preferences(screen);
    screen->config.scope_accept = NULL;
    screen->config.scope_context = NULL;
    screen->config.scope_title = NULL;
    screen->scope_browse = NULL;
    screen->scope_favorites = false;
}

static LibraryViewAcceptance scope_accept(void *context, uint16_t id, const LibraryTrack *track)
{
    DiscoveryScreen *screen = context;
    BrowseQuery query = screen->scope_query;
    const Library *library = screen->config.library;
    (void)id;
    if (screen->scope_favorites) {
        const FavoritesStore *favorites = screen->scope_browse->pool->config.favorites;
        return favorites != NULL && favorites_store_contains_album(favorites, track->album)
                   ? LIBRARY_VIEW_ACCEPT
                   : LIBRARY_VIEW_REJECT;
    }
    if (query.kind != BROWSE_GROUP_ALBUMS) {
        return LIBRARY_VIEW_ACCEPT;
    }
    if (query.group == LIBRARY_ARTISTS) {
        return track->artist == query.subject ? LIBRARY_VIEW_ACCEPT : LIBRARY_VIEW_REJECT;
    }
    if (query.group == LIBRARY_GENRES) {
        return track->genre == query.subject ? LIBRARY_VIEW_ACCEPT : LIBRARY_VIEW_REJECT;
    }
    LibraryAlbum album;
    if (!library_read_album(library, track->album, &album)) {
        return LIBRARY_VIEW_ACCEPT_FAILED;
    }
    return album.album_artist == query.subject ? LIBRARY_VIEW_ACCEPT : LIBRARY_VIEW_REJECT;
}

static BrowseQuery scope_source(DiscoveryScreen *screen, BrowseQuery query)
{
    screen->scope_query = query;
    if (query.kind == BROWSE_FOLDER) {
        query.kind = BROWSE_FOLDER_TREE;
    } else if (query.kind != BROWSE_ALL_SONGS && query.kind != BROWSE_ALBUM_TRACKS &&
               query.kind != BROWSE_PLAYLIST_TRACKS && query.kind != BROWSE_FOLDER_TREE) {
        query = browse_root_query(BROWSE_ALL_SONGS);
        query.genre_plus_one = screen->scope_query.genre_plus_one;
    }
    if (screen->scope_favorites || screen->scope_query.kind == BROWSE_GROUP_ALBUMS) {
        screen->config.scope_accept = scope_accept;
        screen->config.scope_context = screen;
    }
    return query;
}

static void name_scope(DiscoveryScreen *screen, const char *title)
{
    StringBuilder builder =
        string_builder_make(screen->scope_title_text, sizeof screen->scope_title_text);
    string_builder_append(&builder, title);
    screen->config.scope_title = screen->scope_title_text;
}

static Screen *open(AppScreens *screens, BrowseQuery source, bool edit_search)
{
    DiscoveryScreen *screen = discovery_of(screens);
    clear_scope(screen);
    return discovery_screen_open(screen, scope_source(screen, source), edit_search);
}

static Screen *options(AppScreens *screens, BrowseQuery source)
{
    DiscoveryScreen *screen = discovery_of(screens);
    clear_scope(screen);
    browse_title(screen->config.library, source, screen->scope_title_text,
                 sizeof screen->scope_title_text);
    screen->config.scope_title = screen->scope_title_text;
    return discovery_screen_options(screen, scope_source(screen, source));
}

static Screen *info(AppScreens *screens, uint16_t track)
{
    return discovery_screen_info(discovery_of(screens), track);
}

static Screen *tags(AppScreens *screens, uint16_t track)
{
    return discovery_screen_tags(discovery_of(screens), track);
}

static bool chosen_item(BrowseScreen *browse, BrowseItem *item)
{
    if (browse_genre_list(browse->query)) {
        return browse_genre_list_item(browse->pool->config.library, browse->query,
                                      (uint32_t)browse->list.selected, item, hal_audio_service);
    }
    return browse_screen_item(browse, browse->list.selected, item);
}

static void open_browse_options(DiscoveryScreen *screen)
{
    if (screen->group_query.kind == BROWSE_FOLDER_TREE) {
        (void)discovery_screen_options(screen, screen->group_query);
        return;
    }
    BrowseScreen *browse = screen->scope_browse;
    if (browse == NULL) {
        return;
    }
    clear_scope(screen);
    screen->scope_browse = browse;
    screen->scope_favorites = browse->favorites_only;
    name_scope(screen, browse->title);
    BrowseQuery source = scope_source(screen, browse->query);
    (void)discovery_screen_options(screen, source);
}

static Screen *cover_flow_hold(AppScreens *screens, DiscoveryScreen *screen)
{
    CoverFlowScreen *flow = &screens->modules.playing.cover_flow;
    uint16_t album = flow->target_album;
    LibraryAlbum record;
    char title[BROWSE_LABEL_CAPACITY];
    if (flow->count == 0 || album == LIBRARY_NONE ||
        !library_read_album(screen->config.library, album, &record) ||
        !library_shown_name(screen->config.library, record.title, title, sizeof title)) {
        return NULL;
    }
    BrowseQuery child;
    BrowseItem item = {.kind = BROWSE_ITEM_ALBUM, .group = LIBRARY_ALBUMS, .index = album};
    if (!browse_child(browse_root_query(BROWSE_ALBUMS), item, &child)) {
        return NULL;
    }
    clear_scope(screen);
    name_scope(screen, title);
    DiscoveryGroupMenu menu = {.query = child, .album = album};
    menu.actions[menu.count++] = DISCOVERY_GROUP_PLAY_LIST;
    if (screen->config.favorites != NULL) {
        menu.actions[menu.count++] = DISCOVERY_GROUP_FAVORITE;
    }
    menu.actions[menu.count++] = DISCOVERY_GROUP_ADD;
    return discovery_screen_group_actions(screen, menu);
}

static Screen *browse_hold(DiscoveryScreen *screen, BrowseScreen *browse, bool offer_options)
{
    BrowseItem selected;
    BrowseQuery child;
    char title[BROWSE_LABEL_CAPACITY];
    char detail[BROWSE_DETAIL_CAPACITY];
    if (!chosen_item(browse, &selected) || !browse_child(browse->query, selected, &child) ||
        !browse_item_text(screen->config.library, browse->query, selected,
                          (BrowseText){title, sizeof title, detail, sizeof detail})) {
        return NULL;
    }
    if (selected.kind == BROWSE_ITEM_FOLDER) {
        browse_drive_label(title, sizeof title);
        child.kind = BROWSE_FOLDER_TREE;
    }
    clear_scope(screen);
    screen->scope_browse = browse;
    name_scope(screen, title);
    DiscoveryGroupMenu menu = {.query = child, .album = LIBRARY_NONE};
    bool artists = child.kind == BROWSE_GROUP_ALBUMS && child.genre_plus_one == 0 &&
                   (child.group == LIBRARY_ARTISTS || child.group == LIBRARY_ALBUM_ARTISTS);
    if (artists) {
        menu.actions[menu.count++] = DISCOVERY_GROUP_PLAY_ALL;
        menu.actions[menu.count++] = DISCOVERY_GROUP_SHUFFLE_ALBUMS;
    } else if (selected.kind == BROWSE_ITEM_ALBUM) {
        menu.album = selected.index;
        menu.actions[menu.count++] = DISCOVERY_GROUP_PLAY_LIST;
        if (screen->config.favorites != NULL) {
            menu.actions[menu.count++] = DISCOVERY_GROUP_FAVORITE;
        }
    } else if (selected.kind == BROWSE_ITEM_FOLDER || child.kind == BROWSE_PLAYLIST_TRACKS) {
        menu.actions[menu.count++] = DISCOVERY_GROUP_PLAY_LIST;
    } else {
        menu.query = scope_source(screen, child);
        menu.actions[menu.count++] = DISCOVERY_GROUP_PLAY_SCAN;
    }
    if (offer_options && browse->query.kind != BROWSE_PLAYLISTS &&
        browse->pool->config.options != NULL) {
        menu.actions[menu.count++] = DISCOVERY_GROUP_OPTIONS;
    }
    if (artists || selected.kind == BROWSE_ITEM_ALBUM || selected.kind == BROWSE_ITEM_FOLDER) {
        menu.actions[menu.count++] = DISCOVERY_GROUP_ADD;
    }
    return discovery_screen_group_actions(screen, menu);
}

static Screen *browse_view(AppScreens *screens, BrowseScreen *browse, LibraryBrowseMode mode)
{
    DiscoveryScreen *screen = discovery_of(screens);
    if (browse == NULL) {
        return mode == LIBRARY_BROWSE_STRIP ? cover_flow_hold(screens, screen) : NULL;
    }
    if (mode != LIBRARY_BROWSE_OPTIONS) {
        return browse_hold(screen, browse, mode == LIBRARY_BROWSE_HOLD);
    }
    BrowseQuery source = browse->query;
    BrowseItem selected;
    bool chosen = chosen_item(browse, &selected);
    if (source.kind == BROWSE_PLAYLISTS) {
        if (screens->context.toast != NULL) {
            toast_show(screens->context.toast, i18n_text(STR_OPEN_PLAYLIST_FIRST), browse->now_ms);
        }
        return NULL;
    }
    clear_scope(screen);
    screen->scope_browse = browse;
    screen->scope_favorites = browse->favorites_only;
    name_scope(screen, browse->title);
    if (chosen && selected.kind == BROWSE_ITEM_TRACK) {
        screen->selected_track = selected.index;
    }
    source = scope_source(screen, source);
    return discovery_screen_options(screen, source);
}

static void step(AppScreens *screens, uint32_t now_ms)
{
    discovery_playback_step(discovery_of(screens), now_ms);
}

static void cancel(AppScreens *screens)
{
    DiscoveryScreen *discovery = discovery_of(screens);
    discovery_screen_cancel(discovery);
    discovery_playback_cancel(discovery);
}

const LibraryModuleEntry LIBRARY_MODULE_ENTRY = {
    .module = SCREEN_MODULE_RELOADING_ENTRY(SCREEN_MODULE_LIBRARY, bind, reload),
    .open = open,
    .options = options,
    .info = info,
    .tags = tags,
    .browse = browse_view,
    .step = step,
    .cancel = cancel,
};
