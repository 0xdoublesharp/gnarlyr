#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "library/library.h"

extern const char FAVORITE_PLAYLIST_PATH[];
extern const char FAVORITE_ADDED_PATH[];

typedef enum FavoritePlaylistResult {
    FAVORITE_PLAYLIST_ADDED,
    FAVORITE_PLAYLIST_PRESENT,
    FAVORITE_PLAYLIST_FAILED
} FavoritePlaylistResult;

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

void favorite_playlist_attach(Library *library);
bool favorite_playlist_read(const Library *library, LibraryExtraPlaylist *extra, uint16_t *indexed);
FavoritePlaylistResult favorite_playlist_add(const Library *library, uint16_t track);
const char *favorite_playlist_message(FavoritePlaylistResult result);
