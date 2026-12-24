#include <stddef.h>
#include <string.h>

#include "fat_layout.h"

bool fat_clear_sectors(FatVolume *volume, uint32_t lba, uint32_t count)
{
    fat_lend_window(volume, NULL, 0);
    volume->fat_sector_valid = false;
    /* Repurpose volume->cache as a zero buffer (up to 4 KiB / 8 sectors per CMD25);
     * begin_scratch clears cache_count so zeroed scratch bytes are never treated as cached disk
     * data, and guards against re-entrant cache use on host builds. */
    fat_cache_begin_scratch(volume);
    if (count == 0) {
        fat_cache_end_scratch(volume);
        return true;
    }
    uint32_t limit = count < FAT_CACHE_SECTORS ? count : FAT_CACHE_SECTORS;
    memset(volume->cache, 0, limit * FAT_SECTOR_SIZE);
    bool ok = true;
    while (count > 0) {
        uint32_t batch = count < limit ? count : limit;
        if (!volume->device.write(volume->device.context, lba, batch, volume->cache)) {
            ok = false;
            break;
        }
        lba += batch;
        count -= batch;
    }
    fat_cache_end_scratch(volume);
    return ok;
}
