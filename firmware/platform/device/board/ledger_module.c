#include "ledger_module.h"

#include <stddef.h>

#include "audio_dsp.h"
#include "core/seam.h"
#include "hal/audio.h"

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
