#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "device/block_device.h"
#include "device/emmc_layout.h"

#define EMMC_MAY_BE_SD (BOARD_STORAGE_SD_NAND || BOARD_STORAGE_DETECT)

typedef struct EmmcInfo {
    uint32_t sector_count;
    uint32_t serial;
    EmmcLayout layout;
#if EMMC_MAY_BE_SD
    uint32_t rca;
    uint8_t address_shift;
    bool sd;
#endif
} EmmcInfo;

static inline uint32_t emmc_readable_slot(const EmmcLayout *layout, bool backup)
{
#if BOARD_EMMC_SLOT_2_HALF_AREA
    if (!backup && layout->slot_1_invalid) {
        return 0;
    }
#endif
    return backup ? layout->slot_2 : layout->slot_1;
}

static inline uint32_t emmc_address(const EmmcInfo *info, uint32_t lba)
{
#if EMMC_MAY_BE_SD
    return lba << info->address_shift;
#else
    (void)info;
    return lba;
#endif
}

static inline bool emmc_is_sd(const EmmcInfo *info)
{
#if BOARD_STORAGE_DETECT
    return info->sd;
#else
    (void)info;
    return BOARD_STORAGE_SD_NAND;
#endif
}

bool emmc_start(EmmcInfo *info);
bool emmc_ready(void);
void emmc_reset_controller(void);
void emmc_quiesce(void);
bool emmc_read(void *context, uint32_t lba, uint32_t count, void *buffer);
bool emmc_write(void *context, uint32_t lba, uint32_t count, const void *buffer);
BlockDevice emmc_device(void);
bool emmc_volume_start(BlockDevice *device);
bool emmc_volume_read(void *context, uint32_t lba, uint32_t count, void *buffer);
bool emmc_volume_write(void *context, uint32_t lba, uint32_t count, const void *buffer);

struct MmcHost;
extern const struct MmcHost EMMC_HOST;
