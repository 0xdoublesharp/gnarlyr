#include "favorite_playlist.h"

#include <stddef.h>

#include "core/i18n.h"

const char FAVORITE_PLAYLIST_PATH[] = "/Favorite Tracks.m3u";
const char FAVORITE_ADDED_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/favorite_added.bin";

static const char NAME[] = "Favorite Tracks";

static LibraryExtraPlaylist extra;
static uint16_t indexed;

static bool listed(uint16_t track)
{
    for (uint16_t index = 0; index < extra.count; index++) {
        if (extra.tracks[index] == track) {
            return true;
        }
    }
    return false;
}

static void list(uint16_t track)
{
    if (!listed(track) && extra.count < LIBRARY_EXTRA_CAPACITY) {
        extra.tracks[extra.count++] = track;
    }
}

void favorite_playlist_attach(Library *library)
{
    extra.name = NAME;
    extra.count = 0;
    library->extra = NULL;
    if (favorite_playlist_read(library, &extra, &indexed)) {
        library->extra = &extra;
    }
}

bool favorite_playlist_list(const Library *library, uint16_t track, uint16_t *first_added)
{
    if (library->extra != &extra || listed(track)) {
        return false;
    }
    list(track);
    *first_added = indexed;
    return true;
}

const char *favorite_playlist_message(FavoritePlaylistResult result)
{
    static const StringId MESSAGES[] = {STR_FAVORITE_ADDED, STR_FAVORITE_ALREADY,
                                        STR_FAVORITE_FAILED};
    return i18n_text(MESSAGES[result]);
}
