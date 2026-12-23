#include <stddef.h>

#include "hal/storage.h"
#include "listening_snapshot.h"
#include "listening_store.h"

enum {
    RETRY_MS = 1000
};

bool listening_store_note_boot(ListeningStore *store)
{
    ListeningBoot *boot = &store->boot;
    uint32_t boots = store->log.root.counters.boots;
    if (boot->pending && (!boot->uncertain || boots != boot->expected)) {
        boot->expected = boots + 1;
        StoreResult result = listening_log_note(&store->log, LISTENING_BOOT);
        boot->uncertain = result == STORE_UNCERTAIN;
        boot->pending = result != STORE_DONE && result != STORE_IDLE;
    } else {
        boot->pending = false;
    }
    return !boot->pending;
}

static bool reload_pending(ListeningStore *store)
{
    ListeningTotals session = store->log.session;
    ListeningLogConfig config = {store->log.file, store->log.enabled};
    StoreLoad load = listening_log_open(&store->log, config);
    store->log.session = session;
    if (store_blocking(load)) {
        return false;
    }
    if (store->log.root.next == store->pending_sequence + 1) {
        listening_totals_add(&store->log.session, &store->pending);
        store->waiting = false;
    }
    return store->log.root.next == store->pending_sequence || !store->waiting;
}

static bool snapshot_name(const Library *library, uint32_t offset, char *name)
{
    if (!library_read_string(library, offset, name, LISTENING_TEXT_BYTES)) {
        return false;
    }
    for (size_t i = 1; i < LISTENING_TEXT_BYTES; i++) {
        if (name[i - 1] == '\0') {
            name[i] = '\0';
        }
    }
    return true;
}

static bool capture_names(const ListeningStore *store, ListeningSnapshot *names, uint16_t *number)
{
    const Library *library = store->library;
    const ListeningTrack *track = &store->pending.track;
    LibraryTrack record;
    LibraryAlbum album;
    LibraryGroup artist;
    uint32_t key;
    if (!library_read_track(library, track->index, &record) ||
        !listening_key(library, &record, &key) || key != track->key ||
        !library_read_album(library, record.album, &album) ||
        !library_read_group(library, LIBRARY_ARTISTS, record.artist, &artist) ||
        !snapshot_name(library, record.title, names->title) ||
        !snapshot_name(library, artist.name, names->artist) ||
        !snapshot_name(library, album.title, names->album)) {
        return false;
    }
    *number = record.number;
    return true;
}

static void save_snapshot(const ListeningStore *store)
{
    ListeningSnapshot names = {0};
    StoreHeader header = {.generation = store->pending_sequence,
                          .bytes = SNAPSHOT_BYTES,
                          .binding = snapshot_binding(&store->pending.track)};
    if (!capture_names(store, &names, &header.count)) {
        return;
    }
    store_encode(&SNAPSHOT_KIND, &header, (uint8_t *)&names);
    uint32_t slot = store->pending_sequence % LISTENING_LOG_CAPACITY;
    (void)hal_file_write_at(LISTENING_NAMES_PATH, slot * STORE_BLOCK_BYTES, &names, sizeof names);
}

void listening_store_save(ListeningStore *store, uint32_t now_ms)
{
    store->retry_ms = now_ms + RETRY_MS;
    if ((!store->log.needs_reload || reload_pending(store)) && store->waiting &&
        listening_store_note_boot(store)) {
        StoreResult result = listening_log_append(&store->log, &store->pending);
        store->waiting = result != STORE_DONE && result != STORE_IDLE;
    }
    if (!store->waiting && store->file.path != NULL &&
        store->log.root.next == store->pending_sequence + 1) {
        save_snapshot(store);
    }
    store->failed = store->waiting;
}
