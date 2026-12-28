#include "library/library_names.h"

bool library_shown_name(const Library *library, uint32_t offset, char *buffer, size_t capacity)
{
    bool read = library_read_string(library, offset, buffer, capacity);
    library_names_translate(buffer, capacity, LIBRARY_NAME_UNKNOWN);
    return read;
}

bool library_shown_title(const Library *library, const LibraryTrack *track, char *buffer,
                         size_t capacity)
{
    bool read = library_read_string(library, track->title, buffer, capacity);
    if ((track->start_ms | track->end_ms) != 0) {
        library_names_translate(buffer, capacity, LIBRARY_NAME_NUMBERED);
    }
    return read;
}
