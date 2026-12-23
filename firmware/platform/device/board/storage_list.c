#include <stddef.h>

#include "core/drive_path.h"
#include "device/fat.h"
#include "hal/storage.h"
#include "storage_listing.h"
#include "storage_reset.h"

static int free_dir_slot(void)
{
    for (int slot = 0; slot < HAL_OPEN_DIRS; slot++) {
        if (!storage_listing.in_use[slot]) {
            return slot;
        }
    }
    return -1;
}

static FatVolume *open_directory(int slot, const char *path, bool *failed)
{
    if (path == NULL) {
        storage_listing.cursors[slot] = (FatDirCursor){.directory = storage_listing.entry.file};
        return storage_listing.entry.file.directory ? storage_listing.volume : NULL;
    }
    FatVolume *target = board_route_volume(&path);
    if (target == NULL) {
        *failed = true;
        return NULL;
    }
    target->read_error = false;
    if (fat_open_directory(target, path, &storage_listing.cursors[slot])) {
        return target;
    }
    *failed = target->read_error;
    return NULL;
}

bool hal_dir_open(HalDir *dir, const char *path)
{
    *dir = (HalDir){.handle = -1};
    int slot = free_dir_slot();
    if (slot < 0 || hal_file_volume() == HAL_VOLUME_NONE) {
        dir->failed = true;
        return false;
    }
    storage_listing.volumes[slot] = open_directory(slot, path, &dir->failed);
    if (storage_listing.volumes[slot] == NULL) {
        return false;
    }
    storage_listing.in_use[slot] = true;
    dir->handle = slot;
    return true;
}

FatDirEntry *storage_listing_begin(const HalDir *dir, FatVolume **mounted_volume,
                                   FatDirCursor **cursor)
{
    if (dir->handle < 0 || dir->handle >= HAL_OPEN_DIRS || !storage_listing.in_use[dir->handle]) {
        return NULL;
    }
    storage_listing.volume = storage_listing.volumes[dir->handle];
    *mounted_volume = storage_listing.volume;
    *cursor = &storage_listing.cursors[dir->handle];
    return &storage_listing.entry;
}

void hal_dir_close(HalDir *dir)
{
    if (dir->handle >= 0 && dir->handle < HAL_OPEN_DIRS) {
        storage_listing.in_use[dir->handle] = false;
    }
    dir->handle = -1;
}

bool hal_dir_next(HalDir *dir, HalDirEntry *entry)
{
    FatVolume *volume = NULL;
    FatDirCursor *cursor = NULL;
    FatDirEntry *listed = storage_listing_begin(dir, &volume, &cursor);
    if (listed == NULL) {
        return false;
    }
    if (!fat_next_entry(volume, cursor, listed)) {
        dir->failed = cursor->failed;
        return false;
    }
    entry->directory = listed->file.directory;
    entry->hidden = listed->hidden;
    entry->size = listed->file.directory ? 0 : listed->listed_size;
    entry->modified = listed->modified;
    for (size_t index = 0; index < sizeof entry->name; index++) {
        entry->name[index] = listed->name[index];
    }
    return true;
}

enum {
    PLACE_KNOWN = 1,
    PLACE_CONTIGUOUS = 2
};

HalDirPlace hal_dir_place(const HalDir *dir)
{
    FatVolume *volume = NULL;
    FatDirCursor *cursor = NULL;
    const FatDirEntry *listed = storage_listing_begin(dir, &volume, &cursor);
    if (listed == NULL || !listed->file.directory) {
        return (HalDirPlace){.flags = 0};
    }
    return (HalDirPlace){.start = listed->file.first_cluster,
                         .size = listed->file.size,
                         .flags = PLACE_KNOWN | (listed->file.contiguous ? PLACE_CONTIGUOUS : 0u)};
}

static void remember_folder(FatVolume *volume, const char *path, const FatFile *folder)
{
    uint32_t length = 0;
    for (; path[length] != '\0' && length < FAT_PARENT_CAPACITY; length++) {
        volume->parent_path[length] = path[length];
    }
    volume->parent_valid = path[length] == '\0';
    volume->parent_length = length - (length > 0 && path[length - 1] == '/' ? 1u : 0u);
    volume->parent = *folder;
    volume->parent_named = true;
}

bool hal_dir_open_place(HalDir *dir, const char *path, HalDirPlace place)
{
    if ((place.flags & PLACE_KNOWN) == 0) {
        return hal_dir_open(dir, path);
    }
    FatVolume *volume = NULL;
    FatDirCursor *cursor = NULL;
    const char *internal = drive_path_internal(path);
    if (!hal_dir_open(dir, internal != NULL ? DRIVE_PATH_INTERNAL_ROOT : "/") ||
        storage_listing_begin(dir, &volume, &cursor) == NULL) {
        return false;
    }
    FatFile folder = {.first_cluster = place.start,
                      .size = place.size,
                      .directory = true,
                      .contiguous = (place.flags & PLACE_CONTIGUOUS) != 0};
    *cursor = (FatDirCursor){.directory = folder};
    remember_folder(volume, internal != NULL ? internal : path, &folder);
    return true;
}
