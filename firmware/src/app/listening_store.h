#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "path_file.h"
#include "playback/listening_export.h"
#include "playback/listening_recap.h"
#include "playback/listening_track.h"
#include "player.h"

enum {
    LISTENING_EXPORT_FILE_BYTES = 2 * 1024 * 1024,
    LISTENING_NAME_LIMIT = LISTENING_RECAP_GROUPS * LISTENING_RECAP_TOP,
    LISTENING_NAME_BATCH = 16,
    LISTENING_NAME_BUDGET_MS = 12
};

typedef struct ListeningNames {
    const ListeningTrack *tracks[LISTENING_NAME_LIMIT];
    LibraryTrack matches[LISTENING_NAME_LIMIT];
    LibraryTrack records[LISTENING_NAME_BATCH];
    uint32_t batch;
    uint32_t base;
    uint32_t unresolved;
    uint32_t readable;
    uint8_t probe;
    uint8_t loaded;
    uint8_t checked;
} ListeningNames;

typedef struct ListeningObservation {
    PlayerStatus status;
    uint32_t token;
    ListeningOutput output;
} ListeningObservation;

typedef struct ListeningBoot {
    uint32_t expected;
    bool pending;
    bool uncertain;
} ListeningBoot;

typedef struct ListeningStore {
    ListeningLog log;
    PathFile file;
    const Library *library;
    ListeningPlay active;
    ListeningPlay pending;
    ListeningObservation previous;
    uint32_t pending_sequence;
    uint32_t last_ms;
    uint32_t retry_ms;
    ListeningBoot boot;
    bool observed;
    bool following;
    bool waiting;
    bool failed;
    bool deferred;
} ListeningStore;

StoreFile listening_store_file(PathFile *file, const char *path, uint32_t bytes);
void listening_store_attach(ListeningStore *store, const Library *library, StoreFile file);
void listening_store_load(ListeningStore *store, const Library *library);
void listening_store_detach(ListeningStore *store);
void listening_store_follow(ListeningStore *store, ListeningObservation observation,
                            uint32_t now_ms);
void listening_store_flush(ListeningStore *store, ListeningObservation observation,
                           uint32_t now_ms);
StoreResult listening_store_clear(ListeningStore *store);
ListeningTotals listening_store_totals(const ListeningStore *store);
bool listening_store_text(void *context, const ListeningTrack *track, ListeningText *text);
void listening_names_request(ListeningNames *names, unsigned row, const ListeningTrack *track);
bool listening_names_step(ListeningNames *names, const Library *library, uint32_t started_ms);
bool listening_names_text(const ListeningNames *names, unsigned row, const Library *library,
                          ListeningText *text);
