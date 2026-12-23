#include "spoken_store.h"

static bool track_path(const Library *library, uint16_t track, LibraryTrack *record, char *path)
{
    return library_read_track(library, track, record) &&
           library_read_string(library, record->path, path, PLAYER_PATH_CAPACITY);
}

void spoken_store_begin(SpokenStore *store, uint16_t track)
{
    LibraryTrack record;
    char path[PLAYER_PATH_CAPACITY];
    uint16_t chapter = 0;
    store->follow = (SpokenFollow){.known = true, .active = false, .track = track};
    if (!track_path(store->library, track, &record, path) || spoken_kind_of(path) == SPOKEN_NONE) {
        return;
    }
    spoken_chapter_of(store->library, track, &chapter);
    uint32_t key = spoken_record_key(path, &record);
    LibraryFolder folder;
    bool last = key == spoken_track_key(path) ||
                (library_read_folder(store->library, record.folder, &folder) &&
                 chapter + 1 >= folder.track_count);
    store->follow.active = true;
    store->follow.finishes = record.end_ms == 0 && last;
    store->follow.duration_ms = record.duration_ms;
    store->follow.bookmark = (Bookmark){
        .key = key, .track_key = spoken_part_key(path, record.start_ms), .chapter = chapter};
}
