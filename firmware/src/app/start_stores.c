#include "favorite_playlist.h"
#include "favorites_store.h"
#include "hal/storage.h"
#include "spoken_store.h"

enum {
    FAVORITE_NAME_CAPACITY = 32
};

static void favorite_list(LibraryExtraPlaylist *extra, uint16_t track)
{
    if (!favorite_playlist_contains(extra, track) && extra->count < LIBRARY_EXTRA_CAPACITY) {
        extra->tracks[extra->count++] = track;
    }
}

static bool same_text(const char *first, const char *second)
{
    uint32_t index = 0;
    while (first[index] == second[index] && second[index] != '\0') {
        index++;
    }
    return first[index] == second[index];
}

static bool copy_favorites_indexed(const Library *library, LibraryExtraPlaylist *extra)
{
    uint32_t count = library_count(library, LIBRARY_PLAYLISTS);
    LibraryGroup group;
    char name[FAVORITE_NAME_CAPACITY];
    extra->playlist = (uint16_t)count;
    for (uint32_t playlist = 0; playlist < count; playlist++) {
        if (!library_read_group(library, LIBRARY_PLAYLISTS, playlist, &group) ||
            !library_read_string(library, group.name, name, sizeof name)) {
            return false;
        }
        if (same_text(name, extra->name)) {
            if (group.link_count > LIBRARY_EXTRA_CAPACITY) {
                return false;
            }
            extra->playlist = (uint16_t)playlist;
            for (uint16_t link = 0; link < group.link_count; link++) {
                uint16_t track = 0;
                if (!library_read_index(library, LIBRARY_LINKS, group.first_link + link, &track) ||
                    track >= library_count(library, LIBRARY_TRACKS)) {
                    return false;
                }
                favorite_list(extra, track);
            }
            return true;
        }
    }
    return true;
}

bool favorite_playlist_read(const Library *library, LibraryExtraPlaylist *extra, uint16_t *indexed)
{
    FavoritePlaylistAdded added;
    if (!copy_favorites_indexed(library, extra)) {
        return false;
    }
    *indexed = extra->count;
    HalFile file;
    bool read = hal_file_open(&file, FAVORITE_ADDED_PATH);
    if (read) {
        read = file.size >= sizeof added && hal_file_read(file, 0, &added, sizeof added);
        hal_file_close(&file);
    }
    if (read && added.fingerprint == library_fingerprint(library)) {
        bool snapshot = (added.count & FAVORITE_PLAYLIST_SNAPSHOT) != 0;
        uint16_t count = (uint16_t)(added.count & ~FAVORITE_PLAYLIST_SNAPSHOT);
        if (count > LIBRARY_EXTRA_CAPACITY) {
            return true;
        }
        for (uint16_t index = 0; index < count; index++) {
            if (added.tracks[index] >= library_count(library, LIBRARY_TRACKS)) {
                return true;
            }
        }
        if (snapshot) {
            extra->count = 0;
            *indexed = 0;
        }
        for (uint16_t index = 0; index < count; index++) {
            favorite_list(extra, added.tracks[index]);
        }
    }
    return true;
}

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
