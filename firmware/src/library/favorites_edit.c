#include "library/favorites.h"

#include "core/bytes.h"
#include "core/record.h"
#include "favorites_format.h"

static void remove_at(Favorites *favorites, int position)
{
    for (int index = position; index + 1 < favorites->count; index++) {
        favorites->keys[index] = favorites->keys[index + 1];
    }
    favorites->count--;
}

bool favorites_edit(Favorites *favorites, uint32_t key, int *removed)
{
    *removed = favorites_index(favorites, key);
    if (*removed >= 0) {
        remove_at(favorites, *removed);
        return true;
    }
    if (favorites->count == FAVORITES_CAPACITY) {
        return false;
    }
    favorites->keys[favorites->count++] = key;
    return true;
}

bool favorites_toggle(Favorites *favorites, uint32_t key)
{
    int removed;
    return favorites_edit(favorites, key, &removed) && removed < 0;
}

uint32_t favorites_encode(const Favorites *favorites, uint8_t *bytes)
{
    record_begin(bytes, &KIND);
    bytes_put_le16(bytes + COUNT_FIELD, favorites->count);
    uint32_t offset = KEYS_FIELD;
    for (int index = 0; index < favorites->count; index++, offset += KEY_SIZE) {
        bytes_put_le32(bytes + offset, favorites->keys[index]);
    }
    record_seal(bytes, offset);
    return offset + CHECKSUM_SIZE;
}
