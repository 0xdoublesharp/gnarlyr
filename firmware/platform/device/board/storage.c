#include <stddef.h>

#include "board.h"
#include "core/drive_path.h"
#include "core/seam.h"
#include "device/fat.h"
#include "device/storage_mount.h"
#include "emmc.h"
#include "gfx/font_pack.h"
#include "hal/storage.h"
#include "internal_volume.h"
#include "sd.h"
#include "storage_listing.h"
#include "storage_reset.h"

enum {
    OPEN_FILE_CAPACITY = 9,
    FILE_EPOCH_STEP = 16
};

_Static_assert((int)HAL_NAME_CAPACITY == (int)FAT_NAME_CAPACITY, "listed names fit the HAL entry");
_Static_assert(OPEN_FILE_CAPACITY <= FILE_EPOCH_STEP, "each slot fits the handle");

static bool mount_tried;
static StorageKind mounted_kind;
static FatVolume volume;
static FatFile files[OPEN_FILE_CAPACITY];
static FatExtents extents[OPEN_FILE_CAPACITY];
static FatVolume *file_volumes[OPEN_FILE_CAPACITY];
static FatVolume *pending_discard_volume;
static FatFile pending_discard_file;
static uint32_t file_epoch;
StorageListing storage_listing;

static bool mounted(void)
{
    if (!mount_tried) {
        mount_tried = true;
        mounted_kind = storage_mount(&volume, sd_start, emmc_volume_start);
    }
    return mounted_kind != STORAGE_NONE;
}

CORE_COLD HalVolume hal_file_volume(void)
{
    if (!mounted()) {
        return HAL_VOLUME_NONE;
    }
    return mounted_kind == STORAGE_CARD ? HAL_VOLUME_CARD : HAL_VOLUME_INTERNAL;
}

CORE_COLD bool hal_file_combined(void)
{
    return hal_file_volume() == HAL_VOLUME_CARD && internal_volume_mount() != NULL;
}

static int free_slot(void)
{
    for (int slot = 0; slot < OPEN_FILE_CAPACITY; slot++) {
        if (file_volumes[slot] == NULL) {
            return slot;
        }
    }
    return -1;
}

static uint32_t file_slot(HalFile file)
{
    return (uint32_t)file.handle ^ file_epoch;
}

static FatVolume *player_volume(void)
{
    if (mounted() && mounted_kind == STORAGE_INTERNAL) {
        return &volume;
    }
    return internal_volume_mount();
}

FatVolume *board_route_volume(const char **path)
{
    const char *internal = drive_path_internal(*path);
    if (internal == NULL) {
        return mounted() ? &volume : NULL;
    }
    *path = internal;
    return player_volume();
}

bool hal_file_open(HalFile *file, const char *path)
{
    *file = (HalFile){.handle = -1, .size = 0};
    int slot = free_slot();
    FatVolume *target = board_route_volume(&path);
    if (slot < 0 || target == NULL || !fat_open(target, path, &files[slot])) {
        return false;
    }
    fat_attach_extents(&files[slot], &extents[slot]);
    file_volumes[slot] = target;
    uint32_t handle = file_epoch | (uint32_t)slot;
    *file = (HalFile){.handle = (int32_t)handle, .size = files[slot].size};
    return true;
}

bool hal_file_read(HalFile file, uint32_t offset, void *buffer, uint32_t length)
{
    uint32_t slot = file_slot(file);
    return slot < OPEN_FILE_CAPACITY && file_volumes[slot] != NULL &&
           fat_read(file_volumes[slot], &files[slot], offset, buffer, length);
}

void hal_file_close(HalFile *file)
{
    uint32_t slot = file_slot(*file);
    if (slot < OPEN_FILE_CAPACITY) {
        file_volumes[slot] = NULL;
    }
    file->handle = -1;
}

__attribute__((noinline)) static bool write_open_file(FatVolume *target, FatFile *file,
                                                      uint32_t offset, const void *bytes,
                                                      uint32_t length)
{
    board_audio_top_up();
    board_start_record_step(HAL_START_STEP_CARD_WRITE);
    bool written = fat_write(target, file, offset, bytes, length);
    board_start_record_step_done();
    return written;
}

