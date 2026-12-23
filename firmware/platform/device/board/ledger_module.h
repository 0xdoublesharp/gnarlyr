#pragma once

#include <stdint.h>

#include "device/volume_space.h"
#include "listening_store.h"
#include "spoken_store.h"

#define LEDGER_MODULE_NUMBER 24u
#define LEDGER_MODULE_MAGIC (0x004D5344u | (LEDGER_MODULE_NUMBER << 24))

typedef struct LedgerModuleEntry {
    uint32_t magic;
    bool (*note_boot)(ListeningStore *store);
    void (*save_play)(ListeningStore *store, uint32_t now_ms);
    void (*spoken_begin)(SpokenStore *store, uint16_t track);
    StoreResult (*log_clear)(ListeningLog *log);
    uint32_t (*free_sectors)(BlockDevice device, VolumeSpaceBuffer buffer);
} LedgerModuleEntry;

extern const LedgerModuleEntry LEDGER_MODULE_ENTRY;
