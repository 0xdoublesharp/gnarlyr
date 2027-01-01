#include "device/fat.h"

#include "core/bytes.h"
#include "fat_create.h"
#include "fat_layout.h"

#define FAT32_ENTRY_MASK 0x0FFFFFFFu

enum {
    ENTRY_SIZE = 32,
    DIRECTORY_ENTRIES_PER_SECTOR = FAT_SECTOR_SIZE / ENTRY_SIZE,
    PREPARE_BATCH_BYTES = 4 * FAT_SECTOR_SIZE,
    FAT_DIRECTORY_LIMIT = 65536,
    EXFAT_DIRECTORY_LIMIT = 0x100000,
    ENTRY_DELETED = 0xE5,
    ENTRY_IN_USE = 0x80,
    FIRST_CLUSTER = 2,
    FAT16_PER_SECTOR = FAT_SECTOR_SIZE / 2,
    FAT32_PER_SECTOR = FAT_SECTOR_SIZE / 4
};

static const char FORBIDDEN[] = "\"*/:<>?\\|";

static bool name_valid(const char *name, size_t length)
{
    if (length == 0 || length > FAT_RESERVE_NAME_LIMIT || name[length - 1] == '.' ||
        name[length - 1] == ' ') {
        return false;
    }
    for (size_t index = 0; index < length; index++) {
        char c = name[index];
        if (c < 0x20 || c > 0x7E) {
            return false;
        }
        for (const char *bad = FORBIDDEN; *bad != '\0'; bad++) {
            if (c == *bad) {
                return false;
            }
        }
    }
    return true;
}

__attribute__((noinline)) uint8_t fat_upper_ascii(char character)
{
    return (uint8_t)(character >= 'a' && character <= 'z' ? character - 'a' + 'A' : character);
}

__attribute__((noinline)) bool fat_write_entry(FatVolume *volume, FatFile *parent, uint32_t index,
                                               const uint8_t *entry)
{
    fat_cache_assert_idle(volume);
    uint32_t lba = 0;
    uint32_t offset = index * ENTRY_SIZE;
    return fat_file_sector(volume, parent, offset / FAT_SECTOR_SIZE, &lba) &&
           fat_update_bytes(volume, lba, offset % FAT_SECTOR_SIZE, entry, ENTRY_SIZE);
}

uint32_t fat_size_clusters(const FatVolume *volume, uint32_t size)
{
    return ((size - 1u) >> volume->cluster_shift) / FAT_SECTOR_SIZE + 1u;
}

uint32_t fat_new_cluster_count(const FatVolume *volume, const FatNewEntry *entry)
{
    return entry->directory ? 1u : fat_size_clusters(volume, entry->size);
}

static bool release_clusters(FatVolume *volume, const FatFile *file)
{
#ifdef FAT_RESERVE_EXFAT_ONLY
    return exfat_release_clusters(volume, file);
#else
    return fat_release_clusters(volume, file);
#endif
}

__attribute__((noinline)) bool fat_write_fat_copies(FatVolume *volume, uint32_t sector_index)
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

bool fat_clear_sectors(FatVolume *volume, uint32_t lba, uint32_t count)
{
    fat_lend_window(volume, NULL, 0);
    fat_invalidate_cache(volume);
    if (count == 0) {
        return true;
    }
    fat_cache_begin_scratch(volume);
    uint32_t limit = count < FAT_CACHE_SECTORS ? count : FAT_CACHE_SECTORS;
    __builtin_memset(volume->cache, 0, limit * FAT_SECTOR_SIZE);
    bool ok = true;
    for (uint32_t batch; count > 0 && ok; lba += batch, count -= batch) {
        batch = count < limit ? count : limit;
        ok = volume->device.write(volume->device.context, lba, batch, volume->cache);
    }
    fat_cache_end_scratch(volume);
    return ok;
}

