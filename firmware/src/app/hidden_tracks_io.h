#pragma once

#include "library_store.h"

enum {
    HIDDEN_UNDO_MAGIC = 0x554E444F
};

typedef struct HiddenUndo {
    uint32_t magic;
    uint16_t first;
    uint16_t last;
} HiddenUndo;

typedef struct HiddenPage {
    HiddenTracksHead head;
    HiddenUndo undo;
} HiddenPage;

_Static_assert(sizeof(HiddenPage) + HIDDEN_TRACKS_RECORD_BYTES <= HIDDEN_TRACKS_HEAD_BYTES,
               "one undo record fits the header sector");

static inline uint32_t hidden_offset(uint16_t record)
{
    return HIDDEN_TRACKS_HEAD_BYTES + (uint32_t)record * HIDDEN_TRACKS_RECORD_BYTES;
}

static inline bool hidden_move(HalFile file, uint32_t from, uint16_t to)
{
    uint8_t bytes[HIDDEN_TRACKS_RECORD_BYTES];
    return hal_file_read(file, from, bytes, sizeof bytes) &&
           hal_file_write_open(file, hidden_offset(to), bytes, sizeof bytes);
}

static inline bool hidden_progress(HalFile file, const HiddenUndo *undo)
{
    return hal_file_write_open(file, sizeof(HiddenTracksHead), undo, sizeof *undo);
}

static inline bool hidden_restore(HalFile file, HiddenUndo undo, uint16_t records)
{
    if (undo.first > undo.last || undo.last >= records) {
        return false;
    }
    while (undo.last > undo.first) {
        if (!hidden_move(file, hidden_offset((uint16_t)(undo.last - 1)), undo.last)) {
            return false;
        }
        undo.last--;
        if (!hidden_progress(file, &undo)) {
            return false;
        }
    }
    return hidden_move(file, sizeof(HiddenPage), undo.first) &&
           hidden_progress(file, &(HiddenUndo){0});
}

static inline bool hidden_header(HalFile file, HiddenTracksHead *head)
{
    HiddenPage page;
    if (!hal_file_read(file, 0, &page, sizeof page) ||
        (page.head.magic != HIDDEN_TRACKS_MAGIC &&
         (page.head.magic != 0 || page.head.records != 0)) ||
        page.head.records > HIDDEN_TRACKS_RECORDS ||
        page.head.set.count > LIBRARY_HIDDEN_CAPACITY) {
        return false;
    }
    *head = page.head;
    return page.undo.magic != HIDDEN_UNDO_MAGIC || hidden_restore(file, page.undo, head->records);
}
