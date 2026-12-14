#include "fat_layout.h"

#include "fat_extents.h"

#include <stddef.h>

#include "core/bytes.h"

#define FAT32_CLUSTER_MASK 0x0FFFFFFFu

enum {
    FIRST_CLUSTER = 2,
    DIRECTORY_ENTRY_SIZE = 32,
    INFO_STRUCT_OFFSET = 484,
    INFO_FREE_OFFSET = 488,
    INFO_NEXT_OFFSET = 492
};

#define INFO_UNKNOWN 0xFFFFFFFFu
#define INFO_LEAD_SIGNATURE 0x41615252u
#define INFO_STRUCT_SIGNATURE 0x61417272u

uint16_t fat_le16(const uint8_t *bytes)
{
    return (uint16_t)bytes_le16(bytes);
}

uint32_t fat_le32(const uint8_t *bytes)
{
    return bytes_le32(bytes);
}

const uint8_t *fat_cached_sector(const FatVolume *volume)
{
    const uint32_t *window = volume->in_lent ? volume->lent : volume->cache;
    return (const uint8_t *)window + volume->cache_index * FAT_SECTOR_SIZE;
}

bool fat_sector_cached(FatVolume *volume, uint32_t lba)
{
    bool lent = lba - volume->lent_lba < volume->lent_count;
    if (!lent && lba - volume->cache_lba >= volume->cache_count) {
        return false;
    }
    volume->in_lent = lent;
    volume->cache_index = lba - (lent ? volume->lent_lba : volume->cache_lba);
    return true;
}

bool fat_read_run(FatVolume *volume, uint32_t lba, uint32_t count)
{
    if (fat_sector_cached(volume, lba)) {
        return true;
    }
    bool lent = volume->lent != NULL && !volume->in_lent;
    uint32_t limit = lent ? volume->lent_capacity : FAT_CACHE_SECTORS;
    uint32_t *first = lent ? &volume->lent_lba : &volume->cache_lba;
    uint32_t *filled = lent ? &volume->lent_count : &volume->cache_count;
    count = count < limit ? count : limit;
    *first = lba;
    *filled = 0;
    volume->in_lent = lent;
    volume->cache_index = 0;
    if (!volume->device.read(volume->device.context, lba, count,
                             lent ? volume->lent : volume->cache)) {
        volume->read_error = true;
        return false;
    }
    *filled = count;
    return true;
}

void fat_lend_window(FatVolume *volume, uint32_t *window, uint32_t sectors)
{
    volume->lent = window;
    volume->lent_capacity = sectors;
    volume->lent_count = 0;
    volume->in_lent = false;
}

bool fat_read_sector(FatVolume *volume, uint32_t lba)
{
    return fat_read_run(volume, lba, 1);
}

uint8_t *fat_sector_for_update(FatVolume *volume, uint32_t lba)
{
    fat_lend_window(volume, NULL, 0);
    if (!fat_read_run(volume, lba, 1)) {
        return NULL;
    }
    return (uint8_t *)volume->cache + volume->cache_index * FAT_SECTOR_SIZE;
}

bool fat_commit_sector(FatVolume *volume, uint32_t lba)
{
    if (volume->fat_sector_lba == lba) {
        volume->fat_sector_valid = false;
    }
    if (!fat_sector_cached(volume, lba) ||
        !volume->device.write(volume->device.context, lba, 1, fat_cached_sector(volume))) {
        volume->cache_count = 0;
        return false;
    }
    return true;
}

bool fat_write_run(FatVolume *volume, uint32_t lba, const uint8_t *bytes, uint32_t count)
{
    fat_lend_window(volume, NULL, 0);
    uint8_t *cache = (uint8_t *)volume->cache;
    uint32_t total = count * FAT_SECTOR_SIZE;
    for (uint32_t index = 0; index < total; index++) {
        cache[index] = bytes[index];
    }
    volume->cache_lba = lba;
    volume->cache_index = 0;
    volume->cache_count = count;
    if (!volume->device.write(volume->device.context, lba, count, volume->cache)) {
        volume->cache_count = 0;
        return false;
    }
    return true;
}

