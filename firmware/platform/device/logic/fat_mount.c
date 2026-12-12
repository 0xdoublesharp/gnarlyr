#include "fat_layout.h"

#include <stddef.h>
#include <string.h>

enum {
    BOOT_SIGNATURE = 0xAA55,
    SIGNATURE_OFFSET = 510,
    PARTITION_ENTRY = 0x1BE,
    MBR_ENTRY_BYTES = 16,
    MBR_ENTRIES = 4,
    MBR_PROTECTIVE_GPT = 0xEE,
    MBR_EFI_SYSTEM = 0xEF,
    GPT_MIN_ENTRY_BYTES = 128,
    GPT_MAX_ENTRIES = 128,
    FIRST_CLUSTER = 2,
    FAT16_MINIMUM_CLUSTERS = 4085,
    FAT32_MINIMUM_CLUSTERS = 65525,
    DIRECTORY_ENTRY_SIZE = 32,
    EXFAT_SECTOR_SHIFT = 9,
    EXFAT_MAXIMUM_CLUSTER_SHIFT = 16
};

static bool is_fat_boot_sector(const uint8_t *sector)
{
    uint8_t per_cluster = sector[13];
    return (sector[0] == 0xEB || sector[0] == 0xE9) && fat_le16(sector + 11) == FAT_SECTOR_SIZE &&
           per_cluster != 0 && (per_cluster & (per_cluster - 1)) == 0 && sector[16] != 0;
}

static bool read_layout(FatVolume *volume, const uint8_t *boot, uint32_t start)
{
    uint32_t total = fat_le16(boot + 19) != 0 ? fat_le16(boot + 19) : fat_le32(boot + 32);
    uint32_t fat_size = fat_le16(boot + 22) != 0 ? fat_le16(boot + 22) : fat_le32(boot + 36);
    uint32_t root_entries = fat_le16(boot + 17);
    uint32_t root_sectors =
        (root_entries * DIRECTORY_ENTRY_SIZE + FAT_SECTOR_SIZE - 1) / FAT_SECTOR_SIZE;
    uint32_t fat = fat_le16(boot + 14);
    uint32_t root = fat + boot[16] * fat_size;
    uint32_t used = root + root_sectors;
    if (total <= used) {
        return false;
    }
    uint32_t shift = (uint32_t)__builtin_ctz((unsigned)boot[13]);
    uint32_t clusters = (total - used) >> shift;
    bool fat32 = clusters >= FAT32_MINIMUM_CLUSTERS;
    if (clusters < FAT16_MINIMUM_CLUSTERS || (!fat32 && root_entries == 0)) {
        return false;
    }
    if (volume != NULL) {
        volume->volume_start = start;
        volume->root_sectors = root_sectors;
        volume->fat_start = start + fat;
        volume->fat_sectors = fat_size;
        volume->fat_count = boot[16];
        volume->root_start = start + root;
        volume->data_start = start + used;
        volume->cluster_shift = shift;
        volume->cluster_count = clusters;
        volume->root_cluster = fat_le32(boot + 44);
        volume->type = fat32 ? FAT_TYPE_32 : FAT_TYPE_16;
        uint32_t info = fat_le16(boot + 48);
        volume->info_sector = fat32 && info != 0 && info != 0xFFFF ? start + info : 0;
    }
    return true;
}

static bool read_exfat_layout(FatVolume *volume, const uint8_t *boot, uint32_t start)
{
    uint32_t clusters = fat_le32(boot + 92);
    uint32_t root = fat_le32(boot + 96);
    uint32_t shift = boot[109];
    if (boot[108] != EXFAT_SECTOR_SHIFT || shift > EXFAT_MAXIMUM_CLUSTER_SHIFT || clusters == 0 ||
        root < FIRST_CLUSTER) {
        return false;
    }
    if (volume != NULL) {
        volume->volume_start = start;
        volume->type = FAT_TYPE_EXFAT;
        volume->fat_start = start + fat_le32(boot + 80);
        volume->fat_sectors = fat_le32(boot + 84);
        volume->fat_count = boot[110];
        volume->data_start = start + fat_le32(boot + 88);
        volume->cluster_count = clusters;
        volume->root_cluster = root;
        volume->cluster_shift = shift;
    }
    return true;
}

static bool read_any_layout(FatVolume *volume, const uint32_t *sector, uint32_t start)
{
    const uint8_t *boot = (const uint8_t *)sector;
    if (fat_le16(boot + SIGNATURE_OFFSET) != BOOT_SIGNATURE) {
        return false;
    }
    if (memcmp(boot + 3, "EXFAT   ", 8) == 0) {
        return read_exfat_layout(volume, boot, start);
    }
    return is_fat_boot_sector(boot) && read_layout(volume, boot, start);
}

typedef enum PartitionResult {
    PARTITION_ABSENT,
    PARTITION_MOUNTED,
    PARTITION_UNREADABLE
} PartitionResult;

typedef struct PartitionSearch {
    const BlockDevice *device;
    uint32_t *sector;
    FatVolume *volume;
    uint32_t starts[MBR_ENTRIES];
} PartitionSearch;

static bool read_sector(const PartitionSearch *search, uint32_t lba)
{
    return search->device->read(search->device->context, lba, 1, search->sector);
}

