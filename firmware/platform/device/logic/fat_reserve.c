#include "device/fat.h"

#include "fat_create.h"
#include "fat_layout.h"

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

uint32_t fat_new_cluster_count(const FatVolume *volume, const FatNewEntry *entry)
{
    uint32_t cluster_bytes = (uint32_t)FAT_SECTOR_SIZE << volume->cluster_shift;
    return entry->directory ? 1u : (entry->size - 1u) / cluster_bytes + 1u;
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

static FatReserveResult step(FatVolume *volume, FatParentDir *directory, const FatNewEntry *entry)
{
    FatEntryLocation where;
    bool last = !entry->directory;
    if (fat_locate_entry(volume, &directory->file, entry->name, entry->length, &where)) {
        if (last) {
            return FAT_RESERVE_EXISTS;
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
    FatCreatedEntry created = {.slot = 0};
    FatReserveResult result = create(volume, directory, entry, &created);
    if (result != FAT_RESERVE_CREATED || last) {
        return result;
    }
    descend(directory, &created.file, created.slot, created.count);
    return FAT_RESERVE_EXISTS;
}

FatReserveResult fat_reserve(FatVolume *volume, const char *path, uint32_t size)
{
    volume->parent_valid = false;
    if (size == 0 || volume->device.write == NULL) {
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
        FatNewEntry entry = {path, length, *rest != '\0', size};
        FatReserveResult result = step(volume, &directory, &entry);
        if (!entry.directory || result != FAT_RESERVE_EXISTS) {
            return result;
        }
        path = rest;
    }
    return FAT_RESERVE_FAILED;
}