bool fat_update_bytes(FatVolume *volume, uint32_t lba, uint32_t within, const uint8_t *bytes,
                      uint32_t length)
{
    uint8_t *sector = fat_sector_for_update(volume, lba);
    if (sector == NULL) {
        return false;
    }
    for (uint32_t index = 0; index < length; index++) {
        sector[within + index] = bytes[index];
    }
    return fat_commit_sector(volume, lba);
}

bool fat_clear_sectors(FatVolume *volume, uint32_t lba, uint32_t count)
{
    fat_lend_window(volume, NULL, 0);
    volume->cache_count = 0;
    volume->fat_sector_valid = false;
    uint8_t *zero = (uint8_t *)volume->cache;
    for (uint32_t index = 0; index < FAT_SECTOR_SIZE; index++) {
        zero[index] = 0;
    }
    for (uint32_t index = 0; index < count; index++) {
        if (!volume->device.write(volume->device.context, lba + index, 1, zero)) {
            return false;
        }
    }
    return true;
}

uint32_t fat_cluster_lba(const FatVolume *volume, uint32_t cluster)
{
    return volume->data_start + ((cluster - FIRST_CLUSTER) << volume->cluster_shift);
}

static bool read_fat_sector(FatVolume *volume, uint32_t lba)
{
    if (volume->fat_sector_valid && volume->fat_sector_lba == lba) {
        return true;
    }
    volume->fat_sector_lba = lba;
    volume->fat_sector_valid =
        volume->device.read(volume->device.context, lba, 1, volume->fat_sector);
    if (!volume->fat_sector_valid) {
        volume->read_error = true;
    }
    return volume->fat_sector_valid;
}

static uint32_t chain_entry(const FatVolume *volume, const uint8_t *bytes)
{
    if (volume->type == FAT_TYPE_16) {
        return fat_le16(bytes);
    }
    return fat_le32(bytes) & (volume->type == FAT_TYPE_32 ? FAT32_CLUSTER_MASK : UINT32_MAX);
}

static bool chain_valid(const FatVolume *volume, uint32_t next)
{
    return next >= FIRST_CLUSTER && next < volume->cluster_count + FIRST_CLUSTER;
}

static uint32_t chain_offset(const FatVolume *volume, uint32_t cluster)
{
    return cluster * (volume->type == FAT_TYPE_16 ? 2u : 4u);
}

bool fat_next_cluster(FatVolume *volume, uint32_t cluster, uint32_t *next)
{
    uint32_t offset = chain_offset(volume, cluster);
    if (!read_fat_sector(volume, volume->fat_start + offset / FAT_SECTOR_SIZE)) {
        return false;
    }
    *next = chain_entry(volume, (const uint8_t *)volume->fat_sector + offset % FAT_SECTOR_SIZE);
    return chain_valid(volume, *next);
}

bool fat_chain_next(FatVolume *volume, uint32_t cluster, uint32_t *next)
{
    uint32_t offset = chain_offset(volume, cluster);
    uint32_t lba = volume->fat_start + offset / FAT_SECTOR_SIZE;
    uint32_t left = volume->fat_start + volume->fat_sectors - lba;
    if (left == 0 ||
        !fat_read_run(volume, lba, left < FAT_CACHE_SECTORS ? left : FAT_CACHE_SECTORS)) {
        return false;
    }
    *next = chain_entry(volume, fat_cached_sector(volume) + offset % FAT_SECTOR_SIZE);
    return chain_valid(volume, *next);
}

static bool walk_to(FatVolume *volume, FatFile *file, uint32_t index, uint32_t *cluster)
{
    if (file->cursor_cluster == 0 || index < file->cursor_index) {
        file->cursor_index = 0;
        file->cursor_cluster = file->first_cluster;
    }
    while (file->cursor_index < index) {
        if (!fat_next_cluster(volume, file->cursor_cluster, &file->cursor_cluster)) {
            file->cursor_cluster = 0;
            return false;
        }
        file->cursor_index++;
    }
    *cluster = file->cursor_cluster;
    return *cluster >= FIRST_CLUSTER;
}

