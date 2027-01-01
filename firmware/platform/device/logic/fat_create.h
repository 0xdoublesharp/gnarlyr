#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "device/fat.h"
#include "fat_layout.h"

typedef struct FatNewEntry {
    const char *name;
    size_t length;
    bool directory;
    uint32_t size;
    const FileSource *source;
    FatFile *staged;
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

typedef struct FatSlotSearch {
    uint32_t slot;
    uint32_t existing_entries;
    bool needs_grow;
    bool at_end;
} FatSlotSearch;

typedef struct FatTail {
    uint32_t last;
    uint32_t count;
} FatTail;

enum {
    FAT_NEW_DATE_YEAR = 2026,
    FAT_NEW_DATE_MONTH = 1,
    FAT_NEW_DATE_DAY = 1,
    FAT_SHORT_NAME_LENGTH = 11
};

typedef enum FatOverlap {
    FAT_OVERLAP_NONE,
    FAT_OVERLAP_YES,
    FAT_OVERLAP_ERROR
} FatOverlap;

typedef struct FatShortName {
    uint8_t bytes[FAT_SHORT_NAME_LENGTH];
    uint8_t case_flags;
    bool needs_long_name;
} FatShortName;

FatReserveResult fat_choose_short_name(FatVolume *volume, FatFile *parent, const FatNewEntry *entry,
                                       FatShortName *name);

FatReserveResult fat_find_free_entries(FatVolume *volume, FatFile *parent, uint32_t needed,
                                       FatSlotSearch *out);
bool fat_terminate_directory(FatVolume *volume, FatFile *parent, const FatSlotSearch *slot,
                             uint32_t count);
uint32_t fat_new_cluster_count(const FatVolume *volume, const FatNewEntry *entry);
uint32_t fat_size_clusters(const FatVolume *volume, uint32_t size);
bool fat_find_tail(FatVolume *volume, const FatEntryLocation *where, FatTail *tail);
bool fat_last_linked_cluster(FatVolume *volume, uint32_t first, uint32_t count, uint32_t *last);
uint32_t fat_new_cleared_sectors(const FatVolume *volume, const FatNewEntry *entry);
bool fat_clear_file_sectors(FatVolume *volume, const FatFile *file, uint32_t count);
bool fat_prepare_contents(FatVolume *volume, FatFile *file, const FatNewEntry *entry);
FatReserveResult fat_prepare_file(FatVolume *volume, const FatNewEntry *entry, FatFile *out);
void fat_invalidate_cache(FatVolume *volume);
bool fat_release_clusters(FatVolume *volume, const FatFile *file);
bool exfat_release_clusters(FatVolume *volume, const FatFile *file);
bool fat_write_fat_copies(FatVolume *volume, uint32_t sector_index);
void fat_set_table_entry(const FatVolume *volume, uint8_t *sector, uint32_t within, uint32_t value);
bool fat_write_chain_run(FatVolume *volume, uint32_t first, uint32_t count, uint32_t last_value);
bool fat_write_entry(FatVolume *volume, FatFile *parent, uint32_t index, const uint8_t *entry);
uint8_t fat_upper_ascii(char character);
FatReserveResult fat_allocate_clusters(FatVolume *volume, uint32_t clusters, uint32_t *first);
FatReserveResult exfat_allocate_clusters(FatVolume *volume, uint32_t clusters, FatFile *file);
bool exfat_valid_entry_checksum(FatVolume *volume, FatFile *directory,
                                const FatEntryLocation *where);
bool fat_valid_old_entry(FatVolume *volume, const FatEntryLocation *where);
bool exfat_valid_old_entry(FatVolume *volume, FatFile *parent, const FatEntryLocation *where);
bool exfat_clusters_allocated(FatVolume *volume, FatFile *bitmap, const FatFile *file);
FatOverlap exfat_files_overlap(FatVolume *volume, const FatFile *first, const FatFile *second);
FatReserveResult fat_create_entry(FatVolume *volume, FatFile *parent, const FatNewEntry *entry,
                                  FatCreatedEntry *created);
FatReserveResult fat_replace_entry(FatVolume *volume, FatFile *parent,
                                   const FatEntryLocation *where, const FatNewEntry *entry);
FatReserveResult exfat_create_entry(FatVolume *volume, FatParentDir *parent,
                                    const FatNewEntry *entry, FatCreatedEntry *created);
FatReserveResult exfat_replace_entry(FatVolume *volume, FatFile *parent,
                                     const FatEntryLocation *where, const FatNewEntry *entry);
FatReserveResult fat_grow_entry(FatVolume *volume, FatFile *parent, const FatEntryLocation *where,
                                uint32_t size);
FatReserveResult exfat_grow_entry(FatVolume *volume, FatFile *parent, const FatEntryLocation *where,
                                  uint32_t size);
bool exfat_find_bitmap(FatVolume *volume, FatFile *bitmap);
bool exfat_mark_clusters(FatVolume *volume, FatFile *bitmap, uint32_t first, uint32_t count,
                         bool allocated);
