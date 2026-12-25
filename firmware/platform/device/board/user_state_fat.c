#include "user_state_fat.h"

#include "hal/system.h"

#include <stddef.h>

static FatVolume *volume_of(void *context, const UserStatePlace *place)
{
    const UserStateDisk *disk = context;
    return place->volume == USER_STATE_MUSIC ? disk->music : disk->internal;
}

static bool same_path(const char *first, const char *second)
{
    while (*first != '\0' && *first == *second) {
        first++;
        second++;
    }
    return *first == *second;
}

static bool copy_path(char *target, const char *path)
{
    for (uint32_t index = 0; index < USER_STATE_PATH_CAPACITY; index++) {
        target[index] = path[index];
        if (path[index] == '\0') {
            return true;
        }
    }
    return false;
}

/* A copy goes back and forth between two files. With both kept open, a long file is not looked up
 * and followed from its first cluster again for every piece. */
static FatFile *open_file(void *context, const UserStatePlace *place)
{
    UserStateDisk *disk = context;
    FatVolume *volume = volume_of(context, place);
    hal_system_keep_alive();
    for (uint32_t index = 0; volume != NULL && index < USER_STATE_OPEN_FILES; index++) {
        UserStateOpenFile *kept = &disk->open[index];
        if (kept->volume == volume && same_path(kept->path, place->path)) {
            return &kept->file;
        }
    }
    UserStateOpenFile *open = &disk->open[disk->next];
    open->volume = NULL;
    if (volume == NULL || !fat_open(volume, place->path, &open->file)) {
        return NULL;
    }
    open->volume = copy_path(open->path, place->path) ? volume : NULL;
    disk->next = (uint8_t)((disk->next + 1) % USER_STATE_OPEN_FILES);
    return &open->file;
}

static void close_files(void *context)
{
    UserStateDisk *disk = context;
    for (uint32_t index = 0; index < USER_STATE_OPEN_FILES; index++) {
        disk->open[index].volume = NULL;
    }
}

static uint32_t file_size(void *context, const UserStatePlace *place)
{
    const FatFile *file = open_file(context, place);
    return file != NULL ? file->size : USER_STATE_MISSING;
}

/* The kept file stays at the start of the piece, which is read again after it is written. */
static bool open_piece(void *context, const UserStatePlace *place, uint32_t offset, FatFile *piece)
{
    FatFile *file = open_file(context, place);
    uint32_t lba = 0;
    if (file == NULL) {
        return false;
    }
    (void)fat_file_sector(volume_of(context, place), file, offset / FAT_SECTOR_SIZE, &lba);
    *piece = *file;
    return true;
}

static bool file_read(void *context, const UserStatePlace *place, UserStateChunk chunk)
{
    FatFile piece;
    return open_piece(context, place, chunk.offset, &piece) &&
           fat_read(volume_of(context, place), &piece, chunk.offset, chunk.bytes, chunk.length);
}

/* Leaves nothing of the piece in memory: the check that follows has to read the drive. */
static bool file_write(void *context, const UserStatePlace *place, UserStateChunk chunk)
{
    FatFile piece;
    FatVolume *volume = volume_of(context, place);
    if (!open_piece(context, place, chunk.offset, &piece) ||
        !fat_write(volume, &piece, chunk.offset, chunk.bytes, chunk.length)) {
        return false;
    }
    volume->cache_count = 0;
    return true;
}

static bool file_remove(void *context, const UserStatePlace *place)
{
    FatVolume *volume = volume_of(context, place);
    close_files(context);
    return volume != NULL && fat_delete(volume, place->path);
}

static bool file_create(void *context, const UserStatePlace *place, uint32_t size)
{
    uint32_t found = file_size(context, place);
    if (found == size) {
        return true;
    }
    if (found != USER_STATE_MISSING && !file_remove(context, place)) {
        return false;
    }
    FatVolume *volume = volume_of(context, place);
    return volume != NULL && fat_reserve(volume, place->path, size) == FAT_RESERVE_CREATED;
}

UserStateIo user_state_fat_io(UserStateDisk *disk, uint8_t *buffer, uint32_t buffer_bytes)
{
    return (UserStateIo){file_size, file_read, file_create,  file_write, file_remove,
                         disk,      buffer,    buffer_bytes, NULL};
}
