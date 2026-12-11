#include "library/library_browse.h"

#include <stddef.h>

enum {
    TRACK_SERVICE_INTERVAL = 16
};

static bool album_has_genre_artist(const Library *library, uint16_t album_id, BrowseQuery query,
                                   void (*service)(void))
{
    LibraryAlbum album;
    if (!library_read_album(library, album_id, &album)) {
        return false;
    }
    for (uint32_t offset = 0; offset < album.track_count; offset++) {
        if (service != NULL && offset != 0 && offset % TRACK_SERVICE_INTERVAL == 0) {
            service();
        }
        if (browse_track_matches(library, query, album.first_track + offset)) {
            return true;
        }
    }
    return false;
}

static bool genre_album_next(const Library *library, BrowseQuery query, BrowseGenreScan *scan,
                             uint16_t *album)
{
    LibraryGroup group;
    if (!library_read_group(library, LIBRARY_ARTISTS, query.artist, &group)) {
        return false;
    }
    while (scan->next < group.link_count) {
        if (scan->service != NULL) {
            scan->service();
        }
        if (library_read_index(library, LIBRARY_LINKS, group.first_link + scan->next++, album) &&
            album_has_genre_artist(library, *album, query, scan->service)) {
            return true;
        }
    }
    return false;
}

bool browse_genre_next(const Library *library, BrowseQuery query, BrowseGenreScan *scan,
                       BrowseItem *item)
{
    uint16_t album;
    if (query.kind != BROWSE_ARTISTS) {
        query.artist = query.subject;
        if (!genre_album_next(library, query, scan, &album)) {
            return false;
        }
        *item = (BrowseItem){BROWSE_ITEM_ALBUM, LIBRARY_ARTISTS, album};
        return true;
    }
    uint32_t artists = library_music_count(library, LIBRARY_ARTISTS);
    while (scan->next < artists) {
        query.artist = (uint16_t)scan->next++;
        BrowseGenreScan albums = {.service = scan->service};
        if (scan->service != NULL) {
            scan->service();
        }
        if (genre_album_next(library, query, &albums, &album)) {
            *item = (BrowseItem){BROWSE_ITEM_GROUP, LIBRARY_ARTISTS, query.artist};
            return true;
        }
    }
    return false;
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
