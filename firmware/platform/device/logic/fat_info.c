#include <stddef.h>

#include "core/bytes.h"
#include "fat_layout.h"

enum {
    FIRST_CLUSTER = 2,
    INFO_STRUCT_OFFSET = 484,
    INFO_FREE_OFFSET = 488,
    INFO_NEXT_OFFSET = 492
};

#define INFO_UNKNOWN 0xFFFFFFFFu
#define INFO_LEAD_SIGNATURE 0x41615252u
#define INFO_STRUCT_SIGNATURE 0x61417272u

static bool info_valid(const uint8_t *sector)
{
    return fat_le32(sector) == INFO_LEAD_SIGNATURE &&
           fat_le32(sector + INFO_STRUCT_OFFSET) == INFO_STRUCT_SIGNATURE;
}

uint32_t fat_info_next_free(FatVolume *volume)
{
    if (volume->info_sector == 0 || !fat_read_sector(volume, volume->info_sector) ||
        !info_valid(fat_cached_sector(volume))) {
        return FIRST_CLUSTER;
    }
    uint32_t next = fat_le32(fat_cached_sector(volume) + INFO_NEXT_OFFSET);
    return next >= FIRST_CLUSTER && next < volume->cluster_count + FIRST_CLUSTER ? next
                                                                                 : FIRST_CLUSTER;
}

static uint32_t adjusted_free_count(uint32_t free_count, uint32_t count, bool released)
{
    if (free_count == INFO_UNKNOWN) {
        return free_count;
    }
    if (released) {
        return free_count + count;
    }
    return free_count >= count ? free_count - count : 0;
}

bool fat_info_record(FatVolume *volume, uint32_t next_free, uint32_t count, bool released)
{
    if (volume->info_sector == 0) {
        return true;
    }
    uint8_t *sector = fat_sector_for_update(volume, volume->info_sector);
    if (sector == NULL) {
        return false;
    }
    if (!info_valid(sector)) {
        return true;
    }
    uint32_t free_count = fat_le32(sector + INFO_FREE_OFFSET);
    bytes_put_le32(sector + INFO_FREE_OFFSET, adjusted_free_count(free_count, count, released));
    bytes_put_le32(sector + INFO_NEXT_OFFSET, next_free);
    return fat_commit_sector(volume, volume->info_sector);
}
