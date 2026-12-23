#pragma once

#include <stdint.h>

#include "device/volume_space.h"
#include "playback/listening_log.h"

#define LEDGER_MODULE_NUMBER 24u
#define LEDGER_MODULE_MAGIC (0x004D5344u | (LEDGER_MODULE_NUMBER << 24))

typedef struct LedgerModuleEntry {
    uint32_t magic;
    StoreResult (*log_append)(ListeningLog *log, const ListeningPlay *play);
    StoreResult (*log_note)(ListeningLog *log, ListeningEvent event);
    StoreResult (*log_clear)(ListeningLog *log);
    uint32_t (*free_sectors)(BlockDevice device, VolumeSpaceBuffer buffer);
} LedgerModuleEntry;

extern const LedgerModuleEntry LEDGER_MODULE_ENTRY;
