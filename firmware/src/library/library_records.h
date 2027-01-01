#pragma once

#include "library/library.h"

LibraryStatus library_open_layout(Library *library, ByteSource source, uint32_t size);
bool library_hash_sections(Library *library, void *buffer, uint32_t capacity);

enum {
    TRACK_SIZE = 32,
    ALBUM_SIZE = 16,
    GROUP_SIZE = 12,
    FOLDER_SIZE = 16,
    INDEX_SIZE = 2,
    STRING_SIZE = 1
};
