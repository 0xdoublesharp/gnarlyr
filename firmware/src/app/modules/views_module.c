#include "browse_screen.h"
#include "favorite_playlist.h"
#include "hal/clock.h"
#include "mixtape_ui_private.h"
#include "modules/modules.h"
#include "screens/charge_screen.h"
#include "song_folder.h"
#include "track_removal.h"

static Screen *open_playlists(void *context)
{
    AppScreens *screens = context;
    if (!screens->context.store->available) {
        return &screens->no_library.screen;
    }
    return browse_pool_open(&screens->browse, 0, browse_root_query(BROWSE_PLAYLISTS));
}

static void bind(AppScreens *screens)
{
    const AppScreensContext *context = &screens->context;
    ViewsModuleScreens *own = &screens->modules.views;
    theme_picker_init(&own->themes, screens);
    calendar_screen_init(&own->calendar, (CalendarScreenConfig){.theme = context->theme});
    clock_screen_init(&own->clock, (ClockScreenConfig){.theme = context->theme,
                                                       .settings = &context->settings->settings,
                                                       .calendar = &own->calendar.screen});
    cassette_flip_screen_init(&own->cassette_flip, context->player, context->theme, &own->mixtapes);
    mixtape_ui_api()->init(&own->mixtapes,
                           (MixtapeUiConfig){.player = context->player,
                                             .theme = context->theme,
                                             .toast = context->toast,
                                             .now_playing = &screens->now_playing.screen,
                                             .up_next = &screens->modules.playing.up_next.screen,
                                             .motion = context->motion,
                                             .open_playlists = open_playlists,
                                             .playlists_context = screens});
}

static Screen *manage(AppScreens *screens, uint16_t track, SongManage manage)
{
    const AppScreensContext *context = &screens->context;
    if (manage == SONG_MANAGE_FOLDER) {
        return song_folder_open(screens, track);
    }
    if (manage == SONG_MANAGE_TAPE) {
        return mixtape_ui_add(&screens->modules.views.mixtapes, track);
    }
    if (manage == SONG_MANAGE_FAVORITE) {
        const Library *library = &context->store->library;
        Player *player = context->player;
        BrowseQuery source = player->queue.plan.source;
        bool remove = screens->browse.song_actions.remove_favorite;
        bool active = remove && player->queue.stored_order == NULL &&
                      source.kind == BROWSE_PLAYLIST_TRACKS && library->extra != NULL &&
                      source.subject == library->extra->playlist;
        uint16_t anchor = active ? hidden_tracks_anchor(player) : 0;
        FavoritePlaylistResult result = remove ? favorite_playlist_remove(library, track)
                                               : favorite_playlist_add(library, track);
        if (active && result == FAVORITE_PLAYLIST_REMOVED) {
            hidden_tracks_replan(player, anchor);
        }
        toast_show(context->toast, favorite_playlist_message(result), hal_clock_milliseconds());
        return NULL;
    }
    TrackRemoval removal = {.tracks = {.store = context->store, .player = context->player},
                            .actions = &screens->browse.song_actions,
                            .toast = context->toast,
                            .question = &screens->modules.views.delete_question,
                            .theme = context->theme};
    return track_removal_manage(removal, track, manage);
}

const ViewsModuleEntry VIEWS_MODULE_ENTRY = {
    .module = SCREEN_MODULE_ENTRY(SCREEN_MODULE_VIEWS, bind),
    .cancel = mixtape_ui_cancel,
    .step = mixtape_ui_step,
    .add = mixtape_ui_add,
    .charge_observe = charge_art_observe,
    .charge_draw = charge_art_draw,
    .theme_boot = theme_runtime_boot,
    .theme_restore = theme_runtime_restore,
    .manage = manage,
};
