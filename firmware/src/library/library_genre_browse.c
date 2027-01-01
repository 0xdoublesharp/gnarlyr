#include "library/library_browse.h"

#include <stddef.h>

enum {
    TRACK_SERVICE_INTERVAL = 16
};

typedef struct GenreContext {
    const Library *library;
    LibraryGroup genre;
    BrowseQuery query;
    void (*service)(void);
} GenreContext;

/* LIBRARY_GENRES links list every album containing a track of that genre in ascending album ID
 * order, letting genre scans prune albums outside the genre before reading album or track rows. */
static bool genre_has_album(const GenreContext *context, uint16_t target)
{
    uint32_t low = 0;
    uint32_t high = context->genre.link_count;
    while (low < high) {
        uint32_t mid = (low + high) / 2;
        uint16_t album = 0;
        if (!library_read_index(context->library, LIBRARY_LINKS, context->genre.first_link + mid,
                                &album)) {
            return false;
        }
        if (album == target) {
            return true;
        }
        low = album < target ? mid + 1 : low;
        high = album < target ? high : mid;
    }
    return false;
}

static bool album_has_genre_artist(const GenreContext *context, uint16_t album_id)
{
    LibraryAlbum album;
    if (!genre_has_album(context, album_id) ||
        !library_read_album(context->library, album_id, &album)) {
        return false;
    }
    for (uint32_t offset = 0; offset < album.track_count; offset++) {
        if (context->service != NULL && offset != 0 && offset % TRACK_SERVICE_INTERVAL == 0) {
            context->service();
        }
        if (browse_track_matches(context->library, context->query, album.first_track + offset)) {
            return true;
        }
    }
    return false;
}

static bool genre_album_next(const GenreContext *context, uint32_t *next, uint16_t *album)
{
    LibraryGroup group;
    if (!library_read_group(context->library, LIBRARY_ARTISTS, context->query.artist, &group)) {
        return false;
    }
    while (*next < group.link_count) {
        if (context->service != NULL) {
            context->service();
        }
        if (library_read_index(context->library, LIBRARY_LINKS, group.first_link + (*next)++,
                               album) &&
            album_has_genre_artist(context, *album)) {
            return true;
        }
    }
    return false;
}

static bool genre_artist_next(GenreContext *context, BrowseGenreScan *scan, uint16_t *artist)
{
    uint16_t album;
    uint32_t artists = library_music_count(context->library, LIBRARY_ARTISTS);
    while (scan->next < artists) {
        uint32_t album_next = 0;
        context->query.artist = (uint16_t)scan->next++;
        if (scan->service != NULL) {
            scan->service();
        }
        if (genre_album_next(context, &album_next, &album)) {
            *artist = context->query.artist;
            return true;
        }
    }
    return false;
}

bool browse_genre_next(const Library *library, BrowseQuery query, BrowseGenreScan *scan,
                       BrowseItem *item)
{
    GenreContext context = {.library = library, .query = query, .service = scan->service};
    if (query.genre_plus_one == 0 ||
        !library_read_group(library, LIBRARY_GENRES, query.genre_plus_one - 1u, &context.genre)) {
        return false;
    }
    bool by_artist = query.kind == BROWSE_ARTISTS;
    uint16_t found = 0;
    context.query.artist = query.subject;
    bool matched = by_artist ? genre_artist_next(&context, scan, &found)
                             : genre_album_next(&context, &scan->next, &found);
    if (!matched) {
        return false;
    }
    *item = (BrowseItem){by_artist ? BROWSE_ITEM_GROUP : BROWSE_ITEM_ALBUM, LIBRARY_ARTISTS, found};
    return true;
}

uint32_t browse_genre_list_count(const Library *library, BrowseQuery query, void (*service)(void))
{
    BrowseGenreScan scan = {.service = service};
    BrowseItem item;
    uint32_t count = 0;
    while (browse_genre_next(library, query, &scan, &item)) {
        count++;
    }
    return count;
}

bool browse_genre_list_item(const Library *library, BrowseQuery query, uint32_t position,
                            BrowseItem *item, void (*service)(void))
{
    BrowseGenreScan scan = {.service = service};
    while (browse_genre_next(library, query, &scan, item)) {
        if (position-- == 0) {
            return true;
        }
    }
    return false;
}
