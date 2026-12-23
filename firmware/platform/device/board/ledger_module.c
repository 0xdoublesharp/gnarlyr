#include "ledger_module.h"

#include <stddef.h>

#include "audio_dsp.h"
#include "board.h"
#include "core/seam.h"

static CORE_COLD const LedgerModuleEntry *enter_ledger(uint8_t *previous)
{
    board_audio_top_up();
    return board_audio_dsp_borrow(LEDGER_MODULE_NUMBER, previous);
}

CORE_COLD void spoken_store_begin(SpokenStore *store, uint16_t track)
{
    uint8_t previous;
    const LedgerModuleEntry *entry = enter_ledger(&previous);
    if (entry != NULL) {
        entry->spoken_begin(store, track);
    } else {
        store->follow = (SpokenFollow){.known = true, .active = false, .track = track};
    }
    board_audio_dsp_return(previous);
}

CORE_COLD StoreLoad listening_log_reload(ListeningLog *log)
{
    uint8_t previous;
    const LedgerModuleEntry *entry = enter_ledger(&previous);
    StoreLoad load = entry != NULL ? entry->log_reload(log) : STORE_UNREADABLE;
    board_audio_dsp_return(previous);
    return load;
}
