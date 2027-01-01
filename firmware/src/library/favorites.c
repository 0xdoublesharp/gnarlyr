#include "library/favorites.h"

#include <stddef.h>

int favorites_index(const Favorites *favorites, uint32_t key)
{
    for (int index = 0; index < favorites->count; index++) {
        if (favorites->keys[index] == key) {
            return index;
        }
    }
    return -1;
}

void favorites_clear(Favorites *favorites)
{
    favorites->count = 0;
}

bool favorites_contains(const Favorites *favorites, uint32_t key)
{
    return favorites_index(favorites, key) >= 0;
}

static void pause_between_albums(FavoritesCollector collector, uint32_t album)
{
    if (collector.between_albums != NULL && album % FAVORITES_ALBUMS_PER_PAUSE == 0) {
        collector.between_albums(collector.context);
    }
}

uint16_t favorites_collect(const Favorites *favorites, const Library *library,
                           FavoritesCollector collector)
{
    if (favorites->count == 0) {
        return 0;
    }
    uint16_t found = 0;
    uint32_t album_count = library_count(library, LIBRARY_ALBUMS);
    for (uint32_t album = 0; album < album_count && found < collector.capacity; album++) {
        pause_between_albums(collector, album);
        uint32_t key;
        if (library_read_album_key(library, album, &key) && favorites_contains(favorites, key)) {
            collector.albums[found++] = (uint16_t)album;
        }
    }
    return found;
}