CORE_COLD static bool write_in(FatVolume *target, const char *path, uint32_t offset,
                               const void *bytes, uint32_t length)
{
    FatFile file;
    return target != NULL && fat_open(target, path, &file) &&
           write_open_file(target, &file, offset, bytes, length);
}

CORE_COLD bool hal_file_write(const char *path, const void *bytes, uint32_t length)
{
    return hal_file_write_at(path, 0, bytes, length);
}

CORE_COLD bool hal_file_write_at(const char *path, uint32_t offset, const void *bytes,
                                 uint32_t length)
{
    FatVolume *target = board_route_volume(&path);
    return write_in(target, path, offset, bytes, length);
}

bool hal_file_write_open(HalFile file, uint32_t offset, const void *bytes, uint32_t length)
{
    uint32_t slot = file_slot(file);
    return slot < OPEN_FILE_CAPACITY && file_volumes[slot] != NULL &&
           write_open_file(file_volumes[slot], &files[slot], offset, bytes, length);
}

static BlockDevice card_device;

static bool read_and_beat(void *context, uint32_t lba, uint32_t count, void *buffer)
{
    board_stall_beat();
    return card_device.read(context, lba, count, buffer);
}

static HalReserveResult reserve_result(FatReserveResult result)
{
    switch (result) {
    case FAT_RESERVE_EXISTS:
        return HAL_RESERVE_EXISTS;
    case FAT_RESERVE_CREATED:
        return HAL_RESERVE_CREATED;
    case FAT_RESERVE_NO_SPACE:
        return HAL_RESERVE_NO_SPACE;
    case FAT_RESERVE_FAILED:
    case FAT_RESERVE_UNAVAILABLE:
        return HAL_RESERVE_FAILED;
    }
    return HAL_RESERVE_FAILED;
}

CORE_COLD __attribute__((noinline)) static FatReserveResult
reserve_raw(FatVolume *target, const char *path, const FatReserveRequest *request)
{
    if (target == NULL) {
        return FAT_RESERVE_FAILED;
    }
    board_audio_top_up();
    card_device = target->device;
    target->device.read = read_and_beat;
    board_start_record_step(HAL_START_STEP_CARD_WRITE);
    FatReserveResult result = fat_reserve_request(target, path, request);
    board_start_record_step_done();
    target->device = card_device;
    return result;
}

CORE_COLD __attribute__((noinline)) void board_storage_flush_discard(void)
{
    if (pending_discard_volume != NULL) {
        FatReserveRequest drop = {.staged = &pending_discard_file, .stage = FAT_STAGE_RELEASE};
        if (reserve_raw(pending_discard_volume, "/", &drop) != FAT_RESERVE_UNAVAILABLE) {
            pending_discard_volume = NULL;
        }
    }
}

CORE_COLD __attribute__((noinline)) static HalReserveResult
reserve_in(FatVolume *target, const char *path, const FatReserveRequest *request)
{
    board_storage_flush_discard();
    return reserve_result(reserve_raw(target, path, request));
}

CORE_COLD __attribute__((noinline)) static HalReserveResult
reserve_path(const char *path, uint32_t size, const FileSource *source, uint8_t flags)
{
    FatVolume *target = board_route_volume(&path);
    return reserve_in(target, path,
                      &(FatReserveRequest){.size = size,
                                           .source = source,
                                           .grow = (flags & 1u) != 0,
                                           .replace = (flags & 2u) != 0});
}

CORE_COLD HalReserveResult hal_file_publish(const char *path, uint32_t size,
                                            const FileSource *source)
{
    return reserve_path(path, size, source, 0);
}

CORE_COLD HalReserveResult hal_file_replace(const char *path, uint32_t size,
                                            const FileSource *source)
{
    return reserve_path(path, size, source, 2);
}

