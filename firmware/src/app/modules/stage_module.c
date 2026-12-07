#include "artist_album.h"
#include "browse_sections.h"
#include "modules/modules.h"
#include "screens/cassette_now_playing.h"
#include "screens/meter_now_playing.h"

static void attach(NowPlayingScreen *now_playing)
{
    NowPlayingStyle style = settings_now_playing_style(now_playing->config.settings);
    if (style == NOW_PLAYING_CASSETTE) {
        now_playing->config.cassette_draw = cassette_now_playing_draw;
        now_playing->config.cassette_animate = cassette_now_playing_animate;
    } else {
        bool meter = style == NOW_PLAYING_VU || style == NOW_PLAYING_SPECTRUM;
        now_playing->config.cassette_draw = meter ? meter_now_playing_draw : NULL;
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
                                               .song_actions = browse_pool_song_actions};
