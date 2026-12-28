#pragma once

#include "library/library_view.h"
#include "library/sort_key.h"

enum {
    BANK_BYTES = LIBRARY_VIEW_WORK_BYTES / 2,
    INPUT_TRACKS = 128,
    TREE_DEPTH = 64,
    TREE_BITMAP_BYTES = 8192,
    TREE_CACHE_BYTES = 512,
    PAGE_TRACKS = TREE_CACHE_BYTES * 8,
    TREE_NO_PAGE = 0xFF,
    TREE_ZERO = 0,
    TREE_MARK,
    TREE_WALK,
    ANSWER_KINDS = 3,
    ANSWERED_GROUPS = 768
};

typedef struct FolderFrame {
    uint16_t folder;
    uint16_t next;
    uint8_t phase;
} FolderFrame;

typedef struct SortKeyCache {
    uint32_t number;
    uint16_t track;
    bool valid;
    char key[SORT_KEY_CAPACITY];
} SortKeyCache;

/* Whether the name of an artist, album artist or genre holds the text, for the first ones two bits
   each and for the others only the last one asked for. */
typedef struct GroupAnswers {
    uint8_t first[ANSWERED_GROUPS / 4];
    uint16_t other;
    uint8_t other_answer;
} GroupAnswers;

typedef struct ViewPrivate {
    union {
        struct {
            char needle[SORT_KEY_CAPACITY];
            GroupAnswers answers[ANSWER_KINDS];
            uint8_t tree_cache[TREE_CACHE_BYTES];
            union {
                FolderFrame folders[TREE_DEPTH];
                uint8_t hits[LIBRARY_VIEW_PAGE_TRACKS / 8];
            };
            uint16_t marked;
            uint8_t tree_phase;
            uint8_t tree_page;
            uint8_t depth;
            bool tree_dirty;
        } scan;
        struct {
            uint16_t input[2][INPUT_TRACKS];
            SortKeyCache cache;
            uint32_t page[2];
            uint32_t width;
            uint32_t base;
            uint32_t left;
            uint32_t middle;
            uint32_t right;
            uint32_t end;
            uint32_t output_position;
            bool merging;
        } sort;
    };
    uint16_t output[LIBRARY_VIEW_PAGE_TRACKS];
    uint32_t source_position;
    uint32_t first;
    uint32_t output_first;
    uint16_t output_count;
    uint8_t bank;
} ViewPrivate;

static inline ViewPrivate *library_view_details(LibraryView *view)
{
    return (ViewPrivate *)(void *)view->private.bytes;
}

bool library_view_fail(LibraryView *view, LibraryViewState state);
bool library_view_album(LibraryView *view, const LibraryTrack *track, LibraryAlbum *album);
bool library_view_field_key(LibraryView *view, const LibraryTrack *track, uint32_t field,
                            char *key);
int library_view_compare_keys(LibraryViewSort sort, const char *left, const char *right);
void library_view_fold_text(const char *text, char *key);
bool library_view_text_matches(LibraryView *view, const LibraryTrack *track);
