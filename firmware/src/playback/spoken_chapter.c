#include "playback/spoken.h"

static bool is_part(const LibraryTrack *track)
{
    return track->start_ms != 0 || track->end_ms != 0;
}

bool spoken_chapter_of(const Library *library, uint16_t track, uint16_t *chapter)
{
    LibraryTrack record;
    LibraryFolder folder;
    if (!library_read_track(library, track, &record)) {
        return false;
    }
    if (is_part(&record)) {
        *chapter = (uint16_t)(record.number > 0 ? record.number - 1 : 0);
        return true;
    }
    if (!library_read_folder(library, record.folder, &folder)) {
        return false;
    }
    for (uint16_t index = 0; index < folder.track_count; index++) {
        uint16_t candidate = 0;
        if (spoken_chapter_track(library, record.folder, index, &candidate) && candidate == track) {
            *chapter = index;
            return true;
        }
    }
    return false;
}
