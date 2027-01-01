#include "fat_create.h"

#include "core/bytes.h"
#include "exfat_checksum.h"
#include "fat_layout.h"

#define EXFAT_END_OF_CHAIN 0xFFFFFFFFu

enum {
    FIRST_CLUSTER = 2,
    ENTRY_SIZE = 32,
    ENTRIES_PER_SECTOR = FAT_SECTOR_SIZE / ENTRY_SIZE,
    ENTRY_FILE = 0x85,
    ENTRY_STREAM = 0xC0,
    ENTRY_NAME = 0xC1,
    ATTRIBUTE_DIRECTORY = 0x10,
    ATTRIBUTE_ARCHIVE = 0x20,
    STREAM_FLAGS_CHAINED = 0x01,
    STREAM_FLAGS_CONTIGUOUS = 0x03,
    NAME_UNITS_PER_ENTRY = 15,
    MAXIMUM_SET_ENTRIES = 2 +
        (FAT_RESERVE_NAME_LIMIT + NAME_UNITS_PER_ENTRY - 1) / NAME_UNITS_PER_ENTRY,
    BITS_PER_BYTE = 8,
    BITS_PER_SECTOR = FAT_SECTOR_SIZE * BITS_PER_BYTE
};

typedef struct ExfatRun {
    uint32_t first;
    uint32_t count;
} ExfatRun;

static bool bitmap_sector(FatVolume *volume, FatFile *bitmap, uint32_t sector_index)
{
    uint32_t lba = 0;
    if (!fat_file_sector(volume, bitmap, sector_index, &lba)) {
        return false;
    }
    uint32_t run = fat_sector_cached(volume, lba)
                       ? 1
                       : fat_run_length(volume, bitmap, sector_index, FAT_CACHE_SECTORS);
    return run != 0 && fat_read_run(volume, lba, run);
}

static FatReserveResult find_free_run(FatVolume *volume, FatFile *bitmap, uint32_t needed,
                                      uint32_t *first)
{
    uint32_t run = 0;
    for (uint32_t bit = 0; bit < volume->cluster_count; bit++) {
        if (bit % BITS_PER_SECTOR == 0 && !bitmap_sector(volume, bitmap, bit / BITS_PER_SECTOR)) {
            return FAT_RESERVE_FAILED;
        }
        uint32_t within = bit % BITS_PER_SECTOR;
        uint8_t byte = fat_cached_sector(volume)[within / BITS_PER_BYTE];
        run = (byte >> (within % BITS_PER_BYTE) & 1u) == 0 ? run + 1 : 0;
        if (run == needed) {
            *first = bit + 1 - needed + FIRST_CLUSTER;
            return FAT_RESERVE_CREATED;
        }
    }
    return FAT_RESERVE_NO_SPACE;
}

static FatReserveResult has_free_clusters(FatVolume *volume, FatFile *bitmap, uint32_t needed)
{
    uint32_t found = 0;
    for (uint32_t bit = 0; bit < volume->cluster_count; bit++) {
        if (bit % BITS_PER_SECTOR == 0 && !bitmap_sector(volume, bitmap, bit / BITS_PER_SECTOR)) {
            return FAT_RESERVE_FAILED;
        }
        uint32_t within = bit % BITS_PER_SECTOR;
        uint8_t byte = fat_cached_sector(volume)[within / BITS_PER_BYTE];
        if ((byte >> (within % BITS_PER_BYTE) & 1u) == 0) {
            found++;
            if (found == needed) {
                return FAT_RESERVE_CREATED;
            }
        }
    }
    return FAT_RESERVE_NO_SPACE;
}

