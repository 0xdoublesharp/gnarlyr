#include "device/storage_reserve.h"

#include <stddef.h>
#include <stdint.h>

#include "audio_dsp.h"
#include "board.h"
#include "core/seam.h"

static CORE_COLD const StorageReserveEntry *enter_reserve(const FatVolume *volume,
                                                          uint8_t *previous)
{
    uint32_t module = volume->type == FAT_TYPE_EXFAT ? STORAGE_RESERVE_EXFAT_MODULE_NUMBER
                                                     : STORAGE_RESERVE_MODULE_NUMBER;
    return board_audio_dsp_borrow(module, previous);
}

CORE_COLD FatReserveResult fat_reserve_request(FatVolume *volume, const char *path,
                                               const FatReserveRequest *request)
{
    uint8_t previous;
    const StorageReserveEntry *entry = enter_reserve(volume, &previous);
    FatReserveResult result =
        entry != NULL ? entry->reserve(volume, path, request) : FAT_RESERVE_UNAVAILABLE;
    board_audio_dsp_return(previous);
    return result;
}

CORE_COLD FatReserveResult fat_reserve(FatVolume *volume, const char *path, uint32_t size)
{
    return fat_reserve_request(volume, path, &(FatReserveRequest){.size = size});
}

CORE_COLD bool fat_delete(FatVolume *volume, const char *path)
{
    uint8_t previous;
    const StorageReserveEntry *entry = enter_reserve(volume, &previous);
    bool removed = entry != NULL && entry->file_delete(volume, path);
    board_audio_dsp_return(previous);
    return removed;
}
