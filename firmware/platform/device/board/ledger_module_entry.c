#include "ledger_module.h"

const LedgerModuleEntry LEDGER_MODULE_ENTRY = {
    .magic = LEDGER_MODULE_MAGIC,
    .log_reload = listening_log_reload,
    .spoken_begin = spoken_store_begin,
    .free_sectors = volume_space_free_sectors,
    .live_begin = usb_live_begin,
    .live_start = usb_live_start,
    .live_receive = usb_live_eq_receive,
    .live_curve = usb_live_curve,
};
