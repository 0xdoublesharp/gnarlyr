#include "now_playing_screen.h"

#include "cover_cache.h"

void now_playing_cover_draw(Canvas *canvas, Image cover, Rect area, bool edge)
{
    if (edge && !BOARD_OPEN_REEL) {
        image_draw_cover_bicubic(canvas, cover, area);
        return;
    }
    Quad square = {area.x, area.width, area.y, area.height, area.y, area.height};
    bool smooth = (BOARD_OPEN_REEL || !BOARD_COMPACT_DISPLAY) && area.width > COVER_FULL_SIZE;
    void (*draw_art)(Canvas *, Image, Quad) = smooth ? image_draw_quad_smooth : image_draw_quad;
    draw_art(canvas, cover, square);
}

Screen *now_playing_screen_init(NowPlayingScreen *now_playing, NowPlayingConfig config)
{
    if (config.cover_draw == NULL) {
        config.cover_draw = now_playing_cover_draw;
    }
    now_playing_screen_setup(now_playing, config);
    now_playing_screen_bind(now_playing);
    return &now_playing->screen;
}
