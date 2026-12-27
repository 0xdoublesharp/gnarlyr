#pragma once

#include <stdint.h>

#include "device/fat.h"

#define STORAGE_RESERVE_MODULE_NUMBER 18u
#define STORAGE_RESERVE_MODULE_MAGIC (0x004D5344u | (STORAGE_RESERVE_MODULE_NUMBER << 24))
#define STORAGE_RESERVE_EXFAT_MODULE_NUMBER 28u
#define STORAGE_RESERVE_EXFAT_MODULE_MAGIC                                                         \
    (0x004D5344u | (STORAGE_RESERVE_EXFAT_MODULE_NUMBER << 24))

typedef struct StorageReserveEntry {
    uint32_t magic;
    FatReserveResult (*reserve)(FatVolume *volume, const char *path,
                                const FatReserveRequest *request);
    bool (*file_delete)(FatVolume *volume, const char *path);
} StorageReserveEntry;

extern const StorageReserveEntry RESERVE_MODULE_ENTRY;
extern const StorageReserveEntry RESERVE_EXFAT_MODULE_ENTRY;
