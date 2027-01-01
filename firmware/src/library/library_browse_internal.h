#pragma once

#include "library/library_browse.h"

bool browse_is_sheet(const Library *library, uint32_t index);
bool browse_track_of_folder(const Library *library, uint16_t folder, bool last, uint16_t *track);
bool browse_sheet_of(const Library *library, uint16_t folder, uint16_t track, uint16_t *sheet);
