#include "favorite_playlist.h"

#include <stddef.h>

#include "core/i18n.h"

const char FAVORITE_PLAYLIST_PATH[] = "/Favorite Tracks.m3u";
const char FAVORITE_ADDED_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/favorite_added.bin";

static const char NAME[] = "Favorite Tracks";

FavoritePlaylistIndex favorite_playlist_index;

void favorite_playlist_attach(Library *library)
{
    FavoritePlaylistIndex *index = &favorite_playlist_index;
    index->extra.name = NAME;
    index->extra.count = 0;
    library->extra = NULL;
    if (favorite_playlist_read(library, &index->extra, &index->indexed)) {
        library->extra = &index->extra;
    }
}

const char *favorite_playlist_message(FavoritePlaylistResult result)
{
    static const StringId MESSAGES[] = {STR_FAVORITE_ADDED, STR_FAVORITE_ALREADY,
                                        STR_FAVORITE_FAILED, STR_FAVORITE_REMOVED,
                                        STR_FAVORITES_NOT_SAVED};
    return i18n_text(MESSAGES[result]);
}
