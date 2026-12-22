#include "cover_cache.h"

#include "app/debug_loop.h"

static int slot_of(int position)
{
    return position % COVER_CACHE_SLOTS;
}

static CoverState state_of(CoverState state, Image *image, Image loaded)
{
    if (state != COVER_MISSING) {
        *image = loaded;
    }
    return state;
}

CoverState cover_cache_half(const CoverCache *cache, int position, uint16_t album, Image *image)
{
    const CoverSlot *slot = &cache->halves[slot_of(position)];
    if (slot->position != position || slot->album != album) {
        return COVER_EMPTY;
    }
    Image loaded = {.pixels = slot->pixels, .width = COVER_HALF_SIZE, .height = COVER_HALF_SIZE};
    return state_of(slot->state, image, loaded);
}

bool cover_cache_load_half(CoverCache *cache, int position, uint16_t album)
{
    Image ignored;
    if (cover_cache_half(cache, position, album, &ignored) != COVER_EMPTY) {
        return false;
    }
    CoverSlot *slot = &cache->halves[slot_of(position)];
    slot->position = position;
    slot->album = album;
    slot->state = cover_cache_read(cache, album, COVER_HALF, slot->pixels);
    debug_loop_event(DEBUG_EVENT_COVER,
                     album | (slot->state == COVER_LOADED ? DEBUG_COVER_FOUND : 0u));
    return true;
}

bool cover_cache_any(const CoverCache *cache, int position, Image *image)
{
    for (int step = 0; step < COVER_CACHE_SLOTS; step++) {
        const CoverSlot *slot = &cache->halves[slot_of(position + step)];
        if (slot->state == COVER_LOADED || slot->state == COVER_PLACEHOLDER) {
            *image = (Image){
                .pixels = slot->pixels, .width = COVER_HALF_SIZE, .height = COVER_HALF_SIZE};
            return true;
        }
    }
    return false;
}

void cover_cache_keep(CoverCache *cache, int position, uint16_t album)
{
    CoverSlot *slot = &cache->halves[slot_of(position)];
    if (slot->album != album) {
        slot->position = -1;
    }
}

static bool finish_full(CoverCache *cache, CoverState state)
{
    cache->full_rows = 0;
    cache->full_state = state;
    debug_loop_event(DEBUG_EVENT_COVER, cache->full_album | DEBUG_COVER_FULL |
                                            (state == COVER_LOADED ? DEBUG_COVER_FOUND : 0u));
    return true;
}

bool cover_cache_step_full(CoverCache *cache, uint16_t album)
{
    if (cache->dark || (cache->full_state != COVER_EMPTY && cache->full_album == album)) {
        return false;
    }
    if (cache->full_rows == 0 || cache->full_album != album) {
        cache->full_rows = 0;
        cache->full_state = COVER_EMPTY;
        cache->full_album = album;
        cache->full_record = cover_cache_record(cache, album);
    }
    uint32_t rows = cache->full_record ? covers_read_full_part(&cache->covers, cache->full_record,
                                                               cache->full_rows, cache->full)
                                       : 0;
    if (rows == 0 || rows == COVER_FULL_SIZE) {
        return finish_full(cache, rows == 0 ? COVER_MISSING : COVER_LOADED);
    }
    cache->full_rows = (uint8_t)rows;
    return true;
}
