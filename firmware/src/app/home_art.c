#include "home_art.h"

#include <string.h>

#include "core/deadline.h"
#include "gfx/image.h"
#include "ui/icons.h"
#include "ui/label.h"
#include "ui/marquee.h"

enum {
    COVER_TRIES = 8,
    COVER_MARGIN_TOP = 8,
    CAPTION_ROOM = 62,
    SMALLEST_COVER = 64,
    CAPTION_MARGIN = 6,
    CAPTION_GAP = 6,
    CAPTION_LINE_GAP = 2
};

static void update_metadata(HomeArt *art, const PlayerStatus *status)
{
    if (art->metadata_known && art->metadata_track == status->has_track &&
        (status->has_track ? art->shown_track == status->track : art->shown_album == art->album)) {
        return;
    }
    art->metadata_known = true;
    art->metadata_track = status->has_track;
    art->shown_track = status->track;
    art->shown_album = art->album;
    art->text_changed_ms = art->now_ms;
    art->title[0] = '\0';
    art->artist[0] = '\0';
    LibraryTrack track;
    LibraryAlbum album;
    LibraryGroup artist;
    const Library *library = &art->store->library;
    bool has_track = status->has_track && library_read_track(library, status->track, &track);
    if (has_track || library_read_album(library, art->album, &album)) {
        library_read_string(library, has_track ? track.title : album.title, art->title,
                            sizeof art->title);
        uint16_t id = has_track ? track.artist : album.album_artist;
        LibrarySection section = has_track ? LIBRARY_ARTISTS : LIBRARY_ALBUM_ARTISTS;
        if (library_read_group(library, section, id, &artist)) {
            library_read_string(library, artist.name, art->artist, sizeof art->artist);
        }
    }
}

static uint32_t album_count(const HomeArt *art)
{
    return art->store->available ? library_music_count(&art->store->library, LIBRARY_ALBUMS) : 0;
}

static bool has_cover(const HomeArt *art, uint16_t album)
{
    uint32_t record;
    return covers_find(&art->covers->covers, library_album_key(&art->store->library, album),
                       &record);
}

static void find_next_cover(HomeArt *art, uint32_t count, uint32_t now_ms)
{
    for (uint32_t tries = 0; tries < COVER_TRIES; tries++) {
        art->tried++;
        uint16_t album = (uint16_t)((art->album + art->tried) % count);
        bool found = has_cover(art, album);
        if (found || art->tried >= count) {
            art->album = found ? album : art->album;
            art->tried = 0;
            art->next_change_ms = now_ms + HOME_ART_CYCLE_MS;
            return;
        }
    }
}

static void cycle(HomeArt *art, uint32_t count, uint32_t now_ms)
{
    if (!art->covers->available || art->covers->covers.count == 0) {
        art->cycling = false;
        art->album = 0;
        return;
    }
    if (!art->cycling) {
        art->cycling = true;
        art->tried = 0;
        art->album = (uint16_t)(count - 1);
        art->next_change_ms = now_ms;
    }
    if (deadline_reached(now_ms, art->next_change_ms)) {
        find_next_cover(art, count, now_ms);
    }
}

void home_art_update(void *context, uint32_t now_ms)
{
    HomeArt *art = context;
    art->now_ms = now_ms;
    uint32_t count = album_count(art);
    art->has_album = count > 0;
    if (!art->has_album) {
        return;
    }
    PlayerStatus status = player_status(art->player);
    if (status.has_track) {
        art->cycling = false;
        art->album = LIBRARY_NONE;
        cover_cache_load_track(art->covers, status.track);
    } else {
        cycle(art, count, now_ms);
        cover_cache_load_full(art->covers, art->album);
    }
    update_metadata(art, &status);
}

