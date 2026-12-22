#include "favorite_playlist.h"

#include <stddef.h>

static const char NAME[] = "Favorite Tracks";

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
