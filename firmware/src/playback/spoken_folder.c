#include "playback/spoken.h"

#include <stddef.h>

#include "core/hash.h"

enum {
    PATH_CAPACITY = 520
};

static const char *relative(const char *path)
{
    while (*path == '/') {
        path++;
    }
    return path;
}

static size_t text_length(const char *text)
{
    size_t length = 0;
    while (text[length] != '\0') {
        length++;
    }
    return length;
}

static size_t last_slash(const char *text)
{
    size_t found = text_length(text);
    for (size_t index = 0; text[index] != '\0'; index++) {
        if (text[index] == '/') {
            found = index;
        }
    }
    return found;
}

bool spoken_folder_key(const Library *library, uint16_t folder, uint32_t *key)
{
    uint16_t track = 0;
    LibraryTrack record;
    LibraryFolder sheet;
    char path[PATH_CAPACITY];
    if (!spoken_chapter_track(library, folder, 0, &track) ||
        !library_read_track(library, track, &record) ||
        !library_read_folder(library, folder, &sheet) ||
        !library_read_string(library, record.path, path, sizeof path)) {
        return false;
    }
    bool whole = (sheet.flags & LIBRARY_FOLDER_SHEET) != 0;
    *key = hash_update(HASH_START, relative(path),
                       whole ? text_length(relative(path)) : last_slash(relative(path)));
    return true;
}

bool spoken_folder_holds(const Library *library, uint16_t folder, uint16_t track)
{
    LibraryFolder record;
    if (!library_read_folder(library, folder, &record)) {
        return false;
    }
    for (uint16_t index = 0; index < record.track_count; index++) {
        uint16_t candidate = 0;
        if (spoken_chapter_track(library, folder, index, &candidate) && candidate == track) {
            return true;
        }
    }
    return false;
}
