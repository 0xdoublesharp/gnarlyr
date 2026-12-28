#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "cover_cache.h"

// Each packed pixel averages two adjacent rows and columns. Both layouts
// fit the same 28 by 28 array of four-pixel blocks.
static inline unsigned cover_slot_side(const CoverCache *cache)
{
    return cache->covers.full_size == COVER_MAX_SIZE ? COVER_FULL_SIZE : COVER_LARGE_SIZE / 2;
}

static inline bool cover_target_stored(const CoverCache *cache, uint16_t album)
{
    return cache->full_state == COVER_EMPTY && cache->full_record != 0 &&
           cache->full_album == album;
}

bool cover_sharpen_slot(CoverCache *cache, CoverSlot *slot);
bool cover_sharpen_target(CoverCache *cache, uint16_t album);
const Color *cover_sharp_rows(void *context, int row);
Image cover_slot_sample(const CoverCache *cache, const CoverSlot *slot);
