#include "home_art.h"

#include "core/seam.h"
#include "screens/now_playing_screen.h"
#include "ui/marquee.h"

void home_art_init(HomeArt *art, CoverCache *covers, const LibraryStore *store, Player *player,
                   const Theme *theme)
{
    *art = (HomeArt){.covers = covers, .store = store, .player = player, .theme = theme};
}

#if BOARD_OPEN_REEL
CORE_SEAM void home_art_draw_progress(const HomeArt *art, Canvas *canvas, Rect bar)
{
    if (art->metadata_track && art->player != NULL &&
        !rect_is_empty(rect_intersection(canvas->clip, bar))) {
        PlayerStatus status = player_status(art->player);
        if (status.has_track && status.duration_ms > 0 && status.track == art->shown_track) {
            int length =
                now_playing_progress_width(status.position_ms, status.duration_ms, bar.width);
            marquee_watch_area(MARQUEE_BAND_TIME, bar);
            canvas_fill_rect(canvas, bar, art->theme->colors.divider);
            bar.width = length;
            canvas_fill_rect(canvas, bar, art->theme->colors.accent);
        }
    }
}
#endif
