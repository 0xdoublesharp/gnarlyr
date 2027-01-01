#include "fat_create.h"

#include "core/bytes.h"
#include "fat_layout.h"

#define FAT32_ENTRY_MASK 0x0FFFFFFFu
#define FAT32_END_OF_CHAIN 0x0FFFFFFFu

enum {
    FIRST_CLUSTER = 2,
    FAT16_END_OF_CHAIN = 0xFFFF,
    ENTRY_SIZE = 32,
    ENTRIES_PER_SECTOR = FAT_SECTOR_SIZE / ENTRY_SIZE,
    ENTRY_END = 0x00,
    ENTRY_DELETED = 0xE5,
    ATTRIBUTES = 11,
    ATTRIBUTE_DIRECTORY = 0x10,
    ATTRIBUTE_ARCHIVE = 0x20,
    ATTRIBUTE_LONG_NAME = 0x0F,
    CASE_FLAGS = 12,
    SHORT_NAME_LENGTH = FAT_SHORT_NAME_LENGTH,
    LONG_NAME_LAST = 0x40,
    CHARACTERS_PER_LONG_ENTRY = 13,
    LONG_ENTRY_CHECKSUM = 13,
    READ_AHEAD_SECTORS = 8
};

static const uint8_t LONG_NAME_OFFSETS[CHARACTERS_PER_LONG_ENTRY] = {1,  3,  5,  7,  9,  14, 16,
                                                                     18, 20, 22, 24, 28, 30};

static uint32_t entries_per_fat_sector(const FatVolume *volume)
{
    return volume->type == FAT_TYPE_16 ? FAT_SECTOR_SIZE / 2 : FAT_SECTOR_SIZE / 4;
}

static uint32_t entry_at(const FatVolume *volume, const uint8_t *sector, uint32_t within)
{
    if (volume->type == FAT_TYPE_16) {
        return bytes_le16(sector + within * 2);
    }
    return bytes_le32(sector + within * 4) & FAT32_ENTRY_MASK;
}

static bool read_fat_sectors(FatVolume *volume, uint32_t sector_index)
{
    uint32_t left = volume->fat_sectors - sector_index;
    uint32_t count = left < READ_AHEAD_SECTORS ? left : READ_AHEAD_SECTORS;
    return fat_read_run(volume, volume->fat_start + sector_index, count);
}

static FatReserveResult scan_free_run(FatVolume *volume, uint32_t needed, uint32_t from,
                                      uint32_t to, uint32_t *first)
{
    uint32_t per_sector = entries_per_fat_sector(volume);
    uint32_t run = 0;
    const uint8_t *sector = NULL;
    for (uint32_t cluster = from; cluster < to; cluster++) {
        uint32_t within = cluster % per_sector;
        if (cluster == from || within == 0) {
            if (!read_fat_sectors(volume, cluster / per_sector)) {
                return FAT_RESERVE_FAILED;
            }
            sector = fat_cached_sector(volume);
        }
        run = entry_at(volume, sector, within) == 0 ? run + 1 : 0;
        if (run == needed) {
            *first = cluster + 1 - needed;
            return FAT_RESERVE_CREATED;
        }
    }
    return FAT_RESERVE_NO_SPACE;
}

static FatReserveResult find_free_run(FatVolume *volume, uint32_t needed, uint32_t *first)
{
    uint32_t end = volume->cluster_count + FIRST_CLUSTER;
    if (volume->allocation_hint == 0) {
        volume->allocation_hint = fat_info_next_free(volume);
    }
    uint32_t start = volume->allocation_hint;
    FatReserveResult result = scan_free_run(volume, needed, start, end, first);
    if (result != FAT_RESERVE_NO_SPACE || start == FIRST_CLUSTER) {
        return result;
    }
    uint32_t overlap = start + needed - 1;
    return scan_free_run(volume, needed, FIRST_CLUSTER, overlap < end ? overlap : end, first);
}

typedef struct FragChain {
    uint32_t first;
    uint32_t prev;
    uint32_t remaining;
} FragChain;

