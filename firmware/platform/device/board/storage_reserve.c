#include "device/storage_reserve.h"

#include <stddef.h>
#include <stdint.h>

#include "board.h"
#include "core/seam.h"
#include "device/audio_dsp.h"
#include "overlay.h"

static CORE_COLD bool load_dsp_window(uint32_t module)
{
    const BoardOverlay overlay = {.image_offset = 0,
                                  .magic = AUDIO_MODULE_MAGIC(module),
                                  .base = (uint8_t *)(uintptr_t)AUDIO_DSP_BASE,
                                  .capacity = AUDIO_DSP_BYTES,
                                  .module = module};
    return board_overlay_load(&overlay);
}

static CORE_COLD const StorageReserveEntry *enter_reserve(uint8_t *previous)
{
    *previous = board_overlay_dsp_module();
    if (!load_dsp_window(STORAGE_RESERVE_MODULE_NUMBER)) {
        return NULL;
    }
    const StorageReserveEntry *entry =
        (const StorageReserveEntry *)(uintptr_t)(AUDIO_DSP_BASE + OVERLAY_HEADER_BYTES);
    return entry->magic == STORAGE_RESERVE_MODULE_MAGIC ? entry : NULL;
}

static CORE_COLD void leave_reserve(uint8_t previous)
{
    if (previous != 0 && previous != STORAGE_RESERVE_MODULE_NUMBER) {
        (void)load_dsp_window(previous);
    }
}

static CORE_COLD FatReserveResult reserve_file(FatVolume *volume, const char *path, uint32_t size,
                                               bool grow)
{
    uint8_t previous = 0;
    const StorageReserveEntry *entry = enter_reserve(&previous);
    FatReserveResult result = FAT_RESERVE_FAILED;
    if (entry != NULL) {
        result = grow ? entry->grow(volume, path, size) : entry->reserve(volume, path, size);
    }
    leave_reserve(previous);
    return result;
}

CORE_COLD FatReserveResult fat_reserve(FatVolume *volume, const char *path, uint32_t size)
{
    return reserve_file(volume, path, size, false);
}

CORE_COLD FatReserveResult fat_grow(FatVolume *volume, const char *path, uint32_t size)
{
    return reserve_file(volume, path, size, true);
}

CORE_COLD bool fat_mount(FatVolume *volume, BlockDevice device)
{
    uint8_t previous = 0;
    const StorageReserveEntry *entry = enter_reserve(&previous);
    bool mounted = entry != NULL && entry->mount(volume, device);
    leave_reserve(previous);
    return mounted;
}

CORE_COLD bool fat_mountable(BlockDevice device)
{
    uint8_t previous = 0;
    const StorageReserveEntry *entry = enter_reserve(&previous);
    bool mountable = entry != NULL && entry->mountable(device, board_scratch);
    leave_reserve(previous);
    return mountable;
}

CORE_COLD bool fat_delete(FatVolume *volume, const char *path)
{
    uint8_t previous = 0;
    const StorageReserveEntry *entry = enter_reserve(&previous);
    bool removed = entry != NULL && entry->remove(volume, path);
    leave_reserve(previous);
    return removed;
}
