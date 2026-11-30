#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "device/fat.h"

typedef struct FatNewEntry {
    const char *name;
    size_t length;
    bool directory;
    uint32_t size;
} FatNewEntry;

typedef struct FatParentDir {
    FatFile file;
    FatFile container;
    uint32_t entry_slot;
    uint32_t entry_count;
    bool has_container;
} FatParentDir;

typedef struct FatCreatedEntry {
    FatFile file;
    uint32_t slot;
    uint32_t count;
} FatCreatedEntry;

enum {
    FAT_NEW_DATE_YEAR = 2026,
    FAT_NEW_DATE_MONTH = 1,
    FAT_NEW_DATE_DAY = 1
};

uint32_t fat_new_cluster_count(const FatVolume *volume, const FatNewEntry *entry);
uint32_t fat_new_cleared_sectors(const FatVolume *volume, const FatNewEntry *entry);
bool fat_clear_file_sectors(FatVolume *volume, const FatFile *file, uint32_t count);
uint8_t fat_upper_ascii(char character);
FatReserveResult fat_create_entry(FatVolume *volume, FatFile *parent, const FatNewEntry *entry,
                                  FatCreatedEntry *created);
FatReserveResult exfat_create_entry(FatVolume *volume, FatParentDir *parent,
                                    const FatNewEntry *entry, FatCreatedEntry *created);
bool exfat_find_bitmap(FatVolume *volume, FatFile *bitmap);
bool exfat_mark_clusters(FatVolume *volume, FatFile *bitmap, uint32_t first, uint32_t count,
                         bool allocated);