static bool next_free_run(FatVolume *volume, FatFile *bitmap, uint32_t cursor, ExfatRun *run)
{
    uint32_t limit = run->count;
    uint32_t bit = cursor;
    while (bit < volume->cluster_count) {
        if ((bit == cursor || bit % BITS_PER_SECTOR == 0) &&
            !bitmap_sector(volume, bitmap, bit / BITS_PER_SECTOR)) {
            return false;
        }
        uint32_t within = bit % BITS_PER_SECTOR;
        uint8_t byte = fat_cached_sector(volume)[within / BITS_PER_BYTE];
        if ((byte >> (within % BITS_PER_BYTE) & 1u) == 0) {
            break;
        }
        bit++;
    }
    if (bit >= volume->cluster_count) {
        return false;
    }
    uint32_t start = bit;
    while (bit < volume->cluster_count && bit - start < limit) {
        if (bit % BITS_PER_SECTOR == 0 && !bitmap_sector(volume, bitmap, bit / BITS_PER_SECTOR)) {
            return false;
        }
        uint32_t within = bit % BITS_PER_SECTOR;
        uint8_t byte = fat_cached_sector(volume)[within / BITS_PER_BYTE];
        if ((byte >> (within % BITS_PER_BYTE) & 1u) != 0) {
            break;
        }
        bit++;
    }
    run->first = start + FIRST_CLUSTER;
    run->count = bit - start;
    return true;
}

static bool allocate_fragmented(FatVolume *volume, FatFile *bitmap, uint32_t clusters,
                                uint32_t *first)
{
    uint32_t cursor = 0;
    uint32_t remaining = clusters;
    uint32_t prev = 0;
    uint32_t head = 0;
    while (remaining > 0) {
        ExfatRun run = {.count = remaining};
        if (!next_free_run(volume, bitmap, cursor, &run) ||
            !exfat_mark_clusters(volume, bitmap, run.first, run.count, true)) {
            return false;
        }
        if (head == 0) {
            head = run.first;
        }
        if (prev != 0 && !fat_write_chain_run(volume, prev, 1, run.first)) {
            return false;
        }
        remaining -= run.count;
        if (remaining == 0) {
            if (!fat_write_chain_run(volume, run.first, run.count, EXFAT_END_OF_CHAIN)) {
                return false;
            }
        } else if (run.count > 1 && !fat_write_chain_run(volume, run.first, run.count - 1,
                                                         run.first + run.count - 1)) {
            return false;
        }
        prev = run.first + run.count - 1;
        cursor = run.first - FIRST_CLUSTER + run.count;
    }
    *first = head;
    return true;
}

static uint32_t set_entry_count(const FatNewEntry *entry)
{
    return 2u + ((uint32_t)entry->length + NAME_UNITS_PER_ENTRY - 1) / NAME_UNITS_PER_ENTRY;
}

static uint16_t rotate_add(uint16_t value, uint8_t byte)
{
    return (uint16_t)(((value & 1u) != 0 ? 0x8000u : 0u) + (value >> 1) + byte);
}

static uint16_t name_hash(const FatNewEntry *entry)
{
    uint16_t hash = 0;
    for (size_t index = 0; index < entry->length; index++) {
        hash = rotate_add(hash, fat_upper_ascii(entry->name[index]));
        hash = rotate_add(hash, 0);
    }
    return hash;
}

static uint16_t set_checksum(const uint8_t *entries, uint32_t count)
{
    uint16_t checksum = 0;
    for (uint32_t index = 0; index < count; index++) {
        checksum = exfat_checksum_entry(checksum, entries + index * ENTRY_SIZE, index == 0);
    }
    return checksum;
}

static uint32_t new_timestamp(void)
{
    return (uint32_t)(FAT_NEW_DATE_YEAR - 1980) << 25 | (uint32_t)FAT_NEW_DATE_MONTH << 21 |
           (uint32_t)FAT_NEW_DATE_DAY << 16;
}

static void fill_file_entry(uint8_t *entry, uint32_t count, bool directory)
{
    entry[0] = ENTRY_FILE;
    entry[1] = (uint8_t)(count - 1);
    bytes_put_le16(entry + 4, directory ? ATTRIBUTE_DIRECTORY : ATTRIBUTE_ARCHIVE);
    bytes_put_le32(entry + 8, new_timestamp());
    bytes_put_le32(entry + 12, new_timestamp());
    bytes_put_le32(entry + 16, new_timestamp());
}

static void fill_stream_entry(uint8_t *entry, const FatNewEntry *new_entry, const FatFile *file,
                              uint32_t length)
{
    entry[0] = ENTRY_STREAM;
    entry[1] = file->contiguous ? STREAM_FLAGS_CONTIGUOUS : STREAM_FLAGS_CHAINED;
    entry[3] = (uint8_t)new_entry->length;
    bytes_put_le16(entry + 4, name_hash(new_entry));
    bytes_put_le32(entry + 8, length);
    bytes_put_le32(entry + 20, file->first_cluster);
    bytes_put_le32(entry + 24, length);
}

