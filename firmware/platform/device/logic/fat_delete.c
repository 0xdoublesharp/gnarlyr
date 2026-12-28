#include <string.h>

#include "core/bytes.h"
#include "device/fat.h"

#include "fat_create.h"
#include "fat_layout.h"

#define FAT32_ENTRY_MASK 0x0FFFFFFFu

enum {
    FIRST_CLUSTER = 2,
    ENTRY_SIZE = 32,
    ENTRY_DELETED = 0xE5,
    ENTRY_IN_USE_MASK = 0x7F,
    FAT16_PER_SECTOR = FAT_SECTOR_SIZE / 2,
    FAT32_PER_SECTOR = FAT_SECTOR_SIZE / 4
};

#ifndef FAT_RESERVE_EXFAT_ONLY
static bool valid_cluster(const FatVolume *volume, uint32_t cluster)
{
    return cluster >= FIRST_CLUSTER && cluster < volume->cluster_count + FIRST_CLUSTER;
}

static uint32_t per_sector(const FatVolume *volume)
{
    return volume->type == FAT_TYPE_16 ? FAT16_PER_SECTOR : FAT32_PER_SECTOR;
}

static bool valid_fat_chain(FatVolume *volume, const FatEntryLocation *where)
{
    if (where->length == 0) {
        return where->first_cluster == 0;
    }
    uint32_t expected = ((where->length - 1u) >> volume->cluster_shift) / FAT_SECTOR_SIZE + 1u;
    uint32_t cluster = where->first_cluster;
    if (expected > volume->cluster_count || !valid_cluster(volume, cluster)) {
        return false;
    }
    uint32_t eoc = volume->type == FAT_TYPE_32 ? 0x0FFFFFF8u : 0xFFF8u;
    for (uint32_t step = 0; step < expected; step++) {
        uint32_t next = 0;
        bool has_next = fat_next_cluster(volume, cluster, &next);
        if (step + 1 < expected) {
            if (!has_next) {
                return false;
            }
            cluster = next;
        } else if (has_next || next < eoc) {
            return false;
        }
    }
    return true;
}
#endif

#ifndef FAT_RESERVE_FAT_ONLY
static bool valid_exfat_allocation(FatVolume *volume, const FatEntryLocation *where,
                                   const FatFile *file)
{
    if (where->valid_length > where->length) {
        return false;
    }
    if (where->length == 0) {
        return where->first_cluster == 0;
    }
    FatFile bitmap;
    return exfat_find_bitmap(volume, &bitmap) && exfat_clusters_allocated(volume, &bitmap, file);
}
#endif

static bool valid_allocation(FatVolume *volume, const FatEntryLocation *where, const FatFile *file)
{
#ifndef FAT_RESERVE_FAT_ONLY
    if (volume->type == FAT_TYPE_EXFAT) {
        return valid_exfat_allocation(volume, where, file);
    }
#endif
#ifndef FAT_RESERVE_EXFAT_ONLY
    (void)file;
    return valid_fat_chain(volume, where);
#else
    (void)volume;
    (void)where;
    (void)file;
    return false;
#endif
}

static bool split_path(const char *path, char *parent, const char **name, size_t *length)
{
    const char *slash = NULL;
    const char *end = path;
    for (; *end != '\0'; end++) {
        slash = *end == '/' ? end : slash;
    }
    if (slash == NULL) {
        return false;
    }
    size_t parent_length = (size_t)(slash - path);
    *name = slash + 1;
    *length = (size_t)(end - *name);
    if (parent_length >= FAT_PARENT_CAPACITY || *length == 0) {
        return false;
    }
    memcpy(parent, path, parent_length);
    parent[parent_length] = '\0';
    return true;
}

static bool locate(FatVolume *volume, const char *path, FatFile *directory, FatEntryLocation *where)
{
    char parent[FAT_PARENT_CAPACITY];
    const char *name = NULL;
    size_t length = 0;
    FatDirCursor cursor;
    if (!split_path(path, parent, &name, &length) || !fat_open_directory(volume, parent, &cursor)) {
        return false;
    }
    *directory = cursor.directory;
    return fat_locate_entry(volume, directory, name, length, where) && !where->directory;
}

