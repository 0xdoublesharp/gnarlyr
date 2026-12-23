#include "ledger_module.h"

const LedgerModuleEntry LEDGER_MODULE_ENTRY = {
    .magic = LEDGER_MODULE_MAGIC,
    .log_reload = listening_log_reload,
    .spoken_begin = spoken_store_begin,
    .free_sectors = volume_space_free_sectors,
};
