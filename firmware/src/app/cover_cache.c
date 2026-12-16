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
    }
    cache->flow_position = -1;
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

CoverState cover_cache_read(const CoverCache *cache, uint16_t album, CoverSize size, Color *pixels)
{
    uint32_t record = 0;
    uint32_t key = library_album_key(cache->library, album);
    bool found = cache->available && covers_find(&cache->covers, key, &record) &&
                 covers_read(&cache->covers, record, size, pixels);
    return found ? COVER_LOADED : COVER_MISSING;
}

static bool fill(CoverCache *cache, bool known, uint32_t key, uint32_t tag)
{
    uint32_t record = 0;
    bool found = known && cache->available && covers_find(&cache->covers, key, &record) &&
                 covers_read(&cache->covers, record, COVER_FULL, cache->full);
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
    return fill(cache, true, library_album_key(cache->library, album), album);
}

bool cover_cache_load_track(CoverCache *cache, uint16_t track)
{
    if (cache->dark || (cache->full_state != COVER_EMPTY && cache->full_album == LIBRARY_NONE &&
                        cache->full_track == track)) {
        return false;
    }
    char path[PLAYER_PATH_CAPACITY];
    LibraryTrack row;
    cache->full_album = LIBRARY_NONE;
    cache->full_track = track;
    bool known = library_read_track(cache->library, track, &row) &&
                 library_read_string(cache->library, row.path, path, sizeof path);
    return fill(cache, known, known ? covers_track_key(path) : 0, 0);
}
