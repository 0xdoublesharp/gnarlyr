#include "fat_create.h"

#include "fat_layout.h"

enum {
    FIRST_CLUSTER = 2,
    ENTRY_END = 0x00,
    ENTRY_BITMAP = 0x81,
    MAXIMUM_DIRECTORY_ENTRIES = 0x100000,
    BITS_PER_BYTE = 8,
    BITS_PER_SECTOR = FAT_SECTOR_SIZE * BITS_PER_BYTE
};

bool exfat_find_bitmap(FatVolume *volume, FatFile *bitmap)
{
    FatFile root = fat_root_directory(volume);
    for (uint32_t index = 0; index < MAXIMUM_DIRECTORY_ENTRIES; index++) {
        const uint8_t *entry = fat_read_entry(volume, &root, index);
        if (entry == NULL || entry[0] == ENTRY_END) {
            return false;
        }
        if (entry[0] == ENTRY_BITMAP && (entry[1] & 1) == 0) {
            *bitmap =
                (FatFile){.first_cluster = fat_le32(entry + 20), .size = fat_le32(entry + 24)};
            return bitmap->size >= (volume->cluster_count + BITS_PER_BYTE - 1) / BITS_PER_BYTE;
        }
    }
    return false;
}

static void set_bits(uint8_t *sector, uint32_t within, bool allocated)
{
    uint8_t mask = (uint8_t)(1u << (within % BITS_PER_BYTE));
    if (allocated) {
        sector[within / BITS_PER_BYTE] |= mask;
    } else {
        sector[within / BITS_PER_BYTE] &= (uint8_t)~mask;
    }
}

bool exfat_mark_clusters(FatVolume *volume, FatFile *bitmap, uint32_t first, uint32_t count,
                         bool allocated)
{
    uint32_t bit = first - FIRST_CLUSTER;
    uint32_t end = bit + count;
    while (bit < end) {
        uint32_t lba = 0;
        if (!fat_file_sector(volume, bitmap, bit / BITS_PER_SECTOR, &lba)) {
            return false;
        }
        uint8_t *sector = fat_sector_for_update(volume, lba);
        if (sector == NULL) {
            return false;
        }
        do {
            set_bits(sector, bit % BITS_PER_SECTOR, allocated);
            bit++;
        } while (bit < end && bit % BITS_PER_SECTOR != 0);
        if (!fat_commit_sector(volume, lba)) {
            return false;
        }
    }
    return true;
}
