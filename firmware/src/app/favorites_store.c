#include "favorites_store.h"

#include "core/i18n.h"
#include "store_copies.h"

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
    return favorites_contains(&store->favorites, library_album_key(store->library, album));
}

static bool save(const FavoritesStore *store)
{
    if (store->unread) {
        return false;
    }
    uint8_t bytes[FAVORITES_FILE_CAPACITY];
    uint32_t length = favorites_encode(&store->favorites, bytes);
    uint32_t place = store_copies_place(FAVORITES_SECOND_COPY, store->first_damaged);
    return store_copies_write(FAVORITES_STORE_PATH, place, bytes, length);
}

FavoriteResult favorites_store_toggle_album(FavoritesStore *store, uint16_t album)
{
    uint32_t key = library_album_key(store->library, album);
    Favorites *list = &store->favorites;
    int removed;
    if (!favorites_edit(list, key, &removed)) {
        return (FavoriteResult){.change = FAVORITE_FULL, .saved = true};
    }
    bool saved = save(store);
    if (saved) {
        store->revision++;
    } else if (removed >= 0) {
        for (int index = list->count++; index > removed; index--) {
            list->keys[index] = list->keys[index - 1];
        }
        list->keys[removed] = key;
    } else {
        list->count--;
    }
    return (FavoriteResult){.change = removed >= 0 ? FAVORITE_REMOVED : FAVORITE_ADDED,
                            .saved = saved};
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
