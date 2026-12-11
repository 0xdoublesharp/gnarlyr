#include "library/library_browse.h"

#include <stddef.h>

static bool album_has_genre_artist(const Library *library, uint16_t album_id, BrowseQuery query)
{
    LibraryAlbum album;
    if (!library_read_album(library, album_id, &album)) {
        return false;
    }
    for (uint32_t track = album.first_track; track < album.first_track + album.track_count;
         track++) {
        if (browse_track_matches(library, query, track)) {
            return true;
        }
    }
    return false;
}

static bool genre_album_next(const Library *library, LibraryGroup group, BrowseQuery query,
                             uint32_t *next, uint16_t *album)
{
    while (*next < group.link_count) {
        if (library_read_index(library, LIBRARY_LINKS, group.first_link + (*next)++, album) &&
            album_has_genre_artist(library, *album, query)) {
            return true;
        }
    }
    return false;
}

bool browse_genre_artist_next(const Library *library, BrowseQuery query, BrowseArtistScan *scan,
                              BrowseItem *item)
{
    uint32_t artists = library_music_count(library, LIBRARY_ARTISTS);
    while (scan->next < artists) {
        uint32_t artist = scan->next++;
        LibraryGroup group;
        uint32_t next = 0;
        uint16_t album;
        query.artist = (uint16_t)artist;
        if (scan->service != NULL) {
            scan->service();
        }
        if (library_read_group(library, LIBRARY_ARTISTS, artist, &group) &&
            genre_album_next(library, group, query, &next, &album)) {
            *item = (BrowseItem){BROWSE_ITEM_GROUP, LIBRARY_ARTISTS, (uint16_t)artist};
            return true;
        }
    }
    return false;
}

static uint32_t genre_artist_count(const Library *library, BrowseQuery query, void (*service)(void))
{
    BrowseArtistScan scan = {.service = service};
    BrowseItem item;
    uint32_t count = 0;
    while (browse_genre_artist_next(library, query, &scan, &item)) {
        count++;
    }
    return count;
}

static bool genre_artist_item(const Library *library, BrowseQuery query, uint32_t position,
                              BrowseItem *item, void (*service)(void))
{
    BrowseArtistScan scan = {.service = service};
    while (browse_genre_artist_next(library, query, &scan, item)) {
        if (position-- == 0) {
            return true;
        }
    }
    return false;
}

static uint32_t genre_album_count(const Library *library, LibraryGroup group, BrowseQuery query)
{
    uint32_t next = 0;
    uint32_t count = 0;
    uint16_t album;
    query.artist = query.subject;
    while (genre_album_next(library, group, query, &next, &album)) {
        count++;
    }
    return count;
}

static bool genre_album_item(const Library *library, LibraryGroup group, BrowseQuery query,
                             uint32_t position, BrowseItem *item)
{
    uint32_t next = 0;
    uint16_t album;
    query.artist = query.subject;
    while (genre_album_next(library, group, query, &next, &album)) {
        if (position-- == 0) {
            *item = (BrowseItem){BROWSE_ITEM_ALBUM, LIBRARY_ARTISTS, album};
            return true;
        }
    }
    return false;
}

uint32_t browse_genre_list_count(const Library *library, BrowseQuery query, void (*service)(void))
{
    if (query.kind == BROWSE_ARTISTS) {
        return genre_artist_count(library, query, service);
    }
    LibraryGroup group;
    return library_read_group(library, LIBRARY_ARTISTS, query.subject, &group)
               ? genre_album_count(library, group, query)
               : 0;
}

bool browse_genre_list_item(const Library *library, BrowseQuery query, uint32_t position,
                            BrowseItem *item, void (*service)(void))
{
    if (query.kind == BROWSE_ARTISTS) {
        return genre_artist_item(library, query, position, item, service);
    }
    LibraryGroup group;
    return library_read_group(library, LIBRARY_ARTISTS, query.subject, &group) &&
           genre_album_item(library, group, query, position, item);
}