void fat_set_table_entry(const FatVolume *volume, uint8_t *sector, uint32_t within, uint32_t value)
{
    if (volume->type == FAT_TYPE_16) {
        bytes_put_le16(sector + within * 2, value);
        return;
    }
    if (volume->type == FAT_TYPE_32) {
        value |= bytes_le32(sector + within * 4) & ~FAT32_ENTRY_MASK;
    }
    bytes_put_le32(sector + within * 4, value);
}

__attribute__((noinline)) bool fat_write_chain_run(FatVolume *volume, uint32_t first,
                                                   uint32_t count, uint32_t last_value)
{
    if (first < FIRST_CLUSTER || count == 0 || count > volume->cluster_count ||
        first - FIRST_CLUSTER > volume->cluster_count - count) {
        return false;
    }
    uint32_t per_sector = volume->type == FAT_TYPE_16 ? FAT16_PER_SECTOR : FAT32_PER_SECTOR;
    uint32_t last = first + count - 1;
    uint32_t cluster = first;
    while (cluster <= last) {
        uint32_t sector_index = cluster / per_sector;
        uint8_t *sector = sector_index < volume->fat_sectors
                              ? fat_sector_for_update(volume, volume->fat_start + sector_index)
                              : NULL;
        if (sector == NULL) {
            return false;
        }
        do {
            fat_set_table_entry(volume, sector, cluster % per_sector,
                                cluster < last ? cluster + 1 : last_value);
            cluster++;
        } while (cluster <= last && cluster % per_sector != 0);
        if (!fat_write_fat_copies(volume, sector_index)) {
            return false;
        }
    }
    volume->fat_sector_valid = false;
    return true;
}

__attribute__((noinline)) bool fat_find_tail(FatVolume *volume, const FatEntryLocation *where,
                                             FatTail *tail)
{
    uint32_t clusters = fat_size_clusters(volume, where->length);
    uint32_t first = where->first_cluster;
    if (first < 2 || first - 2 >= volume->cluster_count) {
        return false;
    }
    if (where->contiguous) {
        *tail = (FatTail){.last = first + clusters - 1, .count = clusters};
        return clusters <= volume->cluster_count - (first - 2);
    }
    uint32_t cluster = first;
    uint32_t eoc = volume->type == FAT_TYPE_EXFAT ? 0xFFFFFFFFu
                   : volume->type == FAT_TYPE_32  ? 0x0FFFFFF8u
                                                  : 0xFFF8u;
    for (uint32_t count = 1; count <= volume->cluster_count; count++) {
        uint32_t next = 0;
        if (!fat_next_cluster(volume, cluster, &next)) {
            *tail = (FatTail){.last = cluster, .count = count};
            return next >= eoc && count >= clusters;
        }
        cluster = next;
    }
    return false;
}

bool fat_last_linked_cluster(FatVolume *volume, uint32_t first, uint32_t count, uint32_t *last)
{
    uint32_t cluster = first;
    for (uint32_t step = 1; step < count; step++) {
        if (!fat_next_cluster(volume, cluster, &cluster)) {
            return false;
        }
    }
    uint32_t next = 0;
    if (fat_next_cluster(volume, cluster, &next) || !volume->fat_sector_valid) {
        return false;
    }
    *last = cluster;
    return true;
}

uint32_t fat_new_cleared_sectors(const FatVolume *volume, const FatNewEntry *entry)
{
    if (entry->directory) {
        return 1u << volume->cluster_shift;
    }
    uint32_t cleared =
        entry->size < FAT_RESERVE_CLEARED_BYTES ? entry->size : FAT_RESERVE_CLEARED_BYTES;
    return (cleared + FAT_SECTOR_SIZE - 1) / FAT_SECTOR_SIZE;
}