static void fill_name_entries(uint8_t *entries, const FatNewEntry *entry, uint32_t count)
{
    for (uint32_t slot = 0; slot < count; slot++) {
        uint8_t *name = entries + slot * ENTRY_SIZE;
        name[0] = ENTRY_NAME;
        for (uint32_t unit = 0; unit < NAME_UNITS_PER_ENTRY; unit++) {
            size_t position = slot * NAME_UNITS_PER_ENTRY + unit;
            bytes_put_le16(name + 2 + unit * 2,
                           position < entry->length ? (uint8_t)entry->name[position] : 0);
        }
    }
}

static void build_set(uint8_t *entries, const FatNewEntry *entry, const FatFile *file,
                      uint32_t length)
{
    uint32_t count = set_entry_count(entry);
    for (uint32_t index = 0; index < count * ENTRY_SIZE; index++) {
        entries[index] = 0;
    }
    fill_file_entry(entries, count, entry->directory);
    fill_stream_entry(entries + ENTRY_SIZE, entry, file, length);
    fill_name_entries(entries + 2 * ENTRY_SIZE, entry, count - 2);
    bytes_put_le16(entries + 2, set_checksum(entries, count));
}

static bool write_secondary_entries(FatVolume *volume, FatFile *parent, uint32_t first,
                                    const uint8_t *entries, uint32_t count)
{
    for (uint32_t index = count - 1; index > 0; index--) {
        if (!fat_write_entry(volume, parent, first + index, entries + index * ENTRY_SIZE)) {
            return false;
        }
    }
    return true;
}

static bool copy_entry(FatVolume *volume, FatFile *directory, uint32_t index, uint8_t *out)
{
    const uint8_t *entry = fat_read_entry(volume, directory, index);
    if (entry == NULL) {
        return false;
    }
    for (uint32_t byte = 0; byte < ENTRY_SIZE; byte++) {
        out[byte] = entry[byte];
    }
    return true;
}

static bool publish_lengths(FatVolume *volume, FatParentDir *parent, const uint8_t *entries,
                            const uint8_t *old_entries)
{
    uint32_t slot = parent->entry_slot;
    FatFile *directory = &parent->container;
    uint32_t within = slot % ENTRIES_PER_SECTOR;
    if (within + 1 < ENTRIES_PER_SECTOR) {
        uint32_t lba = 0;
        return fat_file_sector(volume, directory, slot / ENTRIES_PER_SECTOR, &lba) &&
               fat_update_bytes(volume, lba, within * ENTRY_SIZE, entries, 2 * ENTRY_SIZE);
    }
    if (fat_write_entry(volume, directory, slot + 1, entries + ENTRY_SIZE) &&
        fat_write_entry(volume, directory, slot, entries)) {
        return true;
    }
    (void)fat_write_entry(volume, directory, slot + 1, old_entries + ENTRY_SIZE);
    (void)fat_write_entry(volume, directory, slot, old_entries);
    return false;
}

static bool update_entry_lengths(FatVolume *volume, FatParentDir *parent, uint32_t data_length,
                                 uint32_t valid_length)
{
    uint8_t entries[2 * ENTRY_SIZE];
    uint8_t old_entries[2 * ENTRY_SIZE];
    uint8_t *primary = entries;
    uint8_t *stream = entries + ENTRY_SIZE;
    if (parent->entry_count < 3 ||
        !copy_entry(volume, &parent->container, parent->entry_slot, old_entries) ||
        !copy_entry(volume, &parent->container, parent->entry_slot + 1, old_entries + ENTRY_SIZE) ||
        old_entries[0] != ENTRY_FILE || old_entries[ENTRY_SIZE] != ENTRY_STREAM ||
        parent->entry_count != 1u + old_entries[1]) {
        return false;
    }
    for (uint32_t byte = 0; byte < sizeof entries; byte++) {
        entries[byte] = old_entries[byte];
    }
    stream[1] = parent->file.contiguous ? STREAM_FLAGS_CONTIGUOUS : STREAM_FLAGS_CHAINED;
    bytes_put_le32(stream + 8, valid_length);
    bytes_put_le32(stream + 12, 0);
    bytes_put_le32(stream + 20, parent->file.first_cluster);
    bytes_put_le32(stream + 24, data_length);
    bytes_put_le32(stream + 28, 0);
    uint16_t checksum = exfat_checksum_entry(0, primary, true);
    checksum = exfat_checksum_entry(checksum, stream, false);
    for (uint32_t offset = 2; offset < parent->entry_count; offset++) {
        const uint8_t *entry =
            fat_read_entry(volume, &parent->container, parent->entry_slot + offset);
        if (entry == NULL) {
            return false;
        }
        checksum = exfat_checksum_entry(checksum, entry, false);
    }
    bytes_put_le16(primary + 2, checksum);
    return publish_lengths(volume, parent, entries, old_entries);
}