static uint32_t end_of_chain_value(const FatVolume *volume)
{
    return volume->type == FAT_TYPE_16 ? FAT16_END_OF_CHAIN : FAT32_END_OF_CHAIN;
}

static FatReserveResult has_free_clusters(FatVolume *volume, uint32_t needed)
{
    uint32_t per_sector = entries_per_fat_sector(volume);
    uint32_t end = volume->cluster_count + FIRST_CLUSTER;
    uint32_t found = 0;
    for (uint32_t cluster = FIRST_CLUSTER; cluster < end; cluster++) {
        if ((cluster == FIRST_CLUSTER || cluster % per_sector == 0) &&
            !read_fat_sectors(volume, cluster / per_sector)) {
            return FAT_RESERVE_FAILED;
        }
        if (entry_at(volume, fat_cached_sector(volume), cluster % per_sector) == 0) {
            found++;
            if (found == needed) {
                return FAT_RESERVE_CREATED;
            }
        }
    }
    return FAT_RESERVE_NO_SPACE;
}

static uint32_t first_free_in_sector(const FatVolume *volume, const uint8_t *sector, uint32_t from,
                                     uint32_t limit)
{
    uint32_t per_sector = entries_per_fat_sector(volume);
    for (uint32_t cluster = from; cluster < limit; cluster++) {
        if (entry_at(volume, sector, cluster % per_sector) == 0) {
            return cluster;
        }
    }
    return 0;
}

static bool claim_sector_entries(FatVolume *volume, uint32_t start, uint32_t limit,
                                 FragChain *chain)
{
    uint32_t per_sector = entries_per_fat_sector(volume);
    uint32_t sector_index = start / per_sector;
    uint8_t *sector = fat_sector_for_update(volume, volume->fat_start + sector_index);
    if (sector == NULL) {
        return false;
    }
    uint32_t local_prev = 0;
    bool dirty = false;
    for (uint32_t cluster = start; cluster < limit && chain->remaining > 0; cluster++) {
        if (entry_at(volume, sector, cluster % per_sector) != 0) {
            continue;
        }
        if (chain->first == 0) {
            chain->first = cluster;
        }
        if (local_prev != 0) {
            fat_set_table_entry(volume, sector, local_prev % per_sector, cluster);
            dirty = true;
        }
        local_prev = cluster;
        chain->remaining--;
        if (chain->remaining == 0) {
            fat_set_table_entry(volume, sector, cluster % per_sector, end_of_chain_value(volume));
            dirty = true;
        }
    }
    chain->prev = local_prev;
    return !dirty || fat_write_fat_copies(volume, sector_index);
}

static uint32_t long_entry_count(const FatNewEntry *entry, const FatShortName *name)
{
    return name->needs_long_name ? ((uint32_t)entry->length + CHARACTERS_PER_LONG_ENTRY - 1) /
                                       CHARACTERS_PER_LONG_ENTRY
                                 : 0;
}

static uint16_t new_date(void)
{
    return (uint16_t)((FAT_NEW_DATE_YEAR - 1980) << 9 | FAT_NEW_DATE_MONTH << 5 | FAT_NEW_DATE_DAY);
}

static void fill_long_entry(uint8_t *out, const FatNewEntry *entry, uint32_t ordinal,
                            uint8_t checksum)
{
    __builtin_memset(out, 0, ENTRY_SIZE);
    uint32_t count =
        ((uint32_t)entry->length + CHARACTERS_PER_LONG_ENTRY - 1) / CHARACTERS_PER_LONG_ENTRY;
    out[0] = (uint8_t)(ordinal | (ordinal == count ? LONG_NAME_LAST : 0));
    out[ATTRIBUTES] = ATTRIBUTE_LONG_NAME;
    out[LONG_ENTRY_CHECKSUM] = checksum;
    for (uint32_t slot = 0; slot < CHARACTERS_PER_LONG_ENTRY; slot++) {
        size_t position = (ordinal - 1) * CHARACTERS_PER_LONG_ENTRY + slot;
        uint32_t unit = position < entry->length    ? (uint8_t)entry->name[position]
                        : position == entry->length ? 0x0000
                                                    : 0xFFFF;
        bytes_put_le16(out + LONG_NAME_OFFSETS[slot], unit);
    }
}

