#include "home_art.h"

#include "core/deadline.h"
#include "gfx/image.h"
#include "ui/icons.h"
#include "ui/label.h"

enum {
    COVER_MARGIN_TOP = 8,
    CAPTION_ROOM = 62,
    SMALLEST_COVER = 64,
    CAPTION_MARGIN = 6,
    CAPTION_GAP = 6,
    CAPTION_LINE_GAP = 2
};

static void update_metadata(HomeArt *art)
{
    PlayerStatus status = player_status(art->player);
    if (art->metadata_known && art->metadata_track == status.has_track &&
        (status.has_track ? art->shown_track == status.track : art->shown_album == art->album)) {
        return;
    }
    art->metadata_known = true;
    art->metadata_track = status.has_track;
    art->shown_track = status.track;
    art->shown_album = art->album;
    art->title[0] = '\0';
    art->artist[0] = '\0';
    LibraryTrack track;
    LibraryAlbum album;
    LibraryGroup artist;
    const Library *library = &art->store->library;
    bool has_track = status.has_track && library_read_track(library, status.track, &track);
    bool has_album = library_read_album(library, art->album, &album);
    if (has_track || has_album) {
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

static bool playing_album(const HomeArt *art, uint16_t *album)
{
    PlayerStatus status = player_status(art->player);
    LibraryTrack track;
    if (!status.has_track || !library_read_track(&art->store->library, status.track, &track)) {
        return false;
    }
    *album = track.album;
    return true;
}

static bool cover_missing(const HomeArt *art, uint16_t album)
{
    Image ignored;
    cover_cache_load_full(art->covers, album);
    return cover_cache_full(art->covers, album, &ignored) != COVER_LOADED;
}

static void show_next_with_a_cover(HomeArt *art, uint32_t count)
{
    for (uint32_t tried = 0; tried < count; tried++) {
        art->album = (uint16_t)((art->album + 1) % count);
        if (!cover_missing(art, art->album)) {
            return;
        }
    }
}

static void cycle(HomeArt *art, uint32_t count, uint32_t now_ms)
{
    if (!art->covers->available) {
        art->album = 0;
        return;
    }
    if (!art->cycling) {
        art->cycling = true;
        art->album = (uint16_t)(count - 1);
        art->next_change_ms = now_ms;
    }
    if (deadline_reached(now_ms, art->next_change_ms)) {
        show_next_with_a_cover(art, count);
        art->next_change_ms = now_ms + HOME_ART_CYCLE_MS;
    }
}

void home_art_update(void *context, uint32_t now_ms)
{
    HomeArt *art = context;
    uint32_t count = album_count(art);
    art->has_album = count > 0;
    if (!art->has_album) {
        return;
    }
    uint16_t album;
    if (playing_album(art, &album)) {
        art->cycling = false;
        art->album = album;
    } else {
        cycle(art, count, now_ms);
    }
    cover_cache_load_full(art->covers, art->album);
    update_metadata(art);
}

static void draw_caption(const HomeArt *art, Canvas *canvas, Rect area)
{
    const Theme *theme = art->theme;
    const Font *font = theme->fonts.small;
    int line = font_line_height(font);
    int title_lines = label_wrap_count(font, art->title, area.width) > 1 &&
                              area.height >= 3 * line + CAPTION_LINE_GAP
                          ? 2
                          : 1;
    int title_height = title_lines * line;
    label_draw_wrapped(canvas, (TextStyle){font, theme->colors.text, false},
                       (Label){{area.x, area.y, area.width, title_height}, art->title});
    int artist_top = area.y + title_height + CAPTION_LINE_GAP;
    if (artist_top + line <= area.y + area.height) {
        label_draw_wrapped(canvas, (TextStyle){font, theme->colors.text_secondary, false},
                           (Label){{area.x, artist_top, area.width, line}, art->artist});
    }
}

void home_art_draw(void *context, Canvas *canvas, Rect area)
{
    const HomeArt *art = context;
    const Theme *theme = art->theme;
    bool below = theme_is_portrait(theme);
    Rect divider =
        below ? (Rect){area.x, area.y, area.width, 1} : (Rect){area.x, area.y, 1, area.height};
    int size = area.height - CAPTION_ROOM;
    bool captions = size >= SMALLEST_COVER;
    size = captions && size < COVER_FULL_SIZE ? size : COVER_FULL_SIZE;
    int left = area.x + (area.width - size) / 2;
    int top = area.y + (below && !captions ? (area.height - size) / 2 : COVER_MARGIN_TOP);
    Rect sky = area;
    int floor = 2 * (top + size + CAPTION_ROOM - COVER_MARGIN_TOP - area.y);
    if (below && captions && floor > sky.height) {
        sky.height = floor;
    }
    home_art_draw_backdrop(canvas, sky, theme);
    canvas_fill_rect(canvas, divider, theme->colors.divider);
    Image cover;
    if (art->has_album && cover_cache_full(art->covers, art->album, &cover) == COVER_LOADED) {
        image_draw_quad(canvas, cover, (Quad){left, size, top, size, top, size});
    } else {
        icon_draw(canvas, ICON_MIXTAPE,
                  (Rect){left + size / 7, top + size / 7, size * 5 / 7, size * 5 / 7},
                  (IconInk){theme->colors.text_secondary, theme->colors.accent});
    }
    if (captions) {
        int caption_top = top + size + CAPTION_GAP;
        draw_caption(art, canvas,
                     (Rect){area.x + CAPTION_MARGIN, caption_top, area.width - 2 * CAPTION_MARGIN,
                            area.y + area.height - caption_top});
    }
}
