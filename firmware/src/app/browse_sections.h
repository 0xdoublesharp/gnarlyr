#pragma once

#include "browse_screen.h"

int browse_sections_at(const BrowseScreen *browse, int index);
ListSections browse_sections_range(const BrowseScreen *browse, int index);
bool artist_album_only(const BrowseScreen *browse, BrowseQuery albums, BrowseQuery *album);
