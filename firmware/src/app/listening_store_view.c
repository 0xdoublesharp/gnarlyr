#include "listening_store.h"

#include "core/deadline.h"
#include "hal/audio.h"
#include "hal/clock.h"
#include "hal/system.h"
#include "playback/mix_identity.h"

enum {
    BATCH = LISTENING_NAME_BATCH,
    MAX_READS = 64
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

static bool record_text(const Library *library, const LibraryTrack *record, ListeningText *text)
{
    LibraryAlbum album;
    LibraryGroup artist;
    bool read = library_read_string(library, record->title, text->title, sizeof text->title);
    if (library_read_album(library, record->album, &album)) {
        read &= library_read_string(library, album.title, text->album, sizeof text->album);
    }
    if (library_read_group(library, LIBRARY_ARTISTS, record->artist, &artist)) {
        read &= library_read_string(library, artist.name, text->artist, sizeof text->artist);
    }
    text->number = record->number;
    text->album_index = record->album;
    return read;
}

bool listening_store_text(void *context, const ListeningTrack *track, ListeningText *text)
{
    const ListeningStore *store = context;
    LibraryTrack record;
    *text = (ListeningText){0};
    return find_track(store->library, track, &record) && record_text(store->library, &record, text);
}

void listening_names_request(ListeningNames *names, unsigned row, const ListeningTrack *track)
{
    names->tracks[row] = track;
    names->unresolved |= 1u << row;
}

static void match_record(ListeningNames *names, const Library *library, const LibraryTrack *record)
{
    MixIdentity identity;
    if (mix_identity_of(library, record, &identity) != STORE_READY) {
        return;
    }
    uint32_t key = mix_identity_hash(&identity);
    for (unsigned row = 0; row < LISTENING_NAME_LIMIT; ++row) {
        uint32_t bit = 1u << row;
        if ((names->unresolved & bit) != 0 && names->tracks[row]->key == key) {
            names->matches[row] = *record;
            names->unresolved &= ~bit;
        }
    }
}

static void probe(ListeningNames *names, const Library *library)
{
    unsigned row = names->probe++;
    LibraryTrack record;
    if ((names->unresolved & (1u << row)) != 0 &&
        library_read_track(library, names->tracks[row]->index, &record)) {
        match_record(names, library, &record);
    }
}

static void begin_batch(ListeningNames *names, uint32_t count)
{
    uint32_t batches = (count + BATCH - 1) / BATCH;
    if (names->batch == 0) {
        unsigned row = 0;
        while ((names->unresolved & (1u << row)) == 0) {
            row++;
        }
        names->base = names->tracks[row]->index / BATCH;
    }
    uint32_t step = names->batch++;
    uint32_t distance = step % 2 == 0 ? step : batches - step;
    names->base = (names->base + distance) % batches;
    names->loaded = 0;
    names->checked = 0;
    names->readable = 0;
}

static bool scan_step(ListeningNames *names, const Library *library, uint32_t count)
{
    if (names->loaded == names->checked) {
        if (names->batch * BATCH >= count) {
            return true;
        }
        begin_batch(names, count);
        hal_system_keep_alive();
        hal_audio_service();
    }
    uint32_t next = names->base * BATCH + names->loaded;
    if (names->loaded < BATCH && next < count) {
        unsigned at = names->loaded++;
        if (library_read_track(library, next, &names->records[at])) {
            names->readable |= 1u << at;
        }
    } else {
        unsigned at = names->checked++;
        if ((names->readable & (1u << at)) != 0) {
            match_record(names, library, &names->records[at]);
        }
    }
    return false;
}

bool listening_names_step(ListeningNames *names, const Library *library, uint32_t started_ms)
{
    uint32_t count = library_count(library, LIBRARY_TRACKS);
    for (int step = 0; step < MAX_READS && names->unresolved != 0; ++step) {
        if (deadline_elapsed(hal_clock_milliseconds(), started_ms, LISTENING_NAME_BUDGET_MS)) {
            break;
        }
        if (names->probe < LISTENING_NAME_LIMIT) {
            probe(names, library);
        } else if (scan_step(names, library, count)) {
            return true;
        }
    }
    return names->unresolved == 0;
}

bool listening_names_text(const ListeningNames *names, unsigned row, const Library *library,
                          ListeningText *text)
{
    *text = (ListeningText){0};
    return (names->unresolved & (1u << row)) == 0 && names->tracks[row] != NULL &&
           record_text(library, &names->matches[row], text);
}
