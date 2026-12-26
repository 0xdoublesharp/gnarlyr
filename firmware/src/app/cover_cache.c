#include "cover_cache.h"

#include "app/debug_loop.h"
#include "hal/audio.h"
#include "player.h"
#include "store_file.h"

const char COVER_CACHE_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/covers.bin";

static void clear_slots(CoverCache *cache)
{
    for (int slot = 0; slot < COVER_CACHE_SLOTS; slot++) {
        cache->halves[slot].state = COVER_EMPTY;
        cache->halves[slot].position = -1;
        cache->half_records[slot] = 0;
    }
    cache->generation++;
    cache->flow_position = -1;
    cache->last_record = 0;
    cache->full_album = LIBRARY_NONE;
    cache->full_record = 0;
    cache->full_state = COVER_EMPTY;
}

static bool read_serviced(void *context, uint32_t offset, void *bytes, uint32_t length)
{
    hal_audio_service();
    return store_file_read_open(context, offset, bytes, length);
}

void cover_cache_open(CoverCache *cache, const Library *library)
{
    if (cache->available) {
        hal_file_close(&cache->file);
    }
    cache->library = library;
    cache->available = false;
    clear_slots(cache);
    if (!hal_file_open(&cache->file, COVER_CACHE_PATH)) {
        return;
    }
    ByteSource source = {.read = read_serviced, .context = &cache->file};
    cache->available = covers_open(&cache->covers, source, cache->file.size);
    if (!cache->available) {
        hal_file_close(&cache->file);
    }
}

static CoverState state_of(CoverState state, Image *image, Image loaded)
{
    if (state != COVER_MISSING) {
        *image = loaded;
    }
    return state;
}

CoverState cover_cache_full(const CoverCache *cache, uint16_t album, Image *image)
{
    if (cache->full_state == COVER_EMPTY || cache->full_album != album) {
        return COVER_EMPTY;
    }
    Image loaded = {.pixels = cache->full, .width = COVER_FULL_SIZE, .height = COVER_FULL_SIZE};
    return state_of(cache->full_state, image, loaded);
}

static uint32_t lookup(const CoverCache *cache, uint32_t key)
{
    uint32_t record;
    return cache->available && covers_find(&cache->covers, key, &record) ? record : 0;
}

uint32_t cover_cache_record(const CoverCache *cache, uint16_t album)
{
    uint32_t key;
    return cache->available && library_read_album_key(cache->library, album, &key)
               ? lookup(cache, key)
               : 0;
}

CoverState cover_cache_read(CoverCache *cache, uint16_t album, CoverSize size, Color *pixels)
{
    uint32_t record = cover_cache_record(cache, album);
    bool loaded = record && covers_read(&cache->covers, record, size, pixels);
    cache->last_record = loaded ? record : 0;
    return loaded ? COVER_LOADED : COVER_MISSING;
}

static bool fill(CoverCache *cache, uint32_t record, uint32_t tag)
{
    if (record && cache->full_record == record && cache->full_state == COVER_LOADED) {
        return false;
    }
    bool found = record && covers_read(&cache->covers, record, COVER_FULL, cache->full);
    cache->full_record = found ? record : 0;
    cache->full_state = found ? COVER_LOADED : COVER_MISSING;
    debug_loop_event(DEBUG_EVENT_COVER, tag | DEBUG_COVER_FULL | (found ? DEBUG_COVER_FOUND : 0u));
    return true;
}

bool cover_cache_load_full(CoverCache *cache, uint16_t album)
{
    Image ignored;
    if (cache->dark || cover_cache_full(cache, album, &ignored) != COVER_EMPTY) {
        return false;
    }
    cache->full_album = album;
    return fill(cache, cover_cache_record(cache, album), album);
}

static uint32_t track_record(const CoverCache *cache, uint16_t track)
{
    LibraryTrack row;
    if (!cache->available || !library_read_track(cache->library, track, &row)) {
        return 0;
    }
    char path[PLAYER_PATH_CAPACITY];
    uint32_t record = 0;
    if (library_read_string(cache->library, row.path, path, sizeof path)) {
        record = lookup(cache, covers_track_key(path));
    }
    if (!record) {
        uint32_t album;
        if (!library_read_album_key(cache->library, row.album, &album)) {
            return 0;
        }
        if (row.disc > 1) {
            record = lookup(cache, covers_disc_key(album, row.disc));
        }
        return record ? record : lookup(cache, album);
    }
    return record;
}

bool cover_cache_load_track(CoverCache *cache, uint16_t track)
{
    if (cache->dark || (cache->full_state != COVER_EMPTY && cache->full_album == LIBRARY_NONE &&
                        cache->full_track == track)) {
        return false;
    }
    cache->full_album = LIBRARY_NONE;
    cache->full_track = track;
    return fill(cache, track_record(cache, track), 0);
}
