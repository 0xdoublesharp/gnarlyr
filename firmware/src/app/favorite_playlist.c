#include "favorite_playlist.h"

#include <stddef.h>

#include "core/i18n.h"

const char FAVORITE_PLAYLIST_PATH[] = "/Favorite Tracks.m3u";
const char FAVORITE_ADDED_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/favorite_added.bin";

FavoritePlaylistIndex favorite_playlist_index;

const char *favorite_playlist_message(FavoritePlaylistResult result)
{
    static const StringId MESSAGES[] = {STR_FAVORITE_ADDED, STR_FAVORITE_ALREADY,
                                        STR_FAVORITE_FAILED, STR_FAVORITE_REMOVED,
                                        STR_FAVORITES_NOT_SAVED};
    return i18n_text(MESSAGES[result]);
}