bool fat_clear_file_sectors(FatVolume *volume, const FatFile *file, uint32_t count)
{
    if (file->contiguous) {
        return fat_clear_sectors(volume, fat_cluster_lba(volume, file->first_cluster), count);
    }
    FatFile cursor = *file;
    cursor.cursor_index = cursor.cursor_cluster = 0;
    for (uint32_t sector = 0, lba = 0, run = 0; sector < count; sector += run) {
        if (!fat_file_sector(volume, &cursor, sector, &lba) ||
            (run = fat_run_length(volume, &cursor, sector, count - sector)) == 0 ||
            !fat_clear_sectors(volume, lba, run)) {
            return false;
        }
    }
    return true;
}

static uint32_t read_source_batch(const FileSource *source, uint8_t *buffer, uint32_t total)
{
    uint32_t filled = 0;
    while (filled < total) {
        uint32_t count = total - filled < FAT_SECTOR_SIZE ? total - filled : FAT_SECTOR_SIZE;
        if (!source->read(source->context, buffer + filled, count)) {
            return 0;
        }
        filled += count;
    }
    return filled;
}

bool fat_prepare_contents(FatVolume *volume, FatFile *file, const FatNewEntry *entry)
{
    const FileSource *source = entry->source;
    if (source == NULL || entry->directory) {
        return fat_clear_file_sectors(volume, file, fat_new_cleared_sectors(volume, entry));
    }
    /* Stage in a local buffer instead of volume->cache: source->read may re-enter FatVolume
     * (e.g. mixtape export reading its source tape) and overwrite volume->cache. */
    uint32_t buffer[PREPARE_BATCH_BYTES / sizeof(uint32_t)];
    for (uint32_t offset = 0; offset < entry->size;) {
        uint32_t left = entry->size - offset;
        uint32_t wanted = left < PREPARE_BATCH_BYTES ? left : PREPARE_BATCH_BYTES;
        fat_cache_assert_idle(volume);
        uint32_t filled = read_source_batch(source, (uint8_t *)buffer, wanted);
        fat_cache_assert_idle(volume);
        if (filled == 0 || !fat_write(volume, file, offset, buffer, filled)) {
            (void)release_clusters(volume, file);
            return false;
        }
        offset += filled;
    }
    return true;
}

static FatReserveResult end_of_directory(const FatVolume *volume, const FatFile *parent,
                                         uint32_t index, uint32_t limit)
{
    uint32_t entries = (uint32_t)DIRECTORY_ENTRIES_PER_SECTOR << volume->cluster_shift;
    if (parent->first_cluster < FIRST_CLUSTER && volume->type != FAT_TYPE_EXFAT) {
        return FAT_RESERVE_NO_SPACE;
    }
    return parent->first_cluster < FIRST_CLUSTER || index == 0 || (index & (entries - 1)) != 0 ||
                   entries > limit - index
               ? FAT_RESERVE_FAILED
               : FAT_RESERVE_CREATED;
}

__attribute__((noinline)) FatReserveResult fat_find_free_entries(FatVolume *volume, FatFile *parent,
                                                                 uint32_t needed,
                                                                 FatSlotSearch *out)
{
    fat_cache_assert_idle(volume);
    uint32_t run = 0;
    bool ended = false;
    bool exfat = volume->type == FAT_TYPE_EXFAT;
    uint32_t limit = exfat ? EXFAT_DIRECTORY_LIMIT : FAT_DIRECTORY_LIMIT;
    for (uint32_t index = 0; index < limit; index++) {
        const uint8_t *entry = fat_read_entry(volume, parent, index);
        if (entry == NULL) {
            if (volume->read_error) {
                return FAT_RESERVE_FAILED;
            }
            *out = (FatSlotSearch){.slot = index - run,
                                   .existing_entries = index,
                                   .needs_grow = true,
                                   .at_end = ended};
            return end_of_directory(volume, parent, index, limit);
        }
        uint8_t marker = entry[0];
        ended |= marker == 0;
        bool free = ended || (exfat ? (marker & ENTRY_IN_USE) == 0 : marker == ENTRY_DELETED);
        run = free ? run + 1 : 0;
        if (run == needed) {
            *out = (FatSlotSearch){.slot = index + 1 - needed, .at_end = ended};
            return FAT_RESERVE_CREATED;
        }
    }
    return FAT_RESERVE_FAILED;
}

