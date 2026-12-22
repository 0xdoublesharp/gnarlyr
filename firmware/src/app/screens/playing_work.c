#include "playing_work.h"

PlayingModuleWork playing_module_work;

bool playing_work_claim_shuffle(void)
{
    bool fresh = playing_module_work.owner != PLAYING_WORK_SHUFFLE;
    playing_module_work.owner = PLAYING_WORK_SHUFFLE;
    return fresh;
}

StoredRows *playing_work_stored(const CoverCache *cache)
{
    StoredRows *stored = &playing_module_work.as.stored;
    if (playing_module_work.owner != PLAYING_WORK_STORED || stored->record != cache->full_record) {
        playing_module_work.owner = PLAYING_WORK_STORED;
        stored->cache = cache;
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
