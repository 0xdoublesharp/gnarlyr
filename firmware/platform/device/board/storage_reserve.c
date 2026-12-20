#include "device/storage_reserve.h"

#include <stddef.h>
#include <stdint.h>

#include "audio_dsp.h"
#include "board.h"
#include "core/seam.h"

CORE_COLD FatReserveResult fat_reserve_request(FatVolume *volume, const char *path,
                                               const FatReserveRequest *request)
{
    uint8_t previous;
    const StorageReserveEntry *entry =
        board_audio_dsp_borrow(STORAGE_RESERVE_MODULE_NUMBER, &previous);
    FatReserveResult result =
        entry != NULL ? entry->reserve(volume, path, request) : FAT_RESERVE_FAILED;
    board_audio_dsp_return(previous);
    return result;
}

CORE_COLD FatReserveResult fat_reserve(FatVolume *volume, const char *path, uint32_t size)
{
    return fat_reserve_request(volume, path, &(FatReserveRequest){.size = size});
}

CORE_COLD bool fat_mount(FatVolume *volume, BlockDevice device)
{
    uint8_t previous;
    const StorageReserveEntry *entry =
        board_audio_dsp_borrow(STORAGE_RESERVE_MODULE_NUMBER, &previous);
    bool mounted = entry != NULL && entry->mount(volume, device);
    board_audio_dsp_return(previous);
    return mounted;
}

CORE_COLD bool fat_mountable(BlockDevice device)
{
    uint8_t previous;
    const StorageReserveEntry *entry =
        board_audio_dsp_borrow(STORAGE_RESERVE_MODULE_NUMBER, &previous);
    bool mountable = entry != NULL && entry->mountable(device, board_scratch);
    board_audio_dsp_return(previous);
    return mountable;
}

CORE_COLD bool fat_delete(FatVolume *volume, const char *path)
{
    uint8_t previous;
    const StorageReserveEntry *entry =
        board_audio_dsp_borrow(STORAGE_RESERVE_MODULE_NUMBER, &previous);
    bool removed = entry != NULL && entry->remove(volume, path);
    board_audio_dsp_return(previous);
    return removed;
}