bool fat_terminate_directory(FatVolume *volume, FatFile *parent, const FatSlotSearch *slot,
                             uint32_t count)
{
    fat_cache_assert_idle(volume);
    if (!slot->at_end || slot->needs_grow) {
        return true;
    }
    uint32_t after = slot->slot + count;
    const uint8_t *entry = fat_read_entry(volume, parent, after);
    if (entry == NULL || entry[0] == 0) {
        return entry != NULL || !volume->read_error;
    }
    uint8_t end = 0;
    uint32_t offset = after * ENTRY_SIZE;
    uint32_t lba = 0;
    return fat_file_sector(volume, parent, offset / FAT_SECTOR_SIZE, &lba) &&
           fat_update_bytes(volume, lba, offset % FAT_SECTOR_SIZE, &end, 1);
}

static size_t component_length(const char *path)
{
    size_t length = 0;
    for (; path[length] != '\0' && path[length] != '/'; length++) {
    }
    return length;
}

static FatReserveResult create(FatVolume *volume, FatParentDir *parent, const FatNewEntry *entry,
                               FatCreatedEntry *created)
{
    if (!name_valid(entry->name, entry->length)) {
        return FAT_RESERVE_FAILED;
    }
#ifndef FAT_RESERVE_FAT_ONLY
    if (volume->type == FAT_TYPE_EXFAT) {
        return exfat_create_entry(volume, parent, entry, created);
    }
#endif
#ifndef FAT_RESERVE_EXFAT_ONLY
    return fat_create_entry(volume, &parent->file, entry, created);
#else
    return (void)parent, (void)created, FAT_RESERVE_FAILED;
#endif
}

static void descend(FatParentDir *directory, const FatFile *child, uint32_t slot, uint32_t count)
{
    FatFile container = directory->file;
    *directory = (FatParentDir){.file = *child,
                                .container = container,
                                .entry_slot = slot,
                                .entry_count = count,
                                .has_container = true};
    directory->file.cursor_index = directory->file.cursor_cluster = 0;
    directory->container.cursor_index = directory->container.cursor_cluster = 0;
}

static FatReserveResult grow_file(FatVolume *volume, FatFile *directory,
                                  const FatEntryLocation *where, uint32_t size)
{
    if (where->directory || where->length == 0 || where->valid_length > where->length) {
        return FAT_RESERVE_FAILED;
    }
    if (size <= where->valid_length) {
        return FAT_RESERVE_EXISTS;
    }
#ifndef FAT_RESERVE_FAT_ONLY
    if (volume->type == FAT_TYPE_EXFAT) {
        return exfat_grow_entry(volume, directory, where, size);
    }
#endif
#ifndef FAT_RESERVE_EXFAT_ONLY
    return fat_grow_entry(volume, directory, where, size);
#else
    return (void)directory, FAT_RESERVE_FAILED;
#endif
}

__attribute__((noinline)) void fat_invalidate_cache(FatVolume *volume)
{
    volume->cache_count = 0;
    volume->lent_count = 0;
    volume->fat_sector_valid = false;
}

static FatReserveResult stage_alloc(FatVolume *volume, uint32_t size, FatFile *staged)
{
    uint32_t clusters = fat_size_clusters(volume, size);
    *staged = (FatFile){.size = size};
#ifndef FAT_RESERVE_FAT_ONLY
    if (volume->type == FAT_TYPE_EXFAT) {
        return exfat_allocate_clusters(volume, clusters, staged);
    }
#endif
#ifndef FAT_RESERVE_EXFAT_ONLY
    return fat_allocate_clusters(volume, clusters, &staged->first_cluster);
#else
    return (void)clusters, FAT_RESERVE_FAILED;
#endif
}