static FatReserveResult grow_directory(FatVolume *volume, FatParentDir *parent, FatFile *bitmap,
                                       uint32_t existing_entries)
{
    uint32_t cluster_bytes = (uint32_t)FAT_SECTOR_SIZE << volume->cluster_shift;
    uint32_t existing_clusters = (existing_entries >> volume->cluster_shift) / ENTRIES_PER_SECTOR;
    if (!parent->has_container && parent->file.first_cluster != volume->root_cluster) {
        return FAT_RESERVE_FAILED;
    }
    if (parent->has_container && parent->file.size > UINT32_MAX - cluster_bytes) {
        return FAT_RESERVE_FAILED;
    }
    uint32_t last = 0;
    if (parent->file.contiguous ? existing_entries * ENTRY_SIZE != parent->file.size
                                : !fat_last_linked_cluster(volume, parent->file.first_cluster,
                                                           existing_clusters, &last)) {
        return FAT_RESERVE_FAILED;
    }
    uint32_t added = 0;
    FatReserveResult result = find_free_run(volume, bitmap, 1, &added);
    if (result != FAT_RESERVE_CREATED) {
        return result;
    }
    bool ok =
        fat_clear_sectors(volume, fat_cluster_lba(volume, added), 1u << volume->cluster_shift) &&
        exfat_mark_clusters(volume, bitmap, added, 1, true) &&
        fat_write_chain_run(volume, added, 1, EXFAT_END_OF_CHAIN) &&
        (parent->file.contiguous
             ? fat_write_chain_run(volume, parent->file.first_cluster, existing_clusters, added)
             : fat_write_chain_run(volume, last, 1, added));
    if (!ok) {
        return FAT_RESERVE_FAILED;
    }
    if (parent->has_container) {
        uint32_t new_size = parent->file.size + cluster_bytes;
        parent->file.contiguous = false;
        if (!update_entry_lengths(volume, parent, new_size, new_size)) {
            return FAT_RESERVE_FAILED;
        }
        parent->file.size = new_size;
    }
    parent->file.cursor_index = 0;
    parent->file.cursor_cluster = 0;
    return FAT_RESERVE_CREATED;
}

static FatReserveResult allocate_clusters(FatVolume *volume, FatFile *bitmap, uint32_t clusters,
                                          FatFile *file)
{
    uint32_t first = 0;
    FatReserveResult result = find_free_run(volume, bitmap, clusters, &first);
    if (result == FAT_RESERVE_CREATED) {
        if (!exfat_mark_clusters(volume, bitmap, first, clusters, true)) {
            return FAT_RESERVE_FAILED;
        }
        file->first_cluster = first;
        file->contiguous = true;
        return FAT_RESERVE_CREATED;
    }
    if (result != FAT_RESERVE_NO_SPACE || clusters <= 1) {
        return result;
    }
    result = has_free_clusters(volume, bitmap, clusters);
    if (result != FAT_RESERVE_CREATED) {
        return result;
    }
    if (!allocate_fragmented(volume, bitmap, clusters, &first)) {
        return FAT_RESERVE_FAILED;
    }
    file->first_cluster = first;
    file->contiguous = false;
    return FAT_RESERVE_CREATED;
}

FatReserveResult exfat_allocate_clusters(FatVolume *volume, uint32_t clusters, FatFile *file)
{
    FatFile bitmap;
    return exfat_find_bitmap(volume, &bitmap) ? allocate_clusters(volume, &bitmap, clusters, file)
                                              : FAT_RESERVE_FAILED;
}

