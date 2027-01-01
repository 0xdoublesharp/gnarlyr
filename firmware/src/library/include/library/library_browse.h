#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "library/library.h"

typedef enum BrowseKind {
    BROWSE_ARTISTS,
    BROWSE_ALBUM_ARTISTS,
    BROWSE_GENRES,
    BROWSE_ALBUMS,
    BROWSE_ALL_SONGS,
    BROWSE_GROUP_ALBUMS,
    BROWSE_ALBUM_TRACKS,
    BROWSE_FOLDER,
    BROWSE_PLAYLISTS,
    BROWSE_PLAYLIST_TRACKS,
    BROWSE_FOLDER_TREE,
    BROWSE_SINGLE_TRACK
} BrowseKind;

typedef struct BrowseQuery {
    BrowseKind kind;
    uint16_t subject;
    uint16_t artist;
    uint16_t genre_plus_one;
    uint8_t group;
} BrowseQuery;

typedef struct BrowseGenreScan {
    uint32_t next;
    void (*service)(void);
} BrowseGenreScan;

typedef enum BrowseItemKind {
    BROWSE_ITEM_GROUP,
    BROWSE_ITEM_ALBUM,
    BROWSE_ITEM_TRACK,
    BROWSE_ITEM_FOLDER
} BrowseItemKind;

typedef struct BrowseItem {
    BrowseItemKind kind;
    LibrarySection group;
    uint16_t index;
} BrowseItem;

typedef struct BrowseText {
    char *label;
    size_t label_capacity;
    char *detail;
    size_t detail_capacity;
} BrowseText;

BrowseQuery browse_root_query(BrowseKind kind);
static inline bool browse_genre_list(BrowseQuery query)
{
    return query.genre_plus_one != 0 &&
           (query.kind == BROWSE_ARTISTS || query.kind == BROWSE_GROUP_ALBUMS);
}

bool browse_track_matches(const Library *library, BrowseQuery query, uint32_t track_index);
bool browse_genre_next(const Library *library, BrowseQuery query, BrowseGenreScan *scan,
                       BrowseItem *item);
uint32_t browse_genre_list_count(const Library *library, BrowseQuery query, void (*service)(void));
bool browse_genre_list_item(const Library *library, BrowseQuery query, uint32_t position,
                            BrowseItem *item, void (*service)(void));
uint32_t browse_count(const Library *library, BrowseQuery query);
bool browse_item(const Library *library, BrowseQuery query, uint32_t position, BrowseItem *item);
bool browse_track_links(const Library *library, BrowseQuery query, LibraryGroup *links);
bool browse_find_track(const Library *library, BrowseQuery query, uint16_t track,
                       uint32_t *position);
bool browse_child(BrowseQuery parent, BrowseItem item, BrowseQuery *child);
bool browse_item_text(const Library *library, BrowseQuery query, BrowseItem item, BrowseText text);
BrowseQuery browse_play_source(const Library *library, BrowseQuery query, uint32_t *position);
bool browse_title(const Library *library, BrowseQuery query, char *buffer, size_t capacity);
void browse_drive_label(char *label, size_t capacity);
