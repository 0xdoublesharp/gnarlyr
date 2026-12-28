#include "cover_sharpen.h"

#include <stddef.h>

#include "screens/playing_work.h"

enum {
    BLOCK = IMAGE_BLOCK_SIDE,
    SAMPLES = 32,
    CHANNELS = COLOR_SPREAD_MASK
};

#define SPREAD(color) (((uint32_t)(color) | (uint32_t)(color) << COLOR_SPREAD_SHIFT) & CHANNELS)

static unsigned min_of(unsigned first, unsigned second)
{
    return first < second ? first : second;
}

static Color average(const Color *top, const Color *bottom)
{
    uint32_t sum =
        (SPREAD(top[0]) + SPREAD(top[1]) + SPREAD(bottom[0]) + SPREAD(bottom[1])) >> 2 & CHANNELS;
    return (Color)(sum | sum >> COLOR_SPREAD_SHIFT);
}

static void widen_row(const Color *halves, unsigned row, Color *pixels, unsigned side)
{
    halves += row / 2 * COVER_HALF_SIZE;
    for (unsigned x = 0; x < side; x++) {
        pixels[x] = halves[x / 2];
    }
}

static Color *borrow_rows(const CoverCache *cache)
{
    StoredRows *work = playing_work_stored(cache, NULL);
    work->first = COVER_MAX_SIZE;
    return work->pixels;
}

static bool read_smaller(const CoverCache *cache, uint32_t record, unsigned top, Color *pixels)
{
    Color *read = borrow_rows(cache);
    unsigned side = cache->covers.full_size;
    unsigned width = cover_slot_side(cache);
    unsigned count = min_of(BLOCK, width - top);
    unsigned col_step = side / width;
    unsigned col_rem = side % width;
    unsigned first = 0;
    unsigned end = 0;
    for (unsigned y = 0; y < count; y++) {
        unsigned row = (top + y) * side / width;
        if (row + 2 > end) {
            first = row;
            end = min_of(row + PLAYING_STORED_PIXELS / side, side);
            if (!covers_read_rows(&cache->covers, record, first, end - first, read)) {
                return false;
            }
        }
        const Color *pair = read + (row - first) * side;
        unsigned col = 0;
        unsigned rem = 0;
        for (unsigned x = 0; x < width; x++) {
            *pixels++ = average(pair + col, pair + col + side);
            col += col_step;
            rem += col_rem;
            if (rem >= width) {
                rem -= width;
                col++;
            }
        }
    }
    return true;
}

static int slot_index(const CoverCache *cache, const CoverSlot *slot)
{
    ptrdiff_t index = slot - cache->halves;
    return index >= 0 && index < COVER_CACHE_SLOTS ? (int)index : -1;
}

static uint32_t slot_record(CoverCache *cache, const CoverSlot *slot)
{
    int index = slot_index(cache, slot);
    if (index < 0) {
        return cover_cache_record(cache, slot->album);
    }
    if (!cache->available) {
        return 0;
    }
    if (cache->half_generations[index] != cache->generation || cache->half_records[index] == 0) {
        cache->half_records[index] = cover_cache_record(cache, slot->album);
        cache->half_generations[index] = cache->generation;
    }
    return cache->half_records[index];
}

static uint32_t cached_record(const CoverCache *cache, uint16_t album)
{
    if (!cache->available) {
        return 0;
    }
    for (int index = 0; index < COVER_CACHE_SLOTS; index++) {
        const CoverSlot *slot = &cache->halves[index];
        if (slot->position >= 0 && slot->state == COVER_LOADED && slot->album == album &&
            cache->half_generations[index] == cache->generation &&
            cache->half_records[index] != 0) {
            return cache->half_records[index];
        }
    }
    return cover_cache_record(cache, album);
}

