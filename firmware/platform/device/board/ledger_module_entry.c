#include "ledger_module.h"

const LedgerModuleEntry LEDGER_MODULE_ENTRY = {
    .magic = LEDGER_MODULE_MAGIC,
    .log_append = listening_log_append,
    .log_note = listening_log_note,
    .log_clear = listening_log_clear,
    .free_sectors = volume_space_free_sectors,
};
