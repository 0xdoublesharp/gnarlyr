#include "fat_layout.h"

#include <stddef.h>
#include <string.h>

#include "core/bytes.h"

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

typedef struct FatGeometry {
    uint32_t total;
    uint32_t fat;
    uint32_t fat_size;
    uint32_t data;
    uint32_t clusters;
    uint32_t root;
    uint32_t root_sectors;
    uint32_t info;
    uint8_t copies;
    uint8_t shift;
    FatType type;
} FatGeometry;

static bool read_fat_geometry(FatGeometry *layout, const uint8_t *boot)
{
    uint32_t per_cluster = boot[13];
    if ((boot[0] != 0xEB && boot[0] != 0xE9) || bytes_le16(boot + 11) != FAT_SECTOR_SIZE ||
        per_cluster == 0 || (per_cluster & (per_cluster - 1)) != 0) {
        return false;
    }
    uint32_t total = bytes_le16(boot + 19);
    layout->total = total != 0 ? total : bytes_le32(boot + 32);
    uint32_t size = bytes_le16(boot + 22);
    layout->fat_size = size != 0 ? size : bytes_le32(boot + 36);
    layout->copies = boot[16];
    layout->fat = bytes_le16(boot + 14);
    layout->root_sectors =
        (bytes_le16(boot + 17) * DIRECTORY_ENTRY_SIZE + FAT_SECTOR_SIZE - 1) / FAT_SECTOR_SIZE;
    uint64_t data =
        layout->fat + (uint64_t)layout->copies * layout->fat_size + layout->root_sectors;
    if (data >= layout->total) {
        return false;
    }
    layout->data = (uint32_t)data;
    layout->shift = (uint8_t)__builtin_ctz(per_cluster);
    layout->clusters = (layout->total - layout->data) >> layout->shift;
    if (layout->clusters >= FAT32_MINIMUM_CLUSTERS) {
        layout->type = FAT_TYPE_32;
        layout->root = bytes_le32(boot + 44);
        uint32_t info = bytes_le16(boot + 48);
        layout->info = info < layout->fat ? info : 0;
        return true;
    }
    layout->type = FAT_TYPE_16;
    layout->root = FIRST_CLUSTER;
    return layout->clusters >= FAT16_MINIMUM_CLUSTERS && layout->root_sectors != 0;
}

static bool read_exfat_geometry(FatGeometry *layout, const uint8_t *boot)
{
    layout->total = bytes_le32(boot + 72);
    layout->fat = bytes_le32(boot + 80);
    layout->fat_size = bytes_le32(boot + 84);
    layout->data = bytes_le32(boot + 88);
    layout->clusters = bytes_le32(boot + 92);
    layout->root = bytes_le32(boot + 96);
    layout->shift = boot[109];
    layout->copies = boot[110];
    layout->type = FAT_TYPE_EXFAT;
    return boot[108] == EXFAT_SECTOR_SHIFT && layout->shift <= EXFAT_MAXIMUM_CLUSTER_SHIFT &&
           bytes_le32(boot + 76) == 0 && layout->data < layout->total && layout->copies <= 2 &&
           layout->fat + (uint64_t)layout->copies * layout->fat_size <= layout->data &&
           layout->clusters <= (layout->total - layout->data) >> layout->shift;
}

static bool geometry_fits(const FatGeometry *layout, uint32_t limit)
{
    uint32_t entries_shift = layout->type == FAT_TYPE_16 ? 8u : 7u;
    return layout->total <= limit && layout->copies != 0 && layout->fat != 0 &&
           (layout->clusters + 1u) >> entries_shift < layout->fat_size &&
           layout->clusters <= (layout->type == FAT_TYPE_EXFAT ? 0x3FFFFFFEu : 0x0FFFFFF5u) &&
           layout->root >= FIRST_CLUSTER && layout->root - FIRST_CLUSTER < layout->clusters;
}

static void use_geometry(FatVolume *volume, const FatGeometry *layout, uint32_t start)
{
    volume->volume_start = start;
    volume->type = layout->type;
    volume->fat_start = start + layout->fat;
    volume->fat_sectors = layout->fat_size;
    volume->fat_count = layout->copies;
    volume->data_start = start + layout->data;
    volume->cluster_count = layout->clusters;
    volume->root_cluster = layout->root;
    volume->cluster_shift = layout->shift;
    volume->root_sectors = layout->root_sectors;
    volume->root_start = volume->data_start - layout->root_sectors;
    volume->info_sector = layout->info == 0 ? 0 : start + layout->info;
}

