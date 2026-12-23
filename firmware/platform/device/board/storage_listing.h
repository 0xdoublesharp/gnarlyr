#pragma once

#include "device/fat.h"
#include "hal/storage.h"

typedef struct StorageListing {
    FatDirCursor cursors[HAL_OPEN_DIRS];
    FatVolume *volumes[HAL_OPEN_DIRS];
    bool in_use[HAL_OPEN_DIRS];
    FatDirEntry entry;
    FatVolume *volume;
} StorageListing;

extern StorageListing storage_listing;

FatDirEntry *storage_listing_begin(const HalDir *dir, FatVolume **mounted_volume,
                                   FatDirCursor **cursor);