__attribute__((noinline)) FatReserveResult fat_prepare_file(FatVolume *volume,
                                                            const FatNewEntry *entry, FatFile *out)
{
    if (entry->staged != NULL) {
        *out = *entry->staged;
        return FAT_RESERVE_CREATED;
    }
    FatReserveResult result = stage_alloc(volume, entry->size, out);
    if (result != FAT_RESERVE_CREATED) {
        return result;
    }
    return fat_prepare_contents(volume, out, entry) ? FAT_RESERVE_CREATED : FAT_RESERVE_FAILED;
}

static bool valid_old_entry(FatVolume *volume, FatFile *directory, const FatEntryLocation *where)
{
    (void)directory;
#ifndef FAT_RESERVE_FAT_ONLY
    if (volume->type == FAT_TYPE_EXFAT) {
        return exfat_valid_old_entry(volume, directory, where);
    }
#endif
#ifndef FAT_RESERVE_EXFAT_ONLY
    return fat_valid_old_entry(volume, where);
#else
    return (void)volume, (void)where, false;
#endif
}

static FatReserveResult replace_file(FatVolume *volume, FatFile *directory,
                                     const FatEntryLocation *where, const FatNewEntry *entry,
                                     const FatReserveRequest *request)
{
    if (where->directory) {
        return FAT_RESERVE_FAILED;
    }
    if (request->stage == FAT_STAGE_ALLOC) {
        if (!valid_old_entry(volume, directory, where)) {
            return FAT_RESERVE_FAILED;
        }
#ifndef FAT_RESERVE_FAT_ONLY
        if (volume->type == FAT_TYPE_EXFAT &&
            where->index % DIRECTORY_ENTRIES_PER_SECTOR == DIRECTORY_ENTRIES_PER_SECTOR - 1) {
            return FAT_RESERVE_EXISTS;
        }
#endif
        return stage_alloc(volume, entry->size, request->staged);
    }
#ifndef FAT_RESERVE_FAT_ONLY
    if (volume->type == FAT_TYPE_EXFAT) {
        return exfat_replace_entry(volume, directory, where, entry);
    }
#endif
#ifndef FAT_RESERVE_EXFAT_ONLY
    return fat_replace_entry(volume, directory, where, entry);
#else
    return (void)directory, (void)entry, FAT_RESERVE_FAILED;
#endif
}

static FatReserveResult step(FatVolume *volume, FatParentDir *directory, const FatNewEntry *entry,
                             const FatReserveRequest *request)
{
    FatEntryLocation where = {.count = 0};
    bool last = !entry->directory;
    bool check = request->stage == FAT_STAGE_CHECK;
    if (fat_locate_entry(volume, &directory->file, entry->name, entry->length, &where)) {
        if (last) {
            return check ? (where.directory || valid_old_entry(volume, &directory->file, &where)
                                ? FAT_RESERVE_EXISTS
                                : FAT_RESERVE_FAILED)
                   : request->grow ? grow_file(volume, &directory->file, &where, entry->size)
                   : request->replace
                       ? replace_file(volume, &directory->file, &where, entry, request)
                       : FAT_RESERVE_EXISTS;
        }
        if (!where.directory) {
            return FAT_RESERVE_FAILED;
        }
        descend(directory,
                &(FatFile){.first_cluster = where.first_cluster,
                           .size = where.length,
                           .directory = true,
                           .contiguous = where.contiguous},
                where.index, where.count);
        return FAT_RESERVE_EXISTS;
    }
    if (volume->read_error) {
        return FAT_RESERVE_FAILED;
    }
    if (where.count != 0) {
        return last && (check || (!request->grow && !request->replace)) ? FAT_RESERVE_EXISTS
                                                                        : FAT_RESERVE_FAILED;
    }
    if (check || request->grow || request->stage == FAT_STAGE_ALLOC || (request->replace && last)) {
        return check ? FAT_RESERVE_CREATED : FAT_RESERVE_FAILED;
    }
    FatCreatedEntry created = {.slot = 0};
    FatReserveResult result = create(volume, directory, entry, &created);
    if (result != FAT_RESERVE_CREATED || last) {
        return result;
    }
    descend(directory, &created.file, created.slot, created.count);
    return FAT_RESERVE_EXISTS;
}