static bool read_any_layout(FatVolume *volume, const uint32_t *sector, uint32_t start,
                            uint32_t limit)
{
    const uint8_t *boot = (const uint8_t *)sector;
    if (bytes_le16(boot + SIGNATURE_OFFSET) != BOOT_SIGNATURE) {
        return false;
    }
    FatGeometry layout = {0};
    bool exfat = memcmp(boot + 3, "EXFAT   ", 8) == 0;
    if (!(exfat ? read_exfat_geometry(&layout, boot) : read_fat_geometry(&layout, boot)) ||
        !geometry_fits(&layout, limit)) {
        return false;
    }
    if (volume != NULL) {
        use_geometry(volume, &layout, start);
    }
    return true;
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
    uint32_t counts[MBR_ENTRIES];
} PartitionSearch;

static bool read_sector(const PartitionSearch *search, uint32_t lba)
{
    return search->device->read(search->device->context, lba, 1, search->sector);
}

static PartitionResult mount_partition(PartitionSearch *search, uint32_t start, uint32_t count)
{
    if (start == 0 || count == 0 || count - 1 > UINT32_MAX - start) {
        return PARTITION_ABSENT;
    }
    if (!read_sector(search, start)) {
        return PARTITION_UNREADABLE;
    }
    return read_any_layout(search->volume, search->sector, start, count) ? PARTITION_MOUNTED
                                                                         : PARTITION_ABSENT;
}

static PartitionResult gpt_partition(PartitionSearch *search, const uint8_t *entry,
                                     uint32_t *loaded)
{
    static const uint8_t BASIC_DATA[] = {0xA2, 0xA0, 0xD0, 0xEB, 0xE5, 0xB9, 0x33, 0x44,
                                         0x87, 0xC0, 0x68, 0xB6, 0xB7, 0x26, 0x99, 0xC7};
    if (bytes_le32(entry + 36) != 0) {
        return PARTITION_ABSENT;
    }
    uint32_t start = bytes_le32(entry + 32);
    if (memcmp(entry, BASIC_DATA, sizeof BASIC_DATA) == 0) {
        *loaded = 0;
        return mount_partition(search, start, UINT32_MAX - start + 1u);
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
    uint32_t lba = bytes_le32(header + 72);
    uint32_t count = bytes_le32(header + 80);
    uint32_t size = bytes_le32(header + 84);
    bool truncated = count > GPT_MAX_ENTRIES;
    count = truncated ? GPT_MAX_ENTRIES : count;
    uint32_t total = count * size;
    if (bytes_le32(header + 76) != 0 || size < GPT_MIN_ENTRY_BYTES || size > FAT_SECTOR_SIZE ||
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
    if (read_any_layout(volume, sector, 0, UINT32_MAX)) {
        return true;
    }
    const uint8_t *bytes = (const uint8_t *)sector;
    if (bytes_le16(bytes + SIGNATURE_OFFSET) != BOOT_SIGNATURE) {
        return false;
    }
    bool protective_gpt = false;
    const uint8_t *entry = bytes + PARTITION_ENTRY;
    for (uint32_t index = 0; index < MBR_ENTRIES; index++, entry += MBR_ENTRY_BYTES) {
        uint8_t type = entry[4];
        search.starts[index] = 0;
        search.counts[index] = 0;
        if (type == MBR_PROTECTIVE_GPT) {
            protective_gpt = true;
        } else if (type != 0 && type != MBR_EFI_SYSTEM && (entry[0] & 0x7Fu) == 0) {
            search.starts[index] = bytes_le32(entry + 8);
            search.counts[index] = bytes_le32(entry + 12);
        }
    }
    PartitionResult result = protective_gpt ? mount_gpt(&search) : PARTITION_ABSENT;
    for (uint32_t index = 0; index < MBR_ENTRIES && result == PARTITION_ABSENT; index++) {
        result = mount_partition(&search, search.starts[index], search.counts[index]);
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
