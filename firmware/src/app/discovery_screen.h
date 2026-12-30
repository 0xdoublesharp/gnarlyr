#pragma once

#include "discovery_text.h"
#include "favorites_store.h"
#include "library/library_view.h"
#include "personal_tags.h"
#include "player.h"
#include "ui/list_view.h"
#include "ui/screen.h"
#include "ui/toast.h"
#include "ui/wire_motion.h"

typedef enum DiscoveryRequest {
    DISCOVERY_REQUEST_NONE,
    DISCOVERY_REQUEST_PLAY,
    DISCOVERY_REQUEST_ALBUMS,
    DISCOVERY_REQUEST_CANCEL_PLAY
} DiscoveryRequest;

typedef enum DiscoveryMode {
    DISCOVERY_RESULTS,
    DISCOVERY_OPTIONS,
    DISCOVERY_SORT,
    DISCOVERY_FILTERS,
    DISCOVERY_PICKER,
    DISCOVERY_EDITOR,
    DISCOVERY_INFO,
    DISCOVERY_TAGS,
    DISCOVERY_TAG_ACTIONS,
    DISCOVERY_TAG_DELETE,
    DISCOVERY_TAG_FILTER,
    DISCOVERY_ACTIONS,
    DISCOVERY_NOTICE,
    DISCOVERY_GROUP_ACTIONS
} DiscoveryMode;

enum {
    DISCOVERY_GROUP_ACTION_LIMIT = 4
};

typedef enum DiscoveryGroupAction {
    DISCOVERY_GROUP_PLAY_ALL,
    DISCOVERY_GROUP_SHUFFLE_ALBUMS,
    DISCOVERY_GROUP_PLAY_LIST,
    DISCOVERY_GROUP_PLAY_SCAN,
    DISCOVERY_GROUP_FAVORITE,
    DISCOVERY_GROUP_OPTIONS,
    DISCOVERY_GROUP_ADD
} DiscoveryGroupAction;

typedef struct DiscoveryGroupMenu {
    BrowseQuery query;
    uint16_t album;
    uint8_t actions[DISCOVERY_GROUP_ACTION_LIMIT];
    uint8_t count;
} DiscoveryGroupMenu;

struct DiscoveryScreen;

typedef struct DiscoveryScreenConfig {
    struct MixtapeUi *mixes;
    const Library *library;
    Player *player;
    const Theme *theme;
    Screen *now_playing;
    FavoritesStore *favorites;
    Toast *toast;
    PersonalTags *tags;
    BuilderScratch scratch;
    LibraryViewAcceptance (*scope_accept)(void *context, uint16_t track,
                                          const LibraryTrack *record);
    void *scope_context;
    const char *scope_title;
    WireMotion *motion;
    void (*open_group_options)(struct DiscoveryScreen *screen);
} DiscoveryScreenConfig;

typedef struct DiscoveryFilterSelection {
    uint32_t required_tags;
    uint32_t duration_min_ms;
    uint32_t duration_max_ms;
    uint16_t artist;
    uint16_t album;
    uint16_t genre;
    uint16_t year_min;
    uint16_t year_max;
} DiscoveryFilterSelection;

typedef struct DiscoveryScreen {
    Screen screen;
    Screen info_screen;
    DiscoveryScreenConfig config;
    ListModel model;
    ListView list;
    LibraryViewConfig query;
    DiscoveryFilterSelection filters_before;
    DiscoveryText editor;
    Screen *destination;
    DiscoveryRequest request;
    uint32_t now_ms;
    uint32_t required_tags;
    uint32_t tag_binding;
    uint16_t play_position;
    uint16_t selected_track;
    uint16_t info_track;
    uint16_t return_track;
    uint8_t mode;
    uint8_t previous_mode;
    uint8_t return_mode;
    uint8_t edit_kind;
    uint8_t picker_kind;
    uint8_t tag;
    BrowseQuery scope_query;
    BrowseQuery group_query;
    struct BrowseScreen *scope_browse;
    char scope_title_text[96];
    uint16_t group_album;
    uint8_t group_actions[DISCOVERY_GROUP_ACTION_LIMIT];
    uint8_t group_action_count;
    bool scope_favorites;
    bool auto_play;
    bool group_play;
    bool shuffle_albums;
    bool initialized;
    bool info_external;
    bool options_external;
    bool editor_external;
    bool saving_tags;
} DiscoveryScreen;

Screen *discovery_screen_init(DiscoveryScreen *screen, DiscoveryScreenConfig config);
void discovery_screen_reload(DiscoveryScreen *screen);
Screen *discovery_screen_open(DiscoveryScreen *screen, BrowseQuery source, bool edit_search);
Screen *discovery_screen_options(DiscoveryScreen *screen, BrowseQuery source);
Screen *discovery_screen_albums(DiscoveryScreen *screen, BrowseQuery source);
Screen *discovery_screen_group_actions(DiscoveryScreen *screen, DiscoveryGroupMenu menu);
void discovery_screen_restore_preferences(DiscoveryScreen *screen);
Screen *discovery_screen_info(DiscoveryScreen *screen, uint16_t track);
Screen *discovery_screen_tags(DiscoveryScreen *screen, uint16_t track);
TrackOrderSource discovery_screen_order(DiscoveryScreen *screen);
void discovery_screen_playback_done(DiscoveryScreen *screen, bool success);
void discovery_screen_cancel(DiscoveryScreen *screen);

LibraryViewState discovery_screen_state(const DiscoveryScreen *screen);