static PartitionResult mount_partition(PartitionSearch *search, uint32_t start)
{
    if (start == 0) {
        return PARTITION_ABSENT;
    }
    if (!read_sector(search, start)) {
        return PARTITION_UNREADABLE;
    }
    return read_any_layout(search->volume, search->sector, start) ? PARTITION_MOUNTED
                                                                  : PARTITION_ABSENT;
}

static PartitionResult gpt_partition(PartitionSearch *search, const uint8_t *entry,
                                     uint32_t *loaded)
{
    static const uint8_t BASIC_DATA[] = {0xA2, 0xA0, 0xD0, 0xEB, 0xE5, 0xB9, 0x33, 0x44,
                                         0x87, 0xC0, 0x68, 0xB6, 0xB7, 0x26, 0x99, 0xC7};
    if (fat_le32(entry + 36) != 0) {
        return PARTITION_ABSENT;
    }
    uint32_t start = fat_le32(entry + 32);
    if (memcmp(entry, BASIC_DATA, sizeof BASIC_DATA) == 0) {
        *loaded = 0;
        return mount_partition(search, start);
    }
    for (uint32_t index = 0; index < MBR_ENTRIES; index++) {
        if (search->starts[index] == start) {
            search->starts[index] = 0;
        }
    }
    return PARTITION_ABSENT;
}

static PartitionResult scan_gpt(PartitionSearch *search, uint32_t lba, uint32_t size,
                                uint32_t total)
{
    uint32_t loaded = 0;
    for (uint32_t offset = 0; offset < total; offset += size) {
        uint32_t sector_lba = lba + offset / FAT_SECTOR_SIZE;
        if (sector_lba != loaded) {
            if (!read_sector(search, sector_lba)) {
                return PARTITION_UNREADABLE;
            }
            loaded = sector_lba;
        }
        const uint8_t *entry = (const uint8_t *)search->sector + offset % FAT_SECTOR_SIZE;
        PartitionResult result = gpt_partition(search, entry, &loaded);
        if (result != PARTITION_ABSENT) {
            return result;
        }
    }
    return PARTITION_ABSENT;
}

static PartitionResult mount_gpt(PartitionSearch *search)
{
    if (!read_sector(search, 1)) {
        return PARTITION_UNREADABLE;
    }
    const uint8_t *header = (const uint8_t *)search->sector;
    if (memcmp(header, "EFI PART", 8) != 0) {
        return PARTITION_ABSENT;
    }
    uint32_t lba = fat_le32(header + 72);
    uint32_t count = fat_le32(header + 80);
    uint32_t size = fat_le32(header + 84);
    bool truncated = count > GPT_MAX_ENTRIES;
    count = truncated ? GPT_MAX_ENTRIES : count;
    uint32_t total = count * size;
    if (fat_le32(header + 76) != 0 || size < GPT_MIN_ENTRY_BYTES || size > FAT_SECTOR_SIZE ||
        (size & (size - 1)) != 0 || count == 0 || lba < 2 ||
        lba > UINT32_MAX - (total - 1) / FAT_SECTOR_SIZE) {
        return PARTITION_UNREADABLE;
    }
    PartitionResult result = scan_gpt(search, lba, size, total);
    return truncated && result == PARTITION_ABSENT ? PARTITION_UNREADABLE : result;
}

static bool mount_into(BlockDevice device, uint32_t *sector, FatVolume *volume)
{
    PartitionSearch search;
    search.device = &device;
    search.sector = sector;
    search.volume = volume;
    if (device.read == NULL || !read_sector(&search, 0)) {
        return false;
    }
    if (read_any_layout(volume, sector, 0)) {
        return true;
    }
    const uint8_t *bytes = (const uint8_t *)sector;
    if (fat_le16(bytes + SIGNATURE_OFFSET) != BOOT_SIGNATURE) {
        return false;
    }
    bool protective_gpt = false;
    const uint8_t *entry = bytes + PARTITION_ENTRY;
    for (uint32_t index = 0; index < MBR_ENTRIES; index++, entry += MBR_ENTRY_BYTES) {
        uint8_t type = entry[4];
        search.starts[index] = 0;
        if (type == MBR_PROTECTIVE_GPT) {
            protective_gpt = true;
        } else if (type != 0 && type != MBR_EFI_SYSTEM && (entry[0] & 0x7Fu) == 0) {
            search.starts[index] = fat_le32(entry + 8);
        }
    }
    PartitionResult result = protective_gpt ? mount_gpt(&search) : PARTITION_ABSENT;
    for (uint32_t index = 0; index < MBR_ENTRIES && result == PARTITION_ABSENT; index++) {
        result = mount_partition(&search, search.starts[index]);
    }
    return result == PARTITION_MOUNTED;
}

bool fat_mount(FatVolume *volume, BlockDevice device)
{
    *volume = (FatVolume){.device = device};
    return mount_into(device, volume->cache, volume);
}

bool fat_mountable_with(BlockDevice device, uint32_t *sector)
{
    return mount_into(device, sector, NULL);
}

#ifndef ECHO_DEVICE_MODULE
bool fat_mountable(BlockDevice device)
{
    uint32_t sector[FAT_SECTOR_SIZE / 4];
    return fat_mountable_with(device, sector);
}
#endif
