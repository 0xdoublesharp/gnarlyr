#include <stddef.h>

#include "audio_dsp.h"
#include "core/seam.h"
#include "ledger_module.h"

CORE_SEAM uint32_t volume_space_free_sectors(BlockDevice device, VolumeSpaceBuffer buffer)
{
    uint8_t previous;
    const LedgerModuleEntry *entry = board_audio_dsp_borrow(LEDGER_MODULE_NUMBER, &previous);
    uint32_t sectors = entry != NULL ? entry->free_sectors(device, buffer) : VOLUME_SPACE_UNKNOWN;
    board_audio_dsp_return(previous);
    return sectors;
}
