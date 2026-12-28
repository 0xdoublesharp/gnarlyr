#include "favorite_playlist.h"

#include <stddef.h>
#include <string.h>

static const char NAME[LIBRARY_EXTRA_NAME_BYTES] = "Favorite Tracks";

/* Runs from the start module, which other modules replace, so the name is copied. */
void favorite_playlist_attach(Library *library)
{
    FavoritePlaylistIndex *index = &favorite_playlist_index;
    memcpy(index->extra.name, NAME, sizeof NAME);
    index->extra.count = 0;
    library->extra = NULL;
    if (favorite_playlist_read(library, &index->extra, &index->indexed)) {
        library->extra = &index->extra;
    }
}