static FatReserveResult append_clusters(FatVolume *volume, const FatEntryLocation *where,
                                        FatTail tail, uint32_t added)
{
    FatFile bitmap;
    FatFile suffix;
    if (!exfat_find_bitmap(volume, &bitmap)) {
        return FAT_RESERVE_FAILED;
    }
    FatReserveResult result = allocate_clusters(volume, &bitmap, added, &suffix);
    if (result != FAT_RESERVE_CREATED) {
        return result;
    }
    if (suffix.contiguous &&
        !fat_write_chain_run(volume, suffix.first_cluster, added, EXFAT_END_OF_CHAIN)) {
        return FAT_RESERVE_FAILED;
    }
    uint32_t first = where->contiguous ? where->first_cluster : tail.last;
    uint32_t count = where->contiguous ? tail.count : 1;
    return fat_write_chain_run(volume, first, count, suffix.first_cluster) ? FAT_RESERVE_CREATED
                                                                           : FAT_RESERVE_FAILED;
}

__attribute__((noinline)) FatReserveResult exfat_grow_entry(FatVolume *volume, FatFile *parent,
                                                            const FatEntryLocation *where,
                                                            uint32_t size)
{
    if (where->index % ENTRIES_PER_SECTOR == ENTRIES_PER_SECTOR - 1) {
        return FAT_RESERVE_FAILED;
    }
    FatTail tail;
    if (!fat_find_tail(volume, where, &tail)) {
        return FAT_RESERVE_FAILED;
    }
    uint32_t needed = fat_size_clusters(volume, size);
    bool append = needed > tail.count;
    if (append) {
        FatReserveResult result = append_clusters(volume, where, tail, needed - tail.count);
        if (result != FAT_RESERVE_CREATED) {
            return result;
        }
    }
    uint32_t length = size > where->length ? size : where->length;
    if (fat_size_clusters(volume, length) < tail.count) {
        length = ((tail.count - 1) << volume->cluster_shift) * FAT_SECTOR_SIZE + 1;
    }
    FatParentDir update = {.file.first_cluster = where->first_cluster,
                           .file.contiguous = where->contiguous && !append,
                           .container = *parent,
                           .entry_slot = where->index,
                           .entry_count = where->count};
    return update_entry_lengths(volume, &update, length, size) ? FAT_RESERVE_CREATED
                                                               : FAT_RESERVE_FAILED;
}

static uint32_t stored_length(const FatVolume *volume, const FatNewEntry *entry)
{
    return entry->directory ? (uint32_t)FAT_SECTOR_SIZE << volume->cluster_shift : entry->size;
}

bool exfat_valid_old_entry(FatVolume *volume, FatFile *parent, const FatEntryLocation *where)
{
    volume->read_error = false;
    if (!exfat_valid_entry_checksum(volume, parent, where) || where->valid_length > where->length) {
        return false;
    }
    if (where->length == 0) {
        return where->first_cluster == 0;
    }
    if (where->first_cluster < FIRST_CLUSTER ||
        where->first_cluster - FIRST_CLUSTER >= volume->cluster_count) {
        return false;
    }
    FatFile bitmap;
    FatFile old = {.first_cluster = where->first_cluster,
                   .size = where->length,
                   .contiguous = where->contiguous};
    return exfat_find_bitmap(volume, &bitmap) && exfat_clusters_allocated(volume, &bitmap, &old);
}

