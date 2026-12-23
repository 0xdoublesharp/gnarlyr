#include "ledger_module.h"

#include <stddef.h>

#include "audio_dsp.h"
#include "board.h"
#include "core/seam.h"

enum {
    MISSING_RETRY_MS = 10000
};

static CORE_COLD const LedgerModuleEntry *enter_ledger(uint8_t *previous)
{
    board_audio_top_up();
    return board_audio_dsp_borrow(LEDGER_MODULE_NUMBER, previous);
}

CORE_COLD bool listening_store_note_boot(ListeningStore *store)
{
    uint8_t previous;
    const LedgerModuleEntry *entry = enter_ledger(&previous);
    bool noted = entry != NULL && entry->note_boot(store);
    board_audio_dsp_return(previous);
    return noted;
}

CORE_COLD void listening_store_save(ListeningStore *store, uint32_t now_ms)
{
    uint8_t previous;
    const LedgerModuleEntry *entry = enter_ledger(&previous);
    if (entry != NULL) {
        entry->save_play(store, now_ms);
    } else {
        store->retry_ms = now_ms + MISSING_RETRY_MS;
        store->failed = true;
    }
    board_audio_dsp_return(previous);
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

CORE_COLD StoreResult listening_log_clear(ListeningLog *log)
{
    uint8_t previous;
    const LedgerModuleEntry *entry = enter_ledger(&previous);
    StoreResult result = entry != NULL ? entry->log_clear(log) : STORE_FAILED;
    board_audio_dsp_return(previous);
    return result;
}
