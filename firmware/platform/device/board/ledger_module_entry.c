#include "ledger_module.h"

const LedgerModuleEntry LEDGER_MODULE_ENTRY = {
    .magic = LEDGER_MODULE_MAGIC,
    .note_boot = listening_store_note_boot,
    .save_play = listening_store_save,
    .spoken_begin = spoken_store_begin,
    .log_clear = listening_log_clear,
    .free_sectors = volume_space_free_sectors,
};
