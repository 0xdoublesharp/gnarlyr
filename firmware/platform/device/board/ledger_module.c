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

#ifdef BOARD_SHARED_CLOCK
CORE_COLD HalRtcRead board_shared_clock(uint32_t utc_s, int16_t offset)
{
    if (!hal_audio_status().idle) {
        return (HalRtcRead){.status = HAL_RTC_TIMEOUT};
    }
    uint8_t previous;
    const LedgerModuleEntry *entry = board_audio_dsp_borrow(LEDGER_MODULE_NUMBER, &previous);
    HalRtcRead read = entry != NULL ? entry->clock_transfer(utc_s, offset)
                                    : (HalRtcRead){.status = HAL_RTC_NO_ACK};
    board_audio_dsp_return(previous);
    return read;
}
#endif
