#include "device/storage_reserve.h"

#include <stddef.h>
#include <stdint.h>

#include "audio_dsp.h"
#include "board.h"
#include "core/seam.h"
#include "device/audio_dsp.h"
#include "overlay.h"

static CORE_COLD const StorageReserveEntry *enter_reserve(uint8_t *previous)
{
    *previous = board_overlay_dsp_module();
    if (!board_audio_dsp_load(STORAGE_RESERVE_MODULE_NUMBER)) {
        return NULL;
    }
    const StorageReserveEntry *entry =
        (const StorageReserveEntry *)(uintptr_t)(AUDIO_DSP_BASE + OVERLAY_HEADER_BYTES);
    return entry->magic == STORAGE_RESERVE_MODULE_MAGIC ? entry : NULL;
}

static CORE_COLD void leave_reserve(uint8_t previous)
{
    if (previous != 0 && previous != STORAGE_RESERVE_MODULE_NUMBER) {
        (void)board_audio_dsp_load(previous);
    }
}

CORE_COLD FatReserveResult fat_reserve_request(FatVolume *volume, const char *path,
                                               const FatReserveRequest *request)
{
    uint8_t previous = 0;
    const StorageReserveEntry *entry = enter_reserve(&previous);
    FatReserveResult result =
        entry != NULL ? entry->reserve(volume, path, request) : FAT_RESERVE_FAILED;
    leave_reserve(previous);
    return result;
}

CORE_COLD FatReserveResult fat_reserve(FatVolume *volume, const char *path, uint32_t size)
{
    return fat_reserve_request(volume, path, &(FatReserveRequest){.size = size});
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