static bool mark_entry(FatVolume *volume, FatFile *directory, uint32_t index, bool exfat)
{
    const uint8_t *entry = fat_read_entry(volume, directory, index);
    if (entry == NULL) {
        return false;
    }
    uint8_t marker = exfat ? (uint8_t)(entry[0] & ENTRY_IN_USE_MASK) : ENTRY_DELETED;
    uint32_t offset = index * ENTRY_SIZE;
    uint32_t lba = 0;
    return fat_file_sector(volume, directory, offset / FAT_SECTOR_SIZE, &lba) &&
           fat_update_bytes(volume, lba, offset % FAT_SECTOR_SIZE, &marker, 1);
}

static bool mark_entries(FatVolume *volume, FatFile *directory, const FatEntryLocation *where)
{
    bool exfat = volume->type == FAT_TYPE_EXFAT;
#ifndef FAT_RESERVE_FAT_ONLY
    if (exfat && !exfat_valid_entry_checksum(volume, directory, where)) {
        return false;
    }
#endif
    for (uint32_t step = 0; step < where->count; step++) {
        uint32_t index = exfat ? where->index + step : where->index + where->count - 1 - step;
        if (!mark_entry(volume, directory, index, exfat)) {
            return false;
        }
    }
    return true;
}

#ifndef FAT_RESERVE_EXFAT_ONLY
static uint32_t take_entry(const FatVolume *volume, uint8_t *sector, uint32_t within)
{
    if (volume->type == FAT_TYPE_16) {
        uint32_t value = bytes_le16(sector + within * 2);
        sector[within * 2] = 0;
        sector[within * 2 + 1] = 0;
        return value;
    }
    uint8_t *entry = sector + within * 4;
    uint32_t value = bytes_le32(entry) & FAT32_ENTRY_MASK;
    entry[0] = 0;
    entry[1] = 0;
    entry[2] = 0;
    entry[3] &= 0xF0;
    return value;
}

static bool write_fat_copies(FatVolume *volume, uint32_t sector_index)
{
    uint32_t lba = volume->fat_start + sector_index;
    for (uint32_t copy = 1; copy < volume->fat_count; copy++) {
        if (!volume->device.write(volume->device.context, lba + copy * volume->fat_sectors, 1,
                                  fat_cached_sector(volume))) {
            volume->cache_count = 0;
            return false;
        }
    }
    return fat_commit_sector(volume, lba);
}

static bool clear_run(FatVolume *volume, uint32_t *cluster, uint32_t *freed)
{
    uint32_t per = per_sector(volume);
    uint32_t sector_index = *cluster / per;
    uint8_t *sector = fat_sector_for_update(volume, volume->fat_start + sector_index);
    if (sector == NULL) {
        return false;
    }
    do {
        *cluster = take_entry(volume, sector, *cluster % per);
        (*freed)++;
    } while (valid_cluster(volume, *cluster) && *cluster / per == sector_index);
    return write_fat_copies(volume, sector_index);
}

static bool release_fat_chain(FatVolume *volume, uint32_t first)
{
    uint32_t cluster = first;
    uint32_t freed = 0;
    while (valid_cluster(volume, cluster)) {
        if (!clear_run(volume, &cluster, &freed)) {
            return false;
        }
    }
    volume->fat_sector_valid = false;
    if (volume->allocation_hint > first) {
        volume->allocation_hint = first;
    }
    (void)fat_info_record(volume, first, freed, true);
    return true;
}
#endif

bool fat_release_clusters(FatVolume *volume, const FatFile *file)
{
#ifndef FAT_RESERVE_FAT_ONLY
    if (volume->type == FAT_TYPE_EXFAT) {
        return exfat_release_clusters(volume, file);
    }
#endif
#ifndef FAT_RESERVE_EXFAT_ONLY
    return file->first_cluster < FIRST_CLUSTER || release_fat_chain(volume, file->first_cluster);
#else
    (void)file;
    return false;
#endif
}

bool fat_delete(FatVolume *volume, const char *path)
{
    FatFile directory;
    FatEntryLocation where;
    if (volume->device.write == NULL || !locate(volume, path, &directory, &where)) {
        return false;
    }
    volume->parent_valid = false;
    FatFile file = {
        .first_cluster = where.first_cluster, .size = where.length, .contiguous = where.contiguous};
    return valid_allocation(volume, &where, &file) && mark_entries(volume, &directory, &where) &&
           fat_release_clusters(volume, &file);
}
