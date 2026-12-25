#pragma once

#include "listening_store.h"

enum {
    LISTENING_SEARCH_SLOTS = 688,
    LISTENING_SEARCH_BATCH = 16,
    LISTENING_SEARCH_WINDOW = 512
};

typedef struct ListeningMatch {
    uint32_t key;
    uint16_t index;
    bool used;
    bool queued;
} ListeningMatch;

typedef struct ListeningSearch {
    const ListeningStore *store;
    ListeningMatch slots[LISTENING_SEARCH_SLOTS];
    LibraryTrack records[LISTENING_SEARCH_BATCH];
    uint16_t pending;
    uint16_t home;
    uint16_t step;
    bool keys;
} ListeningSearch;

void listening_search_begin(ListeningSearch *search, const ListeningStore *store);
void listening_search_add(ListeningSearch *search, const ListeningTrack *track);
void listening_search_add_album(ListeningSearch *search, const ListeningTrack *track);
bool listening_search_step(ListeningSearch *search);
bool listening_search_text(void *context, const ListeningTrack *track, ListeningText *text);
bool listening_search_shown(ListeningSearch *search, const ListeningTrack *track,
                            ListeningText *text);
