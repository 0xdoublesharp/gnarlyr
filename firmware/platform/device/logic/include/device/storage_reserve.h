#pragma once

#include <stdint.h>

#include "device/fat.h"

#define STORAGE_RESERVE_MODULE_NUMBER 18u
#define STORAGE_RESERVE_MODULE_MAGIC (0x004D5344u | (STORAGE_RESERVE_MODULE_NUMBER << 24))

typedef struct StorageReserveEntry {
    uint32_t magic;
    FatReserveResult (*reserve)(FatVolume *volume, const char *path, uint32_t size);
    FatReserveResult (*grow)(FatVolume *volume, const char *path, uint32_t size);
    bool (*mount)(FatVolume *volume, BlockDevice device);
    bool (*mountable)(BlockDevice device, uint32_t *sector);
    bool (*remove)(FatVolume *volume, const char *path);
} StorageReserveEntry;

extern const StorageReserveEntry RESERVE_MODULE_ENTRY;