static bool cluster_at(FatVolume *volume, FatFile *file, uint32_t index, uint32_t *cluster)
{
    if (index >= volume->cluster_count) {
        return false;
    }
    if (file->contiguous) {
        *cluster = file->first_cluster + index;
        return file->first_cluster >= FIRST_CLUSTER &&
               *cluster < volume->cluster_count + FIRST_CLUSTER;
    }
    FatLookup lookup = fat_extents_lookup(volume, file, index, cluster);
    if (lookup != FAT_LOOKUP_UNMAPPED) {
        return lookup == FAT_LOOKUP_FOUND;
    }
    return walk_to(volume, file, index, cluster);
}

static bool is_fixed_root(const FatFile *file)
{
    return file->directory && file->first_cluster == 0;
}

bool fat_file_sector(FatVolume *volume, FatFile *file, uint32_t sector_index, uint32_t *lba)
{
    if (is_fixed_root(file)) {
        *lba = volume->root_start + sector_index;
        return sector_index < volume->root_sectors;
    }
    uint32_t cluster = 0;
    if (!cluster_at(volume, file, sector_index >> volume->cluster_shift, &cluster)) {
        return false;
    }
    uint32_t within = sector_index & ((1u << volume->cluster_shift) - 1u);
    *lba = volume->data_start + ((cluster - FIRST_CLUSTER) << volume->cluster_shift) + within;
    return true;
}

FatFile fat_root_directory(const FatVolume *volume)
{
    uint32_t first = volume->type == FAT_TYPE_16 ? 0 : volume->root_cluster;
    return (FatFile){.first_cluster = first, .size = UINT32_MAX, .directory = true};
}

uint32_t fat_run_from(FatVolume *volume, FatFile *file, uint32_t sector_index, uint32_t first,
                      uint32_t limit)
{
    if (is_fixed_root(file)) {
        uint32_t left = volume->root_sectors - sector_index;
        return left < limit ? left : limit;
    }
    uint32_t stride = 1u << volume->cluster_shift;
    uint32_t length = stride - (sector_index & (stride - 1u));
    uint32_t lba = first;
    while (length < limit && fat_file_sector(volume, file, sector_index + length, &lba) &&
           lba == first + length) {
        length += stride;
    }
    return length < limit ? length : limit;
}

uint32_t fat_run_length(FatVolume *volume, FatFile *file, uint32_t sector_index, uint32_t limit)
{
    FatFile ahead = *file;
    uint32_t first = 0;
    if (!fat_file_sector(volume, &ahead, sector_index, &first)) {
        return 0;
    }
    return fat_run_from(volume, &ahead, sector_index, first, limit);
}

const uint8_t *fat_read_entry(FatVolume *volume, FatFile *directory, uint32_t index)
{
    volume->read_error = false;
    uint32_t offset = index * DIRECTORY_ENTRY_SIZE;
    uint32_t sector = offset / FAT_SECTOR_SIZE;
    uint32_t lba = 0;
    if (offset >= directory->size || !fat_file_sector(volume, directory, sector, &lba)) {
        return NULL;
    }
    if (!fat_sector_cached(volume, lba)) {
        uint32_t left = (directory->size - 1) / FAT_SECTOR_SIZE - sector + 1;
        uint32_t run = fat_run_length(volume, directory, sector,
                                      left < FAT_CACHE_SECTORS ? left : FAT_CACHE_SECTORS);
        if (run == 0) {
            return NULL;
        }
        volume->read_error = false;
        if (!fat_read_run(volume, lba, run)) {
            return NULL;
        }
    }
    return fat_cached_sector(volume) + offset % FAT_SECTOR_SIZE;
}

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
