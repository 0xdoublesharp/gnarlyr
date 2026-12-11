#include "listening_store.h"

#include "hal/audio.h"
#include "hal/system.h"
#include "playback/mix_identity.h"

enum {
    BATCH = 16
};

typedef struct KeySearch {
    const Library *library;
    uint32_t key;
    uint32_t count;
} KeySearch;

ListeningTotals listening_store_totals(const ListeningStore *store)
{
    ListeningTotals totals = store->log.root.counters.totals;
    totals.listened_ms += (store->following || store->deferred) ? store->active.listened_ms : 0;
    totals.listened_ms += store->waiting ? store->pending.listened_ms : 0;
    return totals;
}

static bool holds_key(const Library *library, const LibraryTrack *record, uint32_t key)
{
    MixIdentity identity;
    return mix_identity_of(library, record, &identity) == STORE_READY &&
           mix_identity_hash(&identity) == key;
}

static bool search_batch(const KeySearch *search, uint32_t batch, uint32_t *index)
{
    LibraryTrack records[BATCH];
    uint32_t first = batch * BATCH;
    uint32_t count = search->count - first < BATCH ? search->count - first : BATCH;
    for (uint32_t at = 0; at < count; at++) {
        if (!library_read_track(search->library, first + at, &records[at])) {
            return false;
        }
    }
    for (uint32_t at = 0; at < count; at++) {
        if (holds_key(search->library, &records[at], search->key)) {
            *index = first + at;
            return true;
        }
    }
    return false;
}

static bool search_outward(const KeySearch *search, uint32_t start, uint32_t *index)
{
    uint32_t batches = (search->count + BATCH - 1) / BATCH;
    uint32_t home = start / BATCH;
    for (uint32_t away = 0; away < batches; away++) {
        hal_system_keep_alive();
        hal_audio_service();
        if ((home + away < batches && search_batch(search, home + away, index)) ||
            (away != 0 && away <= home && search_batch(search, home - away, index))) {
            return true;
        }
    }
    return false;
}

static bool search_library(const Library *library, const ListeningTrack *track, uint32_t *index)
{
    static int32_t shift;
    KeySearch search = {library, track->key, library_count(library, LIBRARY_TRACKS)};
    int32_t last = (int32_t)search.count - 1;
    int32_t start = track->index + shift;
    start = start < last ? start : last;
    if (!search_outward(&search, start > 0 ? (uint32_t)start : 0, index)) {
        return false;
    }
    shift = (int32_t)*index - track->index;
    return true;
}

static bool find_track(const Library *library, const ListeningTrack *track, LibraryTrack *record)
{
    uint32_t index = 0;
    return (library_read_track(library, track->index, record) &&
            holds_key(library, record, track->key)) ||
           (search_library(library, track, &index) && library_read_track(library, index, record));
}

bool listening_store_text(void *context, const ListeningTrack *track, ListeningText *text)
{
    const ListeningStore *store = context;
    LibraryTrack record;
    LibraryAlbum album;
    LibraryGroup artist;
    *text = (ListeningText){0};
    if (!find_track(store->library, track, &record)) {
        return false;
    }
    bool read = library_read_string(store->library, record.title, text->title, sizeof text->title);
    if (library_read_album(store->library, record.album, &album)) {
        read &= library_read_string(store->library, album.title, text->album, sizeof text->album);
    }
    if (library_read_group(store->library, LIBRARY_ARTISTS, record.artist, &artist)) {
        read &= library_read_string(store->library, artist.name, text->artist, sizeof text->artist);
    }
    text->number = record.number;
    text->album_index = record.album;
    return read;
}