static void fill_short_entry(uint8_t *out, const uint8_t *name, uint8_t case_flags,
                             const FatFile *file)
{
    __builtin_memset(out, 0, ENTRY_SIZE);
    for (int index = 0; index < SHORT_NAME_LENGTH; index++) {
        out[index] = name[index];
    }
    out[ATTRIBUTES] = file->directory ? ATTRIBUTE_DIRECTORY : ATTRIBUTE_ARCHIVE;
    out[CASE_FLAGS] = case_flags;
    bytes_put_le16(out + 16, new_date());
    bytes_put_le16(out + 18, new_date());
    bytes_put_le16(out + 20, file->first_cluster >> 16);
    bytes_put_le16(out + 24, new_date());
    bytes_put_le16(out + 26, file->first_cluster);
    bytes_put_le32(out + 28, file->directory ? 0 : file->size);
}

static bool write_long_entries(FatVolume *volume, FatFile *parent, uint32_t first,
                               const FatNewEntry *entry, const FatShortName *name)
{
    uint32_t long_entries = long_entry_count(entry, name);
    uint8_t checksum = fat_short_name_checksum(name->bytes);
    uint8_t bytes[ENTRY_SIZE];
    for (uint32_t index = 0; index < long_entries; index++) {
        fill_long_entry(bytes, entry, long_entries - index, checksum);
        if (!fat_write_entry(volume, parent, first + index, bytes)) {
            return false;
        }
    }
    return true;
}

static uint32_t parent_cluster(const FatVolume *volume, const FatFile *parent)
{
    bool root = parent->first_cluster == 0 ||
                (volume->type == FAT_TYPE_32 && parent->first_cluster == volume->root_cluster);
    return root ? 0 : parent->first_cluster;
}

static bool write_dot_entries(FatVolume *volume, const FatFile *created, uint32_t parent)
{
    static const uint8_t DOT[SHORT_NAME_LENGTH] = {'.', ' ', ' ', ' ', ' ', ' ',
                                                   ' ', ' ', ' ', ' ', ' '};
    static const uint8_t DOT_DOT[SHORT_NAME_LENGTH] = {'.', '.', ' ', ' ', ' ', ' ',
                                                       ' ', ' ', ' ', ' ', ' '};
    uint8_t bytes[2 * ENTRY_SIZE];
    FatFile up = {.first_cluster = parent, .directory = true};
    fill_short_entry(bytes, DOT, 0, created);
    fill_short_entry(bytes + ENTRY_SIZE, DOT_DOT, 0, &up);
    return fat_update_bytes(volume, fat_cluster_lba(volume, created->first_cluster), 0, bytes,
                            sizeof bytes);
}

static bool write_contents(FatVolume *volume, const FatNewEntry *entry, FatFile *created,
                           const FatFile *parent)
{
    if (!fat_prepare_contents(volume, created, entry)) {
        return false;
    }
    return !entry->directory || write_dot_entries(volume, created, parent_cluster(volume, parent));
}

static void remember_allocation(FatVolume *volume, uint32_t first, uint32_t clusters)
{
    uint32_t next = first + clusters;
    volume->allocation_hint = next < volume->cluster_count + FIRST_CLUSTER ? next : FIRST_CLUSTER;
}