FatReserveResult fat_reserve_request(FatVolume *volume, const char *path,
                                     const FatReserveRequest *request)
{
    fat_cache_assert_idle(volume);
    volume->parent_valid = false;
    bool check = request->stage == FAT_STAGE_CHECK;
    if (volume->device.write == NULL && !check) {
        return FAT_RESERVE_FAILED;
    }
#if defined(FAT_RESERVE_FAT_ONLY)
    if (volume->type == FAT_TYPE_EXFAT) {
        return FAT_RESERVE_FAILED;
    }
#elif defined(FAT_RESERVE_EXFAT_ONLY)
    if (volume->type != FAT_TYPE_EXFAT) {
        return FAT_RESERVE_FAILED;
    }
#endif
    if (request->stage == FAT_STAGE_RELEASE) {
        return request->staged != NULL && release_clusters(volume, request->staged)
                   ? FAT_RESERVE_CREATED
                   : FAT_RESERVE_FAILED;
    }
    bool staged_alloc = request->stage == FAT_STAGE_ALLOC;
    bool staged_commit = request->stage == FAT_STAGE_COMMIT;
    if (staged_alloc && !request->replace) {
        return request->size != 0 && request->staged != NULL
                   ? stage_alloc(volume, request->size, request->staged)
                   : FAT_RESERVE_FAILED;
    }
    if (!check &&
        (request->size == 0 || ((staged_alloc || staged_commit) && request->staged == NULL) ||
         (staged_commit && request->grow) ||
         (!staged_commit && !staged_alloc && request->replace &&
          (request->grow || request->source == NULL)) ||
         (request->source != NULL && (request->grow || request->source->read == NULL)))) {
        return FAT_RESERVE_FAILED;
    }
    FatParentDir directory = {.file = fat_root_directory(volume), .has_container = false};
    while (*path == '/') {
        path++;
    }
    FatReserveResult result = FAT_RESERVE_FAILED;
    while (*path != '\0') {
        size_t length = component_length(path);
        const char *rest = path + length;
        while (*rest == '/') {
            rest++;
        }
        bool last = *rest == '\0';
        FatNewEntry entry = {
            path,          length,          !last,
            request->size, request->source, last && staged_commit ? request->staged : NULL};
        result = step(volume, &directory, &entry, request);
        if (!entry.directory || result != FAT_RESERVE_EXISTS) {
            if (entry.directory && !check) {
                result = result == FAT_RESERVE_NO_SPACE ? FAT_RESERVE_NO_SPACE : FAT_RESERVE_FAILED;
            }
            break;
        }
        path = rest;
        result = FAT_RESERVE_FAILED;
    }
    if (staged_commit && result != FAT_RESERVE_CREATED && result != FAT_RESERVE_EXISTS &&
        result != FAT_RESERVE_UNAVAILABLE && request->staged->first_cluster != 0) {
        (void)release_clusters(volume, request->staged);
    }
    return result;
}

FatReserveResult fat_reserve(FatVolume *volume, const char *path, uint32_t size)
{
    return fat_reserve_request(volume, path, &(FatReserveRequest){.size = size});
}
FatReserveResult fat_grow(FatVolume *volume, const char *path, uint32_t size)
{
    return fat_reserve_request(volume, path, &(FatReserveRequest){.size = size, .grow = true});
}
FatReserveResult fat_reserve_source(FatVolume *volume, const char *path, uint32_t size,
                                    const FileSource *source)
{
    return fat_reserve_request(volume, path, &(FatReserveRequest){.size = size, .source = source});
}
