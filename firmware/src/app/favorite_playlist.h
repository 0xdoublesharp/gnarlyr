#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "core/drive_path.h"
#include "library/library.h"

#define FAVORITE_PLAYLIST_SIGNATURE "\n#" FIRMWARE_NAME "-FAVORITES\n"
#define FAVORITE_PLAYLIST_INTERNAL DRIVE_PATH_INTERNAL_ROOT "/Favorite Tracks.m3u"

extern const char FAVORITE_PLAYLIST_PATH[];
static const char FAVORITE_ADDED_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/favorite_added.bin";

typedef enum FavoritePlaylistResult {
    FAVORITE_PLAYLIST_ADDED,
    FAVORITE_PLAYLIST_PRESENT,
    FAVORITE_PLAYLIST_FAILED,
    FAVORITE_PLAYLIST_REMOVED,
    FAVORITE_PLAYLIST_NOT_SAVED
} FavoritePlaylistResult;

enum {
    FAVORITE_PLAYLIST_BYTES = 32 * 1024,
    FAVORITE_PLAYLIST_SNAPSHOT = 1u << 15
};

typedef struct FavoritePlaylistAdded {
    uint32_t fingerprint;
    uint16_t count;
    uint16_t tracks[LIBRARY_EXTRA_CAPACITY];
} FavoritePlaylistAdded;

typedef struct FavoritePlaylistIndex {
    LibraryExtraPlaylist extra;
    uint16_t indexed;
} FavoritePlaylistIndex;

extern FavoritePlaylistIndex favorite_playlist_index;

static inline bool favorite_playlist_contains(const LibraryExtraPlaylist *extra, uint16_t track)
{
    for (uint16_t index = 0; index < extra->count; index++) {
        if (extra->tracks[index] == track) {
            return true;
        }
    }
    return false;
}

void favorite_playlist_attach(Library *library);
bool favorite_playlist_read(const Library *library, LibraryExtraPlaylist *extra, uint16_t *indexed);
FavoritePlaylistResult favorite_playlist_add(const Library *library, uint16_t track);
FavoritePlaylistResult favorite_playlist_remove(const Library *library, uint16_t track);
const char *favorite_playlist_message(FavoritePlaylistResult result);
