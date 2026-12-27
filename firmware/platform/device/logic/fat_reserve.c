#include "device/fat.h"

#include "core/bytes.h"
#include "fat_create.h"
#include "fat_layout.h"

enum {
    ENTRY_SIZE = 32,
    DIRECTORY_ENTRIES_PER_SECTOR = FAT_SECTOR_SIZE / ENTRY_SIZE,
    PREPARE_BATCH_BYTES = 4 * FAT_SECTOR_SIZE,
    FAT_DIRECTORY_LIMIT = 65536,
    EXFAT_DIRECTORY_LIMIT = 0x100000,
    ENTRY_DELETED = 0xE5,
    ENTRY_IN_USE = 0x80,
    FIRST_CLUSTER = 2
};

static const char FORBIDDEN[] = "\"*/:<>?\\|";

static bool allowed_character(char character)
{
    if (character < 0x20 || character > 0x7E) {
        return false;
    }
    for (const char *forbidden = FORBIDDEN; *forbidden != '\0'; forbidden++) {
        if (character == *forbidden) {
            return false;
        }
    }
    return true;
}

static bool name_valid(const char *name, size_t length)
{
    if (length == 0 || length > FAT_RESERVE_NAME_LIMIT || name[length - 1] == '.' ||
        name[length - 1] == ' ') {
        return false;
    }
    for (size_t index = 0; index < length; index++) {
        if (!allowed_character(name[index])) {
            return false;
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

bool fat_find_tail(FatVolume *volume, const FatEntryLocation *where, FatTail *tail)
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
    cursor.cursor_index = 0;
    cursor.cursor_cluster = 0;
    uint32_t sector = 0;
    while (sector < count) {
        uint32_t lba = 0;
        if (!fat_file_sector(volume, &cursor, sector, &lba)) {
            return false;
        }
        uint32_t run = fat_run_length(volume, &cursor, sector, count - sector);
        if (run == 0 || !fat_clear_sectors(volume, lba, run)) {
            return false;
        }
        sector += run;
    }
    return true;
}

static uint32_t read_source_batch(const FileSource *source, uint8_t *buffer, uint32_t total)
{
    uint32_t filled = 0;
    while (filled < total) {
        uint32_t left = total - filled;
        uint32_t count = left < FAT_SECTOR_SIZE ? left : FAT_SECTOR_SIZE;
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
            (void)fat_release_clusters(volume, file);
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
    if (entry == NULL) {
        return !volume->read_error;
    }
    if (entry[0] == 0) {
        return true;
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
    while (path[length] != '\0' && path[length] != '/') {
        length++;
    }
    return length;
}

static FatReserveResult create(FatVolume *volume, FatParentDir *parent, const FatNewEntry *entry,
                               FatCreatedEntry *created)
{
    if (!name_valid(entry->name, entry->length)) {
        return FAT_RESERVE_FAILED;
    }
    if (volume->type == FAT_TYPE_EXFAT) {
        return exfat_create_entry(volume, parent, entry, created);
    }
    return fat_create_entry(volume, &parent->file, entry, created);
}

static void descend(FatParentDir *directory, const FatFile *child, uint32_t slot, uint32_t count)
{
    FatFile container = directory->file;
    container.cursor_index = 0;
    container.cursor_cluster = 0;
    FatFile next = *child;
    next.cursor_index = 0;
    next.cursor_cluster = 0;
    *directory = (FatParentDir){.file = next,
                                .container = container,
                                .entry_slot = slot,
                                .entry_count = count,
                                .has_container = true};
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
    return volume->type == FAT_TYPE_EXFAT ? exfat_grow_entry(volume, directory, where, size)
                                          : fat_grow_entry(volume, directory, where, size);
}

static FatReserveResult fat_replace_entry(FatVolume *volume, FatFile *parent,
                                          const FatEntryLocation *where, const FatNewEntry *entry)
{
    uint32_t first = 0;
    FatReserveResult result =
        fat_allocate_clusters(volume, fat_size_clusters(volume, entry->size), &first);
    if (result != FAT_RESERVE_CREATED) {
        return result;
    }
    FatFile fresh = {.first_cluster = first, .size = entry->size};
    if (!fat_prepare_contents(volume, &fresh, entry)) {
        return FAT_RESERVE_FAILED;
    }
    uint32_t slot = where->index + where->count - 1;
    const uint8_t *existing = fat_read_entry(volume, parent, slot);
    if (existing == NULL) {
        (void)fat_release_clusters(volume, &fresh);
        return FAT_RESERVE_FAILED;
    }
    uint8_t old_sfn[ENTRY_SIZE];
    uint8_t sfn[ENTRY_SIZE];
    __builtin_memcpy(old_sfn, existing, sizeof old_sfn);
    __builtin_memcpy(sfn, existing, sizeof sfn);
    if (volume->type == FAT_TYPE_32) {
        bytes_put_le16(sfn + 20, (uint16_t)(first >> 16));
    }
    bytes_put_le16(sfn + 26, (uint16_t)first);
    bytes_put_le32(sfn + 28, entry->size);
    if (!fat_write_entry(volume, parent, slot, sfn)) {
        volume->cache_count = 0;
        volume->lent_count = 0;
        volume->fat_sector_valid = false;
        const uint8_t *current = fat_read_entry(volume, parent, slot);
        if (current != NULL && __builtin_memcmp(current, old_sfn, sizeof old_sfn) == 0) {
            (void)fat_release_clusters(volume, &fresh);
        }
        return FAT_RESERVE_FAILED;
    }
    FatFile old = {.first_cluster = where->first_cluster,
                   .size = where->length,
                   .contiguous = where->contiguous};
    (void)fat_release_clusters(volume, &old);
    return FAT_RESERVE_CREATED;
}

static FatReserveResult replace_file(FatVolume *volume, FatFile *directory,
                                     const FatEntryLocation *where, const FatNewEntry *entry)
{
    if (where->directory) {
        return FAT_RESERVE_FAILED;
    }
    return volume->type == FAT_TYPE_EXFAT ? exfat_replace_entry(volume, directory, where, entry)
                                          : fat_replace_entry(volume, directory, where, entry);
}

static FatReserveResult step(FatVolume *volume, FatParentDir *directory, const FatNewEntry *entry,
                             const FatReserveRequest *request)
{
    FatEntryLocation where;
    bool last = !entry->directory;
    if (fat_locate_entry(volume, &directory->file, entry->name, entry->length, &where)) {
        if (last) {
            return request->grow      ? grow_file(volume, &directory->file, &where, entry->size)
                   : request->replace ? replace_file(volume, &directory->file, &where, entry)
                                      : FAT_RESERVE_EXISTS;
        }
        if (!where.directory) {
            return FAT_RESERVE_FAILED;
        }
        FatFile found = {.first_cluster = where.first_cluster,
                         .size = where.length,
                         .directory = true,
                         .contiguous = where.contiguous};
        descend(directory, &found, where.index, where.count);
        return FAT_RESERVE_EXISTS;
    }
    if (volume->read_error || request->grow || (request->replace && last)) {
        return FAT_RESERVE_FAILED;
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
    if (request->size == 0 || volume->device.write == NULL ||
        (request->replace && (request->grow || request->source == NULL)) ||
        (request->source != NULL && (request->grow || request->source->read == NULL))) {
        return FAT_RESERVE_FAILED;
    }
    FatParentDir directory = {.file = fat_root_directory(volume), .has_container = false};
    while (*path == '/') {
        path++;
    }
    while (*path != '\0') {
        size_t length = component_length(path);
        const char *rest = path + length;
        while (*rest == '/') {
            rest++;
        }
        FatNewEntry entry = {path, length, *rest != '\0', request->size, request->source};
        FatReserveResult result = step(volume, &directory, &entry, request);
        if (!entry.directory || result != FAT_RESERVE_EXISTS) {
            return result;
        }
        path = rest;
    }
    return FAT_RESERVE_FAILED;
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
