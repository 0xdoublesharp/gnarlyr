#include "favorites_store.h"

#include "core/i18n.h"

const char FAVORITES_STORE_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/favorites.bin";

void favorites_store_load(FavoritesStore *store, const Library *library)
{
    store->library = library;
    store->revision++;
    favorites_clear(&store->favorites);
    StoreLoad load = favorites_store_read(&store->favorites);
    store->unread = store_blocking(load);
    store->first_damaged = load == STORE_CORRUPT;
}

bool favorites_store_contains_album(const FavoritesStore *store, uint16_t album)
{
    uint32_t key;
    return store->favorites.count != 0 && library_read_album_key(store->library, album, &key) &&
           favorites_contains(&store->favorites, key);
}

const char *favorites_store_message(FavoriteResult result)
{
    if (!result.saved) {
        return i18n_text(STR_FAVORITES_NOT_SAVED);
    }
    switch (result.change) {
    case FAVORITE_ADDED:
        return i18n_text(STR_FAVORITE_ADDED);
    case FAVORITE_REMOVED:
        return i18n_text(STR_FAVORITE_REMOVED);
    case FAVORITE_FULL:
        return i18n_text(STR_FAVORITES_FULL);
    }
    return "";
}