static void draw_caption(const HomeArt *art, Canvas *canvas, Rect area)
{
    const Theme *theme = art->theme;
    const Font *font = theme->fonts.small;
    TextStyle title_style = {font, theme->colors.text, false};
    int line = font_line_height(font);
    uint32_t elapsed_ms = art->now_ms - art->text_changed_ms;
    bool two_line = label_wrap_count(font, art->title, area.width) > 1 &&
                    area.height >= 3 * line + CAPTION_LINE_GAP;
    int title_height = two_line ? 2 * line : line;
    if (theme->horizon) {
        Rect scrim = {area.x - CAPTION_MARGIN + 1, area.y - 2, area.width + 2 * CAPTION_MARGIN - 2,
                      title_height + line + CAPTION_LINE_GAP + 4};
        canvas_fill_rect(canvas, scrim, theme->colors.backdrop_bottom);
    }
    const char *bottom_title = art->title;
    int bottom_top = area.y;
    if (two_line) {
        size_t first = label_wrap_line(font, art->title, area.width);
        bottom_title = art->title + first;
        while (*bottom_title == ' ') {
            bottom_title++;
        }
        char top_text[sizeof art->title];
        size_t copy = first < sizeof top_text - 1 ? first : sizeof top_text - 1;
        memcpy(top_text, art->title, copy);
        top_text[copy] = '\0';
        Rect top_area =
            label_centered_area(font, (Rect){area.x, area.y, area.width, line}, top_text);
        label_draw(canvas, title_style, (Label){top_area, top_text});
        bottom_top += line;
    }
    label_draw_marquee(canvas, title_style,
                       (Label){{area.x, bottom_top, area.width, line}, bottom_title},
                       &theme->marquee, elapsed_ms, 0, MARQUEE_DRAW_CENTERED);
    int artist_top = area.y + title_height + CAPTION_LINE_GAP;
    if (artist_top + line <= area.y + area.height) {
        label_draw_marquee(
            canvas,
            (TextStyle){font, theme->draw_art ? theme->colors.text_secondary : theme->colors.accent,
                        false},
            (Label){{area.x, artist_top, area.width, line}, art->artist}, &theme->marquee,
            elapsed_ms, 0, MARQUEE_DRAW_CENTERED);
    }
}

void home_art_draw(void *context, Canvas *canvas, Rect area)
{
    const HomeArt *art = context;
    const Theme *theme = art->theme;
    Canvas clipped = canvas_clipped(canvas, area);
    canvas = &clipped;
    bool below = theme_is_portrait(theme);
    Rect divider =
        below ? (Rect){area.x, area.y, area.width, 1} : (Rect){area.x, area.y, 1, area.height};
    int caption_room = CAPTION_ROOM;
    if (BOARD_DISPLAY_HEIGHT == 170 &&
        area.height >= SMALLEST_COVER + CAPTION_ROOM + COVER_MARGIN_TOP + CAPTION_GAP &&
        label_wrap_count(theme->fonts.small, art->title, area.width - 2 * CAPTION_MARGIN) > 1) {
        caption_room += COVER_MARGIN_TOP + CAPTION_GAP;
    }
    if (BOARD_OPEN_REEL && !below) {
        caption_room = COVER_MARGIN_TOP + CAPTION_GAP + 3 * font_line_height(theme->fonts.small) +
                       CAPTION_LINE_GAP;
    }
    int size = area.height - caption_room;
    bool captions = size >= SMALLEST_COVER;
    if (!captions) {
        size = area.height - (below ? 2 : 1) * COVER_MARGIN_TOP;
    }
    int limit = BOARD_OPEN_REEL && !below ? area.width - 12 : COVER_FULL_SIZE;
    size = size < limit ? size : limit;
    size = size < area.width ? size : area.width;
    int left = area.x + (area.width - size) / 2;
    int top = area.y + (below && !captions ? (area.height - size) / 2 : COVER_MARGIN_TOP);
    Rect sky = area;
    int floor = 2 * (top + size + caption_room - COVER_MARGIN_TOP - area.y);
    if (below && captions && floor > sky.height) {
        sky.height = floor;
    }
    home_art_draw_backdrop(canvas, sky, theme);
    canvas_fill_rect(canvas, divider, theme->colors.divider);
    Image cover;
    Rect cover_box = {left, top, size, size};
    if (!rect_is_empty(rect_intersection(canvas->clip, cover_box))) {
        if (art->has_album && cover_cache_full(art->covers, art->album, &cover) == COVER_LOADED) {
            image_draw_quad(canvas, cover, (Quad){left, size, top, size, top, size});
        } else {
            icon_draw(canvas, BOARD_OPEN_REEL ? ICON_ALBUM : ICON_MIXTAPE,
                      (Rect){left + size / 7, top + size / 7, size * 5 / 7, size * 5 / 7},
                      (IconInk){theme->colors.text_secondary, theme->colors.accent});
        }
    }
    if (BOARD_OPEN_REEL) {
        home_art_draw_progress(art, canvas, (Rect){left, top + size, size, 3});
    }
    if (captions) {
        int caption_top = top + size + CAPTION_GAP;
        draw_caption(art, canvas,
                     (Rect){area.x + CAPTION_MARGIN, caption_top, area.width - 2 * CAPTION_MARGIN,
                            area.y + area.height - caption_top});
    }
}