static bool allocate_fragmented(FatVolume *volume, uint32_t clusters, uint32_t *first)
{
    uint32_t per_sector = entries_per_fat_sector(volume);
    uint32_t end = volume->cluster_count + FIRST_CLUSTER;
    FragChain chain = {.remaining = clusters};
    for (uint32_t sector_index = 0; sector_index < volume->fat_sectors && chain.remaining > 0;
         sector_index++) {
        uint32_t from = sector_index == 0 ? FIRST_CLUSTER : sector_index * per_sector;
        uint32_t limit = (sector_index + 1) * per_sector;
        limit = limit < end ? limit : end;
        if (from >= limit) {
            break;
        }
        if (!read_fat_sectors(volume, sector_index)) {
            return false;
        }
        uint32_t start = first_free_in_sector(volume, fat_cached_sector(volume), from, limit);
        if (start == 0) {
            continue;
        }
        if (chain.prev != 0 && !fat_write_chain_run(volume, chain.prev, 1, start)) {
            return false;
        }
        if (!claim_sector_entries(volume, start, limit, &chain)) {
            return false;
        }
    }
    volume->fat_sector_valid = false;
    if (chain.remaining != 0) {
        return false;
    }
    *first = chain.first;
    remember_allocation(volume, chain.prev, 1);
    (void)fat_info_record(volume, volume->allocation_hint, clusters, false);
    return true;
}

static FatReserveResult grow_directory(FatVolume *volume, FatFile *parent,
                                       uint32_t existing_entries)
{
    uint32_t count = (existing_entries >> volume->cluster_shift) / ENTRIES_PER_SECTOR;
    uint32_t last = 0;
    if (!fat_last_linked_cluster(volume, parent->first_cluster, count, &last)) {
        return FAT_RESERVE_FAILED;
    }
    uint32_t added = 0;
    FatReserveResult result = find_free_run(volume, 1, &added);
    if (result != FAT_RESERVE_CREATED) {
        return result;
    }
    bool ok =
        fat_clear_sectors(volume, fat_cluster_lba(volume, added), 1u << volume->cluster_shift) &&
        fat_write_chain_run(volume, added, 1, end_of_chain_value(volume)) &&
        fat_write_chain_run(volume, last, 1, added);
    volume->fat_sector_valid = false;
    if (!ok) {
        return FAT_RESERVE_FAILED;
    }
    remember_allocation(volume, added, 1);
    (void)fat_info_record(volume, volume->allocation_hint, 1, false);
    parent->cursor_index = 0;
    parent->cursor_cluster = 0;
    return FAT_RESERVE_CREATED;
}

FatReserveResult fat_allocate_clusters(FatVolume *volume, uint32_t clusters, uint32_t *first)
{
    FatReserveResult result = find_free_run(volume, clusters, first);
    if (result == FAT_RESERVE_CREATED) {
        remember_allocation(volume, *first, clusters);
        if (!fat_write_chain_run(volume, *first, clusters, end_of_chain_value(volume))) {
            return FAT_RESERVE_FAILED;
        }
        (void)fat_info_record(volume, volume->allocation_hint, clusters, false);
        return FAT_RESERVE_CREATED;
    }
    if (result != FAT_RESERVE_NO_SPACE || clusters <= 1) {
        return result;
    }
    result = has_free_clusters(volume, clusters);
    if (result != FAT_RESERVE_CREATED) {
        return result;
    }
    return allocate_fragmented(volume, clusters, first) ? FAT_RESERVE_CREATED : FAT_RESERVE_FAILED;
}

__attribute__((noinline)) FatReserveResult fat_grow_entry(FatVolume *volume, FatFile *parent,
                                                          const FatEntryLocation *where,
                                                          uint32_t size)
{
    FatTail tail;
    if (!fat_find_tail(volume, where, &tail)) {
        return FAT_RESERVE_FAILED;
    }
    uint32_t needed = fat_size_clusters(volume, size);
    if (needed > tail.count) {
        uint32_t first = 0;
        FatReserveResult result = fat_allocate_clusters(volume, needed - tail.count, &first);
        if (result != FAT_RESERVE_CREATED) {
            return result;
        }
        if (!fat_write_chain_run(volume, tail.last, 1, first)) {
            (void)fat_write_chain_run(volume, tail.last, 1, end_of_chain_value(volume));
            return FAT_RESERVE_FAILED;
        }
    }
    uint32_t lba = 0;
    uint32_t offset = (where->index + where->count - 1) * ENTRY_SIZE + 28;
    uint8_t length[4];
    bytes_put_le32(length, size);
    bool written = fat_file_sector(volume, parent, offset / FAT_SECTOR_SIZE, &lba) &&
                   fat_update_bytes(volume, lba, offset % FAT_SECTOR_SIZE, length, sizeof length);
    return written ? FAT_RESERVE_CREATED : FAT_RESERVE_FAILED;
}

