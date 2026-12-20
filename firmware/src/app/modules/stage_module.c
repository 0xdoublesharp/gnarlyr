#include "artist_album.h"
#include "browse_sections.h"
#include "modules/modules.h"
#include "screens/cassette_now_playing.h"
#include "screens/discman_now_playing.h"
#include "screens/meter_now_playing.h"
#include "screens/scope_now_playing.h"

static void attach(NowPlayingScreen *now_playing)
{
    bool disc = player_disc_status(now_playing->config.player).active;
    NowPlayingStyle style = settings_now_playing_style(now_playing->config.settings);
    now_playing->config.disc_view = disc;
    now_playing->config.cover_draw = NULL;
    if (disc) {
        now_playing->config.cassette_draw = discman_now_playing_draw;
        now_playing->config.cassette_animate = discman_now_playing_animate;
    } else if (style == NOW_PLAYING_CASSETTE) {
        now_playing->config.cassette_draw = cassette_now_playing_draw;
        now_playing->config.cassette_animate = cassette_now_playing_animate;
    } else {
        bool meter =
            style == NOW_PLAYING_VU || style == NOW_PLAYING_SPECTRUM || style == NOW_PLAYING_SCOPE;
        now_playing->config.cassette_draw = style == NOW_PLAYING_SCOPE ? scope_now_playing_draw
                                            : meter                    ? meter_now_playing_draw
                                                                       : NULL;
        now_playing->config.cassette_animate = meter ? meter_now_playing_animate : NULL;
    }
    now_playing_screen_attach(now_playing);
}

static void bind(AppScreens *screens)
{
    (void)screens;
    meter_now_playing_reset();
}

const PlayingModuleEntry STAGE_MODULE_ENTRY = {.module =
                                                   SCREEN_MODULE_ENTRY(SCREEN_MODULE_STAGE, bind),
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
