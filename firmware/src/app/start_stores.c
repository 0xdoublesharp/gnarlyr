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

typedef struct CopiesReader {
    const char *path;
    uint32_t second;
    uint8_t *bytes;
    uint32_t capacity;
    bool (*decode)(const uint8_t *bytes, uint32_t length, void *list);
    void *list;
} CopiesReader;

static StoreLoad read_copy(const CopiesReader *reader, uint32_t offset, uint32_t *length)
{
    HalFile file;
    if (!hal_file_open(&file, reader->path)) {
        return STORE_UNREADABLE;
    }
    uint32_t left = file.size > offset ? file.size - offset : 0;
    *length = left < reader->capacity ? left : reader->capacity;
    bool read = *length == 0 || hal_file_read(file, offset, reader->bytes, *length);
    hal_file_close(&file);
    if (!read) {
        return STORE_UNREADABLE;
    }
    return reader->decode(reader->bytes, *length, reader->list) ? STORE_READY : STORE_EMPTY;
}

static bool repair_first(const CopiesReader *reader, uint32_t length)
{
    return hal_file_write_at(reader->path, 0, reader->bytes, length) &&
           read_copy(reader, 0, &length) == STORE_READY;
}

static StoreLoad read_copies(const CopiesReader *reader)
{
    uint32_t length = 0;
    StoreLoad first = read_copy(reader, 0, &length);
    if (first == STORE_READY) {
        return first;
    }
    StoreLoad second = read_copy(reader, reader->second, &length);
    if (first == STORE_UNREADABLE || second != STORE_READY) {
        return first == STORE_UNREADABLE ? first : second;
    }
    if (repair_first(reader, length)) {
        return STORE_READY;
    }
    second = read_copy(reader, reader->second, &length);
    return second == STORE_READY ? STORE_CORRUPT : second;
}

static bool decode_favorites(const uint8_t *bytes, uint32_t length, void *list)
{
    return favorites_decode(bytes, length, list);
}

StoreLoad favorites_store_read(Favorites *favorites)
{
    uint8_t bytes[FAVORITES_FILE_CAPACITY];
    return read_copies(&(CopiesReader){.path = FAVORITES_STORE_PATH,
                                       .second = FAVORITES_SECOND_COPY,
                                       .bytes = bytes,
                                       .capacity = sizeof bytes,
                                       .decode = decode_favorites,
                                       .list = favorites});
}

static bool decode_bookmarks(const uint8_t *bytes, uint32_t length, void *list)
{
    return bookmarks_decode(bytes, length, list);
}

static void make_room_for_second(void)
{
    HalFile file;
    if (!hal_file_open(&file, SPOKEN_STORE_PATH)) {
        return;
    }
    uint32_t size = file.size;
    hal_file_close(&file);
    if (size < SPOKEN_FILE_BYTES) {
        (void)hal_file_grow(SPOKEN_STORE_PATH, SPOKEN_FILE_BYTES);
    }
}

StoreLoad spoken_store_read(Bookmarks *bookmarks)
{
    uint8_t bytes[BOOKMARKS_FILE_CAPACITY];
    make_room_for_second();
    return read_copies(&(CopiesReader){.path = SPOKEN_STORE_PATH,
                                       .second = SPOKEN_SECOND_COPY,
                                       .bytes = bytes,
                                       .capacity = sizeof bytes,
                                       .decode = decode_bookmarks,
                                       .list = bookmarks});
}