bool cover_sharpen_slot(CoverCache *cache, CoverSlot *slot)
{
    if (slot->state != COVER_LOADED || slot->packed == COVER_SLOT_BLOCKS ||
        cache->covers.full_size <= COVER_FULL_SIZE) {
        return false;
    }
    uint32_t record = slot_record(cache, slot);
    Color pixels[BLOCK * COVER_FULL_SIZE];
    unsigned top = slot->packed * (unsigned)BLOCK;
    unsigned width = cover_slot_side(cache);
    unsigned count = min_of(BLOCK, width - top);
    if (record == 0 || !read_smaller(cache, record, top, pixels)) {
        int index = slot_index(cache, slot);
        if (index >= 0) {
            cache->half_records[index] = 0;
        }
        slot->state = COVER_PLACEHOLDER;
        return true;
    }
    image_blocks_pack(&(Image){pixels, (int)width, (int)count},
                      slot->blocks + slot->packed * COVER_SLOT_BLOCKS);
    slot->packed++;
    return true;
}

bool cover_sharpen_target(CoverCache *cache, uint16_t album)
{
    if (cache->full_album == album) {
        return false;
    }
    cache->full_album = album;
    cache->full_state = COVER_EMPTY;
    cache->full_record = cached_record(cache, album);
    if (cache->full_record == 0 || cache->covers.full_size <= COVER_FULL_SIZE) {
        cover_cache_load_full(cache, album);
    }
    return true;
}

static bool fill_rows(StoredRows *stored, unsigned first, unsigned count)
{
    unsigned side = stored->side;
    Color *pixels = stored->pixels;
    if (stored->blocks == NULL) {
        return covers_read_rows(&stored->cache->covers, stored->record, first, count, pixels);
    }
    for (unsigned y = first; y < first + count; y++) {
        unsigned row = y / BLOCK;
        if (row < stored->packed) {
            const ImageBlock *blocks = stored->blocks + row * ((side + BLOCK - 1) / BLOCK);
            image_blocks_row(blocks, y % BLOCK, pixels, (int)side);
        } else {
            widen_row((const Color *)stored->blocks, y, pixels, side);
        }
        pixels += side;
    }
    return true;
}

const Color *cover_sharp_rows(void *context, int row)
{
    StoredRows *stored = context;
    unsigned side = stored->side;
    unsigned first = (unsigned)row;
    unsigned end = min_of(first + 2, side);
    if (first < stored->first || end > stored->end) {
        end = min_of(first + PLAYING_STORED_PIXELS / side, stored->last);
        stored->first = COVER_MAX_SIZE;
        if (!fill_rows(stored, first, end - first)) {
            return NULL;
        }
        stored->first = (uint8_t)first;
        stored->end = (uint8_t)end;
    }
    return stored->pixels + (first - stored->first) * side;
}

static Color sample_at(const CoverSlot *slot, unsigned x, unsigned y)
{
    unsigned row = y / 2;
    if (row >= slot->packed) {
        return slot->pixels[y * COVER_HALF_SIZE + x];
    }
    Color pixels[2][BLOCK];
    const ImageBlock *block = slot->blocks + row * COVER_SLOT_BLOCKS + x / 2;
    unsigned inner = 2 * (y % 2);
    image_blocks_row(block, (int)inner, pixels[0], BLOCK);
    image_blocks_row(block, (int)inner + 1, pixels[1], BLOCK);
    return average(pixels[0] + 2 * (x % 2), pixels[1] + 2 * (x % 2));
}

Image cover_slot_sample(const CoverCache *cache, const CoverSlot *slot)
{
    Color *pixels = borrow_rows(cache);
    for (unsigned index = 0; index < SAMPLES * SAMPLES; index++) {
        pixels[index] = sample_at(slot, COVER_HALF_SIZE * (index % SAMPLES) / SAMPLES,
                                  COVER_HALF_SIZE * (index / SAMPLES) / SAMPLES);
    }
    return (Image){pixels, SAMPLES, SAMPLES};
}
