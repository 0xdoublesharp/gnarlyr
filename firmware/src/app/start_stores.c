#include "favorites_store.h"
#include "hal/storage.h"
#include "spoken_store.h"

static StoreLoad read_file(const char *path, uint8_t *bytes, uint32_t capacity, uint32_t *length)
{
    HalFile file;
    if (!hal_file_open(&file, path)) {
        return STORE_UNREADABLE;
    }
    *length = file.size < capacity ? file.size : capacity;
    bool read = hal_file_read(file, 0, bytes, *length);
    hal_file_close(&file);
    return read ? STORE_READY : STORE_UNREADABLE;
}

StoreLoad favorites_store_read(Favorites *favorites)
{
    uint8_t bytes[FAVORITES_FILE_CAPACITY];
    uint32_t length = 0;
    StoreLoad load = read_file(FAVORITES_STORE_PATH, bytes, sizeof bytes, &length);
    return load != STORE_READY || favorites_decode(bytes, length, favorites) ? load : STORE_EMPTY;
}

StoreLoad spoken_store_read(Bookmarks *bookmarks)
{
    uint8_t bytes[BOOKMARKS_FILE_CAPACITY];
    uint32_t length = 0;
    StoreLoad load = read_file(SPOKEN_STORE_PATH, bytes, sizeof bytes, &length);
    return load != STORE_READY || bookmarks_decode(bytes, length, bookmarks) ? load : STORE_EMPTY;
}