__attribute__((noinline)) FatReserveResult fat_create_entry(FatVolume *volume, FatFile *parent,
                                                            const FatNewEntry *entry,
                                                            FatCreatedEntry *created)
{
    FatShortName name;
    FatSlotSearch slot = {.slot = 0};
    uint32_t first = entry->staged != NULL ? entry->staged->first_cluster : 0;
    uint32_t clusters = entry->staged != NULL ? 0 : fat_new_cluster_count(volume, entry);
    uint32_t entry_count = 0;
    FatReserveResult result = fat_choose_short_name(volume, parent, entry, &name);
    if (result == FAT_RESERVE_CREATED) {
        entry_count = long_entry_count(entry, &name) + 1;
        result = fat_find_free_entries(volume, parent, entry_count, &slot);
    }
    if (result == FAT_RESERVE_CREATED && slot.needs_grow) {
        result = has_free_clusters(volume, clusters + 1);
        if (result == FAT_RESERVE_CREATED) {
            result = grow_directory(volume, parent, slot.existing_entries);
        }
    }
    if (result == FAT_RESERVE_CREATED && entry->staged == NULL) {
        result = fat_allocate_clusters(volume, clusters, &first);
    }
    if (result != FAT_RESERVE_CREATED) {
        return result;
    }
    created->file = entry->staged != NULL
                        ? *entry->staged
                        : (FatFile){.first_cluster = first,
                                    .size = entry->directory ? UINT32_MAX : entry->size,
                                    .directory = entry->directory};
    created->slot = slot.slot;
    created->count = entry_count;
    bool ready =
        entry->staged != NULL ? true : write_contents(volume, entry, &created->file, parent);
    if (!ready || !fat_terminate_directory(volume, parent, &slot, entry_count) ||
        !write_long_entries(volume, parent, slot.slot, entry, &name)) {
        if (entry->staged == NULL && ready) {
            (void)fat_release_clusters(volume, &created->file);
        }
        return FAT_RESERVE_FAILED;
    }
    uint8_t short_entry[ENTRY_SIZE];
    fill_short_entry(short_entry, name.bytes, name.case_flags, &created->file);
    if (!fat_write_entry(volume, parent, slot.slot + entry_count - 1, short_entry)) {
        if (entry->staged != NULL) {
            entry->staged->first_cluster = 0;
        }
        return FAT_RESERVE_FAILED;
    }
    return FAT_RESERVE_CREATED;
}

static bool fat_exact_tail(FatVolume *volume, uint32_t first, uint32_t size, uint32_t *last)
{
    volume->read_error = false;
    if (size == 0) {
        *last = 0;
        return first == 0;
    }
    uint32_t expected = fat_size_clusters(volume, size);
    if (expected > volume->cluster_count || first < FIRST_CLUSTER ||
        first - FIRST_CLUSTER >= volume->cluster_count) {
        return false;
    }
    uint32_t eoc = volume->type == FAT_TYPE_32 ? 0x0FFFFFF8u : 0xFFF8u;
    uint32_t cluster = first;
    for (uint32_t count = 1; count <= expected; count++) {
        uint32_t next = 0;
        if (!fat_next_cluster(volume, cluster, &next)) {
            if (volume->read_error || next < eoc || count != expected) {
                return false;
            }
            *last = cluster;
            return true;
        }
        if (count == expected) {
            return false;
        }
        cluster = next;
    }
    return false;
}

static FatOverlap fat_chain_tail(FatVolume *volume, const FatFile *file, uint32_t *last)
{
    if (!fat_exact_tail(volume, file->first_cluster, file->size, last)) {
        return volume->read_error ? FAT_OVERLAP_ERROR : FAT_OVERLAP_YES;
    }
    return FAT_OVERLAP_NONE;
}

