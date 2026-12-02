#include "device/storage_reserve.h"

#include <stdint.h>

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

static CORE_COLD FatReserveResult run(FatVolume *volume, const char *path, uint32_t size, bool grow)
{
    uint8_t previous = board_overlay_dsp_module();
    FatReserveResult result = FAT_RESERVE_FAILED;
    if (load_dsp_window(STORAGE_RESERVE_MODULE_NUMBER)) {
        const StorageReserveEntry *entry =
            (const StorageReserveEntry *)(uintptr_t)(AUDIO_DSP_BASE + OVERLAY_HEADER_BYTES);
        if (entry->magic == STORAGE_RESERVE_MODULE_MAGIC) {
            result = grow ? entry->grow(volume, path, size) : entry->reserve(volume, path, size);
        }
    }
    if (previous != 0 && previous != STORAGE_RESERVE_MODULE_NUMBER) {
        (void)load_dsp_window(previous);
    }
    return result;
}

CORE_COLD FatReserveResult fat_reserve(FatVolume *volume, const char *path, uint32_t size)
{
    return run(volume, path, size, false);
}

CORE_COLD FatReserveResult fat_grow(FatVolume *volume, const char *path, uint32_t size)
{
    return run(volume, path, size, true);
}
