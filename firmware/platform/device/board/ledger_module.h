#pragma once

#include <stdint.h>

#include "hal/system.h"

#define LEDGER_MODULE_NUMBER 24u
#define LEDGER_MODULE_MAGIC (0x004D5344u | (LEDGER_MODULE_NUMBER << 24))

typedef struct LedgerModuleEntry {
    uint32_t magic;
    HalRtcRead (*clock_transfer)(uint32_t utc_s, int16_t offset_minutes);
    void (*clock_start)(int16_t offset_minutes);
} LedgerModuleEntry;

HalRtcRead board_shared_clock(uint32_t utc_s, int16_t offset);

extern const LedgerModuleEntry LEDGER_MODULE_ENTRY;
