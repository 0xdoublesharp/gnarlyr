#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/file_source.h"
#include "device/block_device.h"

enum {
    FAT_SECTOR_SIZE = 512,
    FAT_CACHE_SECTORS = 8,
    FAT_DIRECT_SECTORS = 32,
    FAT_LONG_NAME_CAPACITY = 260,
    FAT_NAME_CAPACITY = 768,
    FAT_RESERVE_CLEARED_BYTES = 4096,
    FAT_RESERVE_NAME_LIMIT = 64,
    FAT_PARENT_CAPACITY = 256,
    FAT_EXTENT_CAPACITY = 32
};

typedef enum FatReserveResult {
    FAT_RESERVE_EXISTS,
    FAT_RESERVE_CREATED,
    FAT_RESERVE_NO_SPACE,
    FAT_RESERVE_FAILED,
    FAT_RESERVE_UNAVAILABLE
} FatReserveResult;

typedef enum FatStageMode {
    FAT_STAGE_NONE,
    FAT_STAGE_ALLOC,
    FAT_STAGE_COMMIT,
    FAT_STAGE_RELEASE,
    FAT_STAGE_CHECK
} FatStageMode;

typedef struct FatFile FatFile;

typedef struct FatReserveRequest {
    uint32_t size;
    const FileSource *source;
    FatFile *staged;
    bool grow;
    bool replace;
    uint8_t stage;
} FatReserveRequest;

typedef enum FatType {
    FAT_TYPE_16 = 16,
    FAT_TYPE_32 = 32,
    FAT_TYPE_EXFAT = 64
} FatType;

typedef enum FatExtentsState {
    FAT_EXTENTS_IDLE,
    FAT_EXTENTS_READY,
    FAT_EXTENTS_FAILED
} FatExtentsState;

typedef struct FatExtent {
    uint32_t index;
    uint32_t cluster;
} FatExtent;

typedef struct FatExtents {
    FatExtent entry[FAT_EXTENT_CAPACITY];
    uint32_t count;
    uint32_t clusters;
    uint32_t stride;
    uint32_t walked;
    uint32_t tail;
    FatExtentsState state;
} FatExtents;

typedef struct FatFile {
    FatExtents *extents;
    uint32_t first_cluster;
    uint32_t size;
    uint32_t cursor_index;
    uint32_t cursor_cluster;
    bool directory;
    bool contiguous;
} FatFile;

typedef struct FatVolume {
    BlockDevice device;
    FatType type;
    uint32_t volume_start;
    uint32_t fat_start;
    uint32_t fat_sectors;
    uint32_t fat_count;
    uint32_t info_sector;
    uint32_t root_start;
    uint32_t root_sectors;
    uint32_t root_cluster;
    uint32_t data_start;
    uint32_t cluster_count;
    uint32_t cluster_shift;
    uint32_t cache_lba;
    uint32_t cache_count;
    uint32_t cache_index;
    uint32_t *lent;
    uint32_t lent_lba;
    uint32_t lent_count;
    uint32_t lent_capacity;
    bool in_lent;
    uint32_t fat_sector_lba;
    bool fat_sector_valid;
    bool read_error;
    uint32_t cache[FAT_CACHE_SECTORS * FAT_SECTOR_SIZE / 4];
    uint32_t fat_sector[FAT_SECTOR_SIZE / 4];
    FatFile parent;
    uint32_t parent_length;
    bool parent_valid;
    bool parent_named;
    uint32_t allocation_hint;
    char parent_path[FAT_PARENT_CAPACITY];
#ifndef ECHO_DEVICE_OVERLAYS
    /* Host-only re-entrancy guard (ECHO_DEVICE_OVERLAYS is defined on all ARM device builds). */
    bool cache_busy;
#endif
} FatVolume;

/* Explicit scratch ownership guard for FatVolume.cache (sector zeroing, exFAT bitmap updates).
 * Traps on host/sanitizer/fuzzer builds if any code touches volume->cache while it is borrowed as
 * scratch; compiles to zero extra RAM/code on ARM device builds. */
static inline void fat_cache_assert_idle(const FatVolume *volume)
{
#ifndef ECHO_DEVICE_OVERLAYS
    if (volume->cache_busy) {
        __builtin_trap();
    }
#else
    (void)volume;
#endif
}

static inline void fat_cache_begin_scratch(FatVolume *volume)
{
#ifndef ECHO_DEVICE_OVERLAYS
    if (volume->cache_busy) {
        __builtin_trap();
    }
    volume->cache_busy = true;
#endif
    volume->cache_count = 0;
}

static inline void fat_cache_end_scratch(FatVolume *volume)
{
#ifndef ECHO_DEVICE_OVERLAYS
    if (!volume->cache_busy) {
        __builtin_trap();
    }
    volume->cache_busy = false;
#else
    (void)volume;
#endif
}

typedef struct FatDirCursor {
    FatFile directory;
    uint32_t index;
    bool failed;
} FatDirCursor;

typedef struct FatDirItem {
    FatFile file;
    bool hidden;
    uint32_t modified;
    uint32_t listed_size;
} FatDirItem;

typedef struct FatDirEntry {
    FatFile file;
    bool hidden;
    uint32_t modified;
    uint32_t listed_size;
    char name[FAT_NAME_CAPACITY];
} FatDirEntry;

extern uint16_t fat_long_name[FAT_LONG_NAME_CAPACITY];

bool fat_mount(FatVolume *volume, BlockDevice device);
bool fat_mountable(BlockDevice device);
bool fat_mountable_with(BlockDevice device, uint32_t *sector);
uint32_t fat_exfat_utc_stamp(uint32_t timestamp, uint8_t utc_offset);
bool fat_open_directory(FatVolume *volume, const char *path, FatDirCursor *cursor);
void fat_lend_window(FatVolume *volume, uint32_t *window, uint32_t sectors);
bool fat_next_item(FatVolume *volume, FatDirCursor *cursor, FatDirItem *item, char *name,
                   size_t name_capacity);
bool exfat_next_item(FatVolume *volume, FatDirCursor *cursor, FatDirItem *item, char *name,
                     size_t name_capacity);
bool fat_next_entry(FatVolume *volume, FatDirCursor *cursor, FatDirEntry *entry);
bool fat_open(FatVolume *volume, const char *path, FatFile *file);
void fat_attach_extents(FatFile *file, FatExtents *extents);
bool fat_read(FatVolume *volume, FatFile *file, uint32_t offset, void *buffer, uint32_t length);
bool fat_write(FatVolume *volume, FatFile *file, uint32_t offset, const void *bytes,
               uint32_t length);
FatReserveResult fat_reserve_request(FatVolume *volume, const char *path,
                                     const FatReserveRequest *request);
FatReserveResult fat_reserve(FatVolume *volume, const char *path, uint32_t size);
FatReserveResult fat_grow(FatVolume *volume, const char *path, uint32_t size);
FatReserveResult fat_reserve_source(FatVolume *volume, const char *path, uint32_t size,
                                    const FileSource *source);
bool fat_delete(FatVolume *volume, const char *path);
bool fat_file_sector(FatVolume *volume, FatFile *file, uint32_t sector_index, uint32_t *lba);

bool fat_fix_label(FatVolume *volume, const char *target, const char *legacy);
