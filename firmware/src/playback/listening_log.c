#include "playback/listening_log.h"

enum {
    HIRES_RATE = 48000,
    HIRES_BITS = 16
};

const char LISTENING_LOG_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/listens.bin";
const char LISTENING_NAMES_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/listen-names.bin";

void listening_log_enable(ListeningLog *log, bool enabled)
{
    log->enabled = enabled;
}

void listening_totals_add(ListeningTotals *totals, const ListeningPlay *play)
{
    totals->listened_ms += play->listened_ms;
    totals->plays++;
    totals->skips += play->end == LISTENING_SKIPPED ? 1 : 0;
}

ListeningFormat listening_format_class(bool lossless, uint32_t sample_rate, uint8_t bits)
{
    if (!lossless) {
        return LISTENING_FORMAT_LOSSY;
    }
    return sample_rate > HIRES_RATE || bits > HIRES_BITS ? LISTENING_FORMAT_HIRES
                                                         : LISTENING_FORMAT_LOSSLESS;
}
