#include <stddef.h>

#include "core/seam.h"
#include "extension2_entry.h"
#include "hal/system.h"

CORE_SEAM uint32_t volume_space_free_sectors(BlockDevice device, VolumeSpaceBuffer buffer)
{
    const Extension2ModuleEntry *entry = hal_system_extension2_code();
    return entry != NULL ? entry->free_sectors(device, buffer) : VOLUME_SPACE_UNKNOWN;
}
