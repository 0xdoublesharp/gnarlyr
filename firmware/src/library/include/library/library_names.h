#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "library/library.h"

/* A library file keeps these names in English in every language, so sorting, grouping and
   favourites stay the same; only the text on the screen is translated. */
typedef enum LibraryNameKind {
    LIBRARY_NAME_UNKNOWN,
    LIBRARY_NAME_NUMBERED
} LibraryNameKind;

void library_names_translate(char *text, size_t capacity, LibraryNameKind kind);
bool library_shown_name(const Library *library, uint32_t offset, char *buffer, size_t capacity);
bool library_shown_title(const Library *library, const LibraryTrack *track, char *buffer,
                         size_t capacity);
