#pragma once

#include "hal/storage.h"
#include "path_file.h"
#include "playback/mix_tape.h"

typedef struct MixtapeFile {
    PathFile file;
    char path[MIX_TAPE_PATH_BYTES];
} MixtapeFile;

typedef enum MixtapeOperation {
    MIXTAPE_SAVE,
    MIXTAPE_RENAME,
    MIXTAPE_DELETE,
    MIXTAPE_FINALIZE,
    MIXTAPE_DISC_GAP,
    MIXTAPE_DUPLICATE
} MixtapeOperation;

typedef struct MixtapeChange {
    MixtapeOperation operation;
    uint16_t slot;
    const char *name;
    MixSource source;
    uint16_t side_a_count;
    uint8_t side_minutes;
    uint8_t flags;
} MixtapeChange;

typedef struct MixtapeRoot {
    PathFile file;
    MixCatalog catalog;
    StoreLoad load;
} MixtapeRoot;

typedef struct MixtapeStore {
    MixtapeRoot roots[MIX_PLAYLIST_BANKS + 1];
    MixtapeFile data_file;
    MixEntry entry;
    MixTape tape;
    MixMeasure measured;
    union {
        MixCatalogJob catalog;
        MixTapeWrite writer;
        MixTapeCheck check;
    } job;
    uint16_t slot;
    uint8_t stage;
    bool recovered;
    StoreResult result;
} MixtapeStore;

StoreLoad mixtape_store_init(MixtapeStore *store);
bool mixtape_store_read(const MixtapeStore *store, uint16_t slot, MixEntry *entry);
bool mixtape_store_change(MixtapeStore *store, MixtapeChange change);
bool mixtape_store_open(MixtapeStore *store, uint16_t slot);
StoreResult mixtape_store_step(MixtapeStore *store);
void mixtape_store_cancel(MixtapeStore *store);
