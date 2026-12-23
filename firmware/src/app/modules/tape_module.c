#include "artist_album.h"
#include "browse_sections.h"
#include "cover_tint.h"
#include "modules/modules.h"
#include "screens/cassette_now_playing.h"
#include "settings_actions.h"

static void attach(NowPlayingScreen *now_playing)
{
    now_playing->config.disc_view = false;
    now_playing->config.cover_draw = NULL;
    now_playing->config.cassette_draw = cassette_now_playing_draw;
    now_playing->config.cassette_animate = cassette_now_playing_animate;
    now_playing_screen_attach(now_playing);
}

static void bind(AppScreens *screens)
{
    (void)screens;
}

const PlayingModuleEntry TAPE_MODULE_ENTRY = {
    .module = SCREEN_MODULE_TINTING_ENTRY(SCREEN_MODULE_TAPE, bind),
    .section = browse_sections_at,
    .sections = browse_sections_range,
    .now_playing_attach = attach,
    .wire_boot = wire_boot_fade,
    .only_album = artist_album_only,
    .song_actions = browse_track_actions,
    .genre_item = browse_genre_view_item,
    .update_browse_rows = browse_update_rows,
    .draw_browse_rows = browse_draw_rows,
    .play_browse_item = browse_play_item};
