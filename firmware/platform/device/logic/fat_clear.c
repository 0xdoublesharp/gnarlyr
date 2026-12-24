#include <stddef.h>
#include <string.h>

#include "fat_layout.h"

bool fat_clear_sectors(FatVolume *volume, uint32_t lba, uint32_t count)
{
    fat_lend_window(volume, NULL, 0);
    volume->cache_count = 0;
    volume->fat_sector_valid = false;
    if (count == 0) {
        return true;
    }
    /* Repurpose volume->cache as a zero buffer (up to 4 KiB / 8 sectors per CMD25);
     * cache_count stays 0 so zeroed scratch bytes are never treated as cached disk data. */
    uint32_t limit = count < FAT_CACHE_SECTORS ? count : FAT_CACHE_SECTORS;
    memset(volume->cache, 0, limit * FAT_SECTOR_SIZE);
    while (count > 0) {
        uint32_t batch = count < limit ? count : limit;
        if (!volume->device.write(volume->device.context, lba, batch, volume->cache)) {
            return false;
        }
        lba += batch;
        count -= batch;
    }
    return true;
}