CORE_COLD HalReserveResult hal_file_stage(HalFile *file, const char *path, uint32_t size,
                                          HalStageAction action)
{
    if (action == HAL_STAGE_CHECK) {
        FatVolume *target = path != NULL ? board_route_volume(&path) : NULL;
        return target == NULL
                   ? HAL_RESERVE_FAILED
                   : reserve_in(target, path, &(FatReserveRequest){.stage = FAT_STAGE_CHECK});
    }
    uint32_t slot;
    FatVolume *target;
    bool open = action == HAL_STAGE_OPEN || action == HAL_STAGE_OPEN_REPLACE;
    FatReserveRequest request = {.replace = action == HAL_STAGE_OPEN_REPLACE ||
                                            action == HAL_STAGE_COMMIT_REPLACE};
    if (open) {
        *file = (HalFile){.handle = -1, .size = 0};
        slot = (uint32_t)free_slot();
        target = path != NULL ? board_route_volume(&path) : NULL;
        if (slot >= OPEN_FILE_CAPACITY || target == NULL || size == 0) {
            return HAL_RESERVE_FAILED;
        }
        request.size = size;
        request.stage = FAT_STAGE_ALLOC;
    } else {
        slot = file_slot(*file);
        target = slot < OPEN_FILE_CAPACITY ? file_volumes[slot] : NULL;
        if (target == NULL) {
            file->handle = -1;
            return action == HAL_STAGE_DISCARD ? HAL_RESERVE_CREATED : HAL_RESERVE_FAILED;
        }
        if (action == HAL_STAGE_DISCARD) {
            path = "/";
            request.stage = FAT_STAGE_RELEASE;
        } else {
            if (path == NULL || board_route_volume(&path) != target) {
                return HAL_RESERVE_FAILED;
            }
            request.size = files[slot].size;
            request.stage = FAT_STAGE_COMMIT;
        }
    }
    board_storage_flush_discard();
    if (open && pending_discard_volume != NULL) {
        return HAL_RESERVE_FAILED;
    }
    request.staged = &files[slot];
    FatReserveResult raw = reserve_raw(target, path, &request);
    bool release_slot = !open && (action == HAL_STAGE_DISCARD ||
                                  (raw != FAT_RESERVE_EXISTS && raw != FAT_RESERVE_UNAVAILABLE));
    if (open && raw == FAT_RESERVE_CREATED) {
        fat_attach_extents(&files[slot], &extents[slot]);
        file_volumes[slot] = target;
        *file = (HalFile){.handle = (int32_t)(file_epoch | slot), .size = size};
    } else if (release_slot) {
        if (action == HAL_STAGE_DISCARD && raw == FAT_RESERVE_UNAVAILABLE) {
            pending_discard_volume = target;
            pending_discard_file = files[slot];
            pending_discard_file.extents = NULL;
        }
        file_volumes[slot] = NULL;
        file->handle = -1;
    }
    return reserve_result(raw);
}

CORE_COLD HalReserveResult hal_file_grow(const char *path, uint32_t size)
{
    return reserve_path(path, size, NULL, 1);
}

CORE_COLD HalReserveResult hal_file_reserve(const char *path, uint32_t size)
{
    return reserve_path(path, size, NULL, 0);
}

CORE_COLD bool hal_internal_file_read(const char *path, void *buffer, uint32_t length)
{
    FatVolume *target = player_volume();
    FatFile file;
    return target != NULL && fat_open(target, path, &file) && file.size >= length &&
           fat_read(target, &file, 0, buffer, length);
}

CORE_COLD bool hal_internal_file_write(const char *path, const void *bytes, uint32_t length)
{
    return hal_internal_file_write_at(path, 0, bytes, length);
}

CORE_COLD bool hal_internal_file_write_at(const char *path, uint32_t offset, const void *bytes,
                                          uint32_t length)
{
    return write_in(player_volume(), path, offset, bytes, length);
}

CORE_COLD HalReserveResult hal_internal_file_reserve(const char *path, uint32_t size)
{
    return reserve_in(player_volume(), path, &(FatReserveRequest){.size = size});
}

CORE_SEAM CORE_COLD void storage_reset(void)
{
    font_pack_detach_extra();
    mount_tried = false;
    internal_volume_reset();
    file_epoch = (file_epoch + FILE_EPOCH_STEP) & INT32_MAX;
    for (int slot = 0; slot < OPEN_FILE_CAPACITY; slot++) {
        file_volumes[slot] = NULL;
    }
    pending_discard_volume = NULL;
    for (int slot = 0; slot < HAL_OPEN_DIRS; slot++) {
        storage_listing.in_use[slot] = false;
    }
}

void hal_storage_lend_cache(uint32_t *window, uint32_t sectors)
{
    fat_lend_window(&volume, window, sectors);
}

CORE_COLD FatVolume *board_music_volume(void)
{
    return mounted() ? &volume : NULL;
}