/* Two valid acyclic EOC-terminated FAT chains share a cluster iff they share their terminal
 * cluster. */
static FatOverlap fat_files_overlap(FatVolume *volume, const FatFile *first, const FatFile *second)
{
    if (first->size == 0 || second->size == 0) {
        return FAT_OVERLAP_NONE;
    }
    uint32_t first_last = 0;
    uint32_t second_last = 0;
    FatOverlap result = fat_chain_tail(volume, first, &first_last);
    if (result != FAT_OVERLAP_NONE) {
        return result;
    }
    result = fat_chain_tail(volume, second, &second_last);
    if (result != FAT_OVERLAP_NONE) {
        return result;
    }
    return first_last == second_last ? FAT_OVERLAP_YES : FAT_OVERLAP_NONE;
}

bool fat_valid_old_entry(FatVolume *volume, const FatEntryLocation *where)
{
    uint32_t last = 0;
    return fat_exact_tail(volume, where->first_cluster, where->length, &last);
}

__attribute__((noinline)) FatReserveResult fat_replace_entry(FatVolume *volume, FatFile *parent,
                                                             const FatEntryLocation *where,
                                                             const FatNewEntry *entry)
{
    FatFile old = {.first_cluster = where->first_cluster,
                   .size = where->length,
                   .contiguous = where->contiguous};
    if (entry->staged != NULL) {
        FatOverlap overlap = fat_files_overlap(volume, &old, entry->staged);
        if (overlap == FAT_OVERLAP_YES) {
            entry->staged->first_cluster = 0;
            return FAT_RESERVE_FAILED;
        }
        if (overlap == FAT_OVERLAP_ERROR) {
            return FAT_RESERVE_UNAVAILABLE;
        }
    }
    if (!fat_valid_old_entry(volume, where)) {
        return entry->staged != NULL && volume->read_error ? FAT_RESERVE_UNAVAILABLE
                                                           : FAT_RESERVE_FAILED;
    }
    FatFile fresh;
    FatReserveResult result = fat_prepare_file(volume, entry, &fresh);
    if (result != FAT_RESERVE_CREATED) {
        return result;
    }
    if (entry->staged == NULL && fat_files_overlap(volume, &old, &fresh) != FAT_OVERLAP_NONE) {
        return FAT_RESERVE_FAILED;
    }
    uint32_t slot = where->index + where->count - 1;
    const uint8_t *existing = fat_read_entry(volume, parent, slot);
    if (existing == NULL) {
        if (entry->staged == NULL) {
            (void)fat_release_clusters(volume, &fresh);
        }
        return entry->staged != NULL && volume->read_error ? FAT_RESERVE_UNAVAILABLE
                                                           : FAT_RESERVE_FAILED;
    }
    uint8_t old_sfn[ENTRY_SIZE];
    uint8_t sfn[ENTRY_SIZE];
    __builtin_memcpy(old_sfn, existing, sizeof old_sfn);
    __builtin_memcpy(sfn, existing, sizeof sfn);
    if (volume->type == FAT_TYPE_32) {
        bytes_put_le16(sfn + 20, (uint16_t)(fresh.first_cluster >> 16));
    }
    bytes_put_le16(sfn + 26, (uint16_t)fresh.first_cluster);
    bytes_put_le32(sfn + 28, entry->size);
    if (!fat_write_entry(volume, parent, slot, sfn)) {
        fat_invalidate_cache(volume);
        const uint8_t *current = fat_read_entry(volume, parent, slot);
        if (current != NULL && __builtin_memcmp(current, old_sfn, sizeof old_sfn) == 0) {
            if (entry->staged == NULL) {
                (void)fat_release_clusters(volume, &fresh);
            }
        } else if (entry->staged != NULL) {
            entry->staged->first_cluster = 0;
        }
        return FAT_RESERVE_FAILED;
    }
    (void)fat_release_clusters(volume, &old);
    return FAT_RESERVE_CREATED;
}
