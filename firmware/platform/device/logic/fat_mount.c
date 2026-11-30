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
    GPT_MIN_ENTRY_BYTES = 128,
    GPT_MAX_ENTRIES = 128,
    FIRST_CLUSTER = 2,
    FAT16_MINIMUM_CLUSTERS = 4085,
    FAT32_MINIMUM_CLUSTERS = 65525,
    DIRECTORY_ENTRY_SIZE = 32,
    EXFAT_SECTOR_SHIFT = 9,
    EXFAT_MAXIMUM_CLUSTER_SHIFT = 16
};

static bool read_sector(BlockDevice device, uint32_t lba, uint32_t *sector)
{
    return device.read != NULL && device.read(device.context, lba, 1, sector);
}

static bool is_fat_boot_sector(const uint8_t *sector)
{
    uint8_t per_cluster = sector[13];
    return (sector[0] == 0xEB || sector[0] == 0xE9) && fat_le16(sector + 11) == FAT_SECTOR_SIZE &&
           per_cluster != 0 && (per_cluster & (per_cluster - 1)) == 0 && sector[16] != 0;
}

static uint32_t log2_of(uint32_t value)
{
    uint32_t shift = 0;
    while ((1u << shift) < value) {
        shift++;
    }
    return shift;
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
    uint32_t shift = log2_of(boot[13]);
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

static bool mount_partition(BlockDevice device, uint32_t *sector, FatVolume *volume, uint32_t start)
{
    return start != 0 && read_sector(device, start, sector) &&
           read_any_layout(volume, sector, start);
}

static bool scan_gpt(BlockDevice device, uint32_t *sector, FatVolume *volume, uint32_t lba,
                     uint32_t size, uint32_t total)
{
    static const uint8_t BASIC_DATA[] = {0xA2, 0xA0, 0xD0, 0xEB, 0xE5, 0xB9, 0x33, 0x44,
                                         0x87, 0xC0, 0x68, 0xB6, 0xB7, 0x26, 0x99, 0xC7};
    uint32_t loaded = UINT32_MAX;
    for (uint32_t offset = 0; offset < total; offset += size) {
        uint32_t sector_lba = lba + offset / FAT_SECTOR_SIZE;
        if (sector_lba != loaded) {
            if (!read_sector(device, sector_lba, sector)) {
                return false;
            }
            loaded = sector_lba;
        }
        const uint8_t *entry = (const uint8_t *)sector + offset % FAT_SECTOR_SIZE;
        if (memcmp(entry, BASIC_DATA, sizeof BASIC_DATA) == 0 && fat_le32(entry + 36) == 0) {
            loaded = UINT32_MAX;
            if (mount_partition(device, sector, volume, fat_le32(entry + 32))) {
                return true;
            }
        }
    }
    return false;
}

static bool mount_gpt(BlockDevice device, uint32_t *sector, FatVolume *volume)
{
    const uint8_t *header = (const uint8_t *)sector;
    if (!read_sector(device, 1, sector) || memcmp(header, "EFI PART", 8) != 0 ||
        fat_le32(header + 76) != 0) {
        return false;
    }
    uint32_t lba = fat_le32(header + 72);
    uint32_t count = fat_le32(header + 80);
    uint32_t size = fat_le32(header + 84);
    count = count < GPT_MAX_ENTRIES ? count : GPT_MAX_ENTRIES;
    uint32_t total = count * size;
    return size >= GPT_MIN_ENTRY_BYTES && size <= FAT_SECTOR_SIZE && (size & (size - 1)) == 0 &&
           count != 0 && lba >= 2 && lba <= UINT32_MAX - (total - 1) / FAT_SECTOR_SIZE &&
           scan_gpt(device, sector, volume, lba, size, total);
}

static bool mount_into(BlockDevice device, uint32_t *sector, FatVolume *volume)
{
    if (!read_sector(device, 0, sector)) {
        return false;
    }
    if (read_any_layout(volume, sector, 0)) {
        return true;
    }
    const uint8_t *bytes = (const uint8_t *)sector;
    if (fat_le16(bytes + SIGNATURE_OFFSET) != BOOT_SIGNATURE) {
        return false;
    }
    uint32_t starts[MBR_ENTRIES];
    bool protective_gpt = false;
    const uint8_t *entry = bytes + PARTITION_ENTRY;
    for (uint32_t index = 0; index < MBR_ENTRIES; index++, entry += MBR_ENTRY_BYTES) {
        uint8_t type = entry[4];
        protective_gpt |= type == MBR_PROTECTIVE_GPT;
        starts[index] = (entry[0] & 0x7Fu) == 0 && type != 0 && type != MBR_PROTECTIVE_GPT
                            ? fat_le32(entry + 8)
                            : 0;
    }
    if (protective_gpt && mount_gpt(device, sector, volume)) {
        return true;
    }
    for (uint32_t index = 0; index < MBR_ENTRIES; index++) {
        if (mount_partition(device, sector, volume, starts[index])) {
            return true;
        }
    }
    return false;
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
