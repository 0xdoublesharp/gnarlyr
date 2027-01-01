#include "listening_search.h"

#include "hal/audio.h"
#include "hal/system.h"
#include "library/library_names.h"

#include "listening_snapshot.h"

enum {
    BATCH = LISTENING_SEARCH_BATCH
};

_Static_assert(LISTENING_SEARCH_WINDOW + LISTENING_SECTOR_RECORDS < LISTENING_SEARCH_SLOTS,
               "a search window including its final sector must leave room for an empty slot");

ListeningTotals listening_store_totals(const ListeningStore *store)
{
    ListeningTotals totals = store->log.root.counters.totals;
    totals.listened_ms += (store->following || store->deferred) ? store->active.listened_ms : 0;
    totals.listened_ms += store->waiting ? store->pending.listened_ms : 0;
    return totals;
}

void listening_search_begin(ListeningSearch *search, const ListeningStore *store)
{
    *search = (ListeningSearch){.store = store};
}

static ListeningMatch *slot(ListeningSearch *search, uint32_t key)
{
    uint32_t at = key % LISTENING_SEARCH_SLOTS;
    while (search->slots[at].used && search->slots[at].key != key) {
        at = (at + 1) % LISTENING_SEARCH_SLOTS;
    }
    return &search->slots[at];
}

static void copy_snapshot(const ListeningSnapshot *names, uint16_t number, ListeningText *text)
{
    for (size_t i = 0; i + 1 < LISTENING_TEXT_BYTES; i++) {
        text->title[i] = names->title[i];
        text->artist[i] = names->artist[i];
        text->album[i] = names->album[i];
    }
    text->number = number;
    text->album_index = LIBRARY_NONE;
}

static bool read_snapshot(const ListeningStore *store, const ListeningTrack *track,
                          ListeningText *text)
{
    const ListeningRoot *root = &store->log.root;
    uint32_t age = (root->next - track->snapshot) % LISTENING_LOG_CAPACITY;
    if (store->file.path == NULL || track->snapshot == 0 ||
        track->snapshot > LISTENING_LOG_CAPACITY || age >= root->kept) {
        return false;
    }
    PathFile file = {LISTENING_NAMES_PATH, LISTENING_NAMES_BYTES};
    uint32_t offset = (track->snapshot - 1u) * STORE_BLOCK_BYTES;
    ListeningSnapshot names;
    StoreHeader header;
    if (!path_file_read(&file, offset, &names, sizeof names) ||
        store_decode(&SNAPSHOT_KIND, (const uint8_t *)&names, &header) != STORE_READY ||
        header.bytes != SNAPSHOT_BYTES || header.generation != root->next - age - 1 ||
        header.binding != snapshot_binding(track)) {
        return false;
    }
    if (text != NULL) {
        copy_snapshot(&names, header.count, text);
    }
    return true;
}

static void add_track(ListeningSearch *search, const ListeningTrack *track, bool need_album)
{
    ListeningMatch *match = slot(search, track->key);
    if (match->used && (match->queued || match->index != LIBRARY_NONE)) {
        return;
    }
    *match = (ListeningMatch){.key = track->key, .index = track->index, .used = true};
    LibraryTrack record;
    uint32_t key;
    if (!library_read_track(search->store->library, track->index, &record) ||
        !listening_key(search->store->library, &record, &key) || key != track->key) {
        match->index = LIBRARY_NONE;
        if (!need_album && read_snapshot(search->store, track, NULL)) {
            return;
        }
        match->queued = true;
        if (search->pending++ == 0) {
            search->step = 0;
            search->home = track->index / BATCH;
        }
    }
}

void listening_search_add(ListeningSearch *search, const ListeningTrack *track)
{
    add_track(search, track, false);
}

void listening_search_add_album(ListeningSearch *search, const ListeningTrack *track)
{
    add_track(search, track, true);
}

static void match_keys(ListeningSearch *search, uint32_t first, uint32_t count)
{
    for (uint32_t at = 0; at < count && search->pending > 0; at++) {
        uint32_t key;
        if (listening_key(search->store->library, &search->records[at], &key)) {
            ListeningMatch *match = slot(search, key);
            if (match->queued) {
                match->queued = false;
                match->index = (uint16_t)(first + at);
                search->pending--;
            }
        }
    }
}

static void search_batch(ListeningSearch *search, uint32_t first, uint32_t count)
{
    hal_system_keep_alive();
    hal_audio_service();
    if (search->keys) {
        match_keys(search, first, count);
        search->keys = false;
        return;
    }
    for (uint32_t at = 0; at < count; at++) {
        if (!library_read_track(search->store->library, first + at, &search->records[at])) {
            return;
        }
    }
    search->keys = true;
    search->step--;
}

bool listening_search_step(ListeningSearch *search)
{
    if (search->pending != 0) {
        uint32_t count = library_count(search->store->library, LIBRARY_TRACKS);
        uint32_t batches = (count + BATCH - 1) / BATCH;
        uint32_t home = search->home < batches ? search->home : batches - 1;
        while (search->step < 2 * batches) {
            uint32_t step = search->step++;
            uint32_t batch = step % 2 == 0 ? home + step / 2 : home - step / 2 - 1;
            if (batch < batches) {
                uint32_t first = batch * BATCH;
                search_batch(search, first, count - first < BATCH ? count - first : BATCH);
                return search->pending == 0;
            }
        }
        search->pending = 0;
    }
    return true;
}

bool listening_search_text(void *context, const ListeningTrack *track, ListeningText *text)
{
    ListeningSearch *search = context;
    ListeningMatch *match = slot(search, track->key);
    const Library *library = search->store->library;
    LibraryTrack record;
    LibraryAlbum album;
    LibraryGroup artist;
    *text = (ListeningText){0};
    if (!match->used || match->index == LIBRARY_NONE ||
        !library_read_track(library, match->index, &record)) {
        return read_snapshot(search->store, track, text);
    }
    bool read = library_read_string(library, record.title, text->title, sizeof text->title);
    if (library_read_album(library, record.album, &album)) {
        read &= library_read_string(library, album.title, text->album, sizeof text->album);
    }
    if (library_read_group(library, LIBRARY_ARTISTS, record.artist, &artist)) {
        read &= library_read_string(library, artist.name, text->artist, sizeof text->artist);
    }
    text->number = record.number;
    text->album_index = record.album;
    text->part = (record.start_ms | record.end_ms) != 0;
    return read;
}

bool listening_search_shown(ListeningSearch *search, const ListeningTrack *track,
                            ListeningText *text)
{
    bool found = listening_search_text(search, track, text);
    library_names_translate(text->artist, sizeof text->artist, LIBRARY_NAME_UNKNOWN);
    library_names_translate(text->album, sizeof text->album, LIBRARY_NAME_UNKNOWN);
    if (text->part) {
        library_names_translate(text->title, sizeof text->title, LIBRARY_NAME_NUMBERED);
    }
    return found;
}
