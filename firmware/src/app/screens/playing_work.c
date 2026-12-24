#include "playing_work.h"

PlayingModuleWork playing_module_work;

StoredRows *playing_work_stored(const CoverCache *cache, const ImageBlock *blocks)
{
    StoredRows *stored = &playing_module_work.as.stored;
    if (playing_module_work.owner != PLAYING_WORK_STORED || stored->blocks != blocks ||
        stored->record != cache->full_record) {
        playing_module_work.owner = PLAYING_WORK_STORED;
        stored->cache = cache;
        stored->blocks = blocks;
        stored->record = cache->full_record;
        stored->first = COVER_LARGE_SIZE;
    }
    return stored;
}

PlayingStyleWork *playing_work_styles(void)
{
    PlayingStyleWork *styles = &playing_module_work.as.styles;
    if (playing_module_work.owner != PLAYING_WORK_STYLES) {
        playing_module_work.owner = PLAYING_WORK_STYLES;
        styles->meter = (MeterState){.frame = UINT32_MAX};
    }
    return styles;
}

UpNextRows *playing_work_up_next(void)
{
    UpNextRows *rows = &playing_module_work.as.up_next;
    if (playing_module_work.owner != PLAYING_WORK_UP_NEXT) {
        playing_module_work.owner = PLAYING_WORK_UP_NEXT;
        rows->owner = NULL;
        rows->count = 0;
    }
    return rows;
}

BrowseArtists *playing_work_browse(void)
{
    BrowseArtists *rows = &playing_module_work.as.browse;
    if (playing_module_work.owner != PLAYING_WORK_BROWSE) {
        playing_module_work.owner = PLAYING_WORK_BROWSE;
        rows->owner = NULL;
        rows->count = 0;
    }
    return rows;
}
