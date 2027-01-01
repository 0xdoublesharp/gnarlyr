#pragma once

#include "settings/settings.h"

enum {
    MUSIC_ALBUMS = 0,
    MUSIC_ARTISTS = 1,
    MUSIC_FAVORITES = 2,
    MUSIC_PLAYLISTS = 3,
    MUSIC_FOLDERS = 4,
    MUSIC_COVER_FLOW = 5,
    MUSIC_SMART_LISTS = 6,
    MUSIC_ALL_SONGS = 7,
    MUSIC_GENRES = 9,
    MUSIC_PERSONAL_TAGS = 10,
    MUSIC_SEARCH = 11
};

static inline int music_slot(int item)
{
    Settings defaults = settings_defaults();
    int slot = 0;
    while (defaults.music_order[slot] != item) {
        slot++;
    }
    return slot;
}

static inline int music_row(int item)
{
    Settings defaults = settings_defaults();
    int row = 0;
    for (int slot = 0; slot < music_slot(item); slot++) {
        row += (int)(SETTINGS_MUSIC_CORE_MASK >> defaults.music_order[slot] & 1u);
    }
    return row;
}