__attribute__((noinline)) FatReserveResult exfat_create_entry(FatVolume *volume,
                                                              FatParentDir *parent,
                                                              const FatNewEntry *entry,
                                                              FatCreatedEntry *created)
{
    FatFile bitmap;
    FatSlotSearch slot = {.slot = 0};
    uint32_t clusters = entry->staged != NULL ? 0 : fat_new_cluster_count(volume, entry);
    uint32_t count = set_entry_count(entry);
    if (!exfat_find_bitmap(volume, &bitmap)) {
        return FAT_RESERVE_FAILED;
    }
    FatReserveResult result = fat_find_free_entries(volume, &parent->file, count, &slot);
    if (result == FAT_RESERVE_CREATED && slot.needs_grow) {
        result = has_free_clusters(volume, &bitmap, clusters + 1);
        if (result == FAT_RESERVE_CREATED) {
            result = grow_directory(volume, parent, &bitmap, slot.existing_entries);
        }
    }
    uint32_t length = stored_length(volume, entry);
    created->file = entry->staged != NULL
                        ? *entry->staged
                        : (FatFile){.size = length, .directory = entry->directory};
    if (result == FAT_RESERVE_CREATED && entry->staged == NULL) {
        result = allocate_clusters(volume, &bitmap, clusters, &created->file);
    }
    if (result != FAT_RESERVE_CREATED) {
        return result;
    }
    created->slot = slot.slot;
    created->count = count;
    uint8_t entries[MAXIMUM_SET_ENTRIES * ENTRY_SIZE];
    build_set(entries, entry, &created->file, length);
    bool ready = entry->staged != NULL ? true : fat_prepare_contents(volume, &created->file, entry);
    if (!ready || !fat_terminate_directory(volume, &parent->file, &slot, count) ||
        !write_secondary_entries(volume, &parent->file, slot.slot, entries, count)) {
        if (entry->staged == NULL && ready) {
            (void)exfat_release_clusters(volume, &created->file);
        }
        return FAT_RESERVE_FAILED;
    }
    if (!fat_write_entry(volume, &parent->file, slot.slot, entries)) {
        if (entry->staged != NULL) {
            entry->staged->first_cluster = 0;
        }
        return FAT_RESERVE_FAILED;
    }
    return FAT_RESERVE_CREATED;
}

__attribute__((noinline)) FatReserveResult exfat_replace_entry(FatVolume *volume, FatFile *parent,
                                                               const FatEntryLocation *where,
                                                               const FatNewEntry *entry)
{
    if (where->index % ENTRIES_PER_SECTOR == ENTRIES_PER_SECTOR - 1) {
        return FAT_RESERVE_EXISTS;
    }
    FatFile old = {.first_cluster = where->first_cluster,
                   .size = where->length,
                   .contiguous = where->contiguous};
    if (entry->staged != NULL) {
        FatOverlap overlap = exfat_files_overlap(volume, &old, entry->staged);
        if (overlap == FAT_OVERLAP_YES) {
            entry->staged->first_cluster = 0;
            return FAT_RESERVE_FAILED;
        }
        if (overlap == FAT_OVERLAP_ERROR) {
            return FAT_RESERVE_UNAVAILABLE;
        }
    }
    uint8_t old_entries[2 * ENTRY_SIZE];
    if (!exfat_valid_old_entry(volume, parent, where) ||
        !copy_entry(volume, parent, where->index, old_entries) ||
        !copy_entry(volume, parent, where->index + 1, old_entries + ENTRY_SIZE)) {
        return entry->staged != NULL && volume->read_error ? FAT_RESERVE_UNAVAILABLE
                                                           : FAT_RESERVE_FAILED;
    }
    FatFile fresh;
    FatReserveResult result = fat_prepare_file(volume, entry, &fresh);
    if (result != FAT_RESERVE_CREATED) {
        return result;
    }
    if (entry->staged == NULL && exfat_files_overlap(volume, &old, &fresh) != FAT_OVERLAP_NONE) {
        return FAT_RESERVE_FAILED;
    }
    FatParentDir update = {.file = fresh,
                           .container = *parent,
                           .entry_slot = where->index,
                           .entry_count = where->count};
    if (!update_entry_lengths(volume, &update, entry->size, entry->size)) {
        fat_invalidate_cache(volume);
        uint8_t current[2 * ENTRY_SIZE];
        if (copy_entry(volume, parent, where->index, current) &&
            copy_entry(volume, parent, where->index + 1, current + ENTRY_SIZE) &&
            __builtin_memcmp(current, old_entries, sizeof old_entries) == 0) {
            if (entry->staged == NULL) {
                (void)exfat_release_clusters(volume, &fresh);
            }
        } else if (entry->staged != NULL) {
            entry->staged->first_cluster = 0;
        }
        return FAT_RESERVE_FAILED;
    }
    (void)exfat_release_clusters(volume, &old);
    return FAT_RESERVE_CREATED;
}
