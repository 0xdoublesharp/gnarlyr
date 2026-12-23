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

CORE_COLD StoreResult listening_log_append(ListeningLog *log, const ListeningPlay *play)
{
    uint8_t previous;
    const LedgerModuleEntry *entry = enter_ledger(&previous);
    StoreResult result = entry != NULL ? entry->log_append(log, play) : STORE_FAILED;
    board_audio_dsp_return(previous);
    return result;
}

CORE_COLD StoreResult listening_log_note(ListeningLog *log, ListeningEvent event)
{
    uint8_t previous;
    const LedgerModuleEntry *entry = enter_ledger(&previous);
    StoreResult result = entry != NULL ? entry->log_note(log, event) : STORE_FAILED;
    board_audio_dsp_return(previous);
    return result;
}

CORE_COLD StoreResult listening_log_clear(ListeningLog *log)
{
    uint8_t previous;
    const LedgerModuleEntry *entry = enter_ledger(&previous);
    StoreResult result = entry != NULL ? entry->log_clear(log) : STORE_FAILED;
    board_audio_dsp_return(previous);
    return result;
}
