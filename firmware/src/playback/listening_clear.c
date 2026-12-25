#include "playback/listening_log.h"

#include "listening_root.h"

StoreResult listening_log_clear(ListeningLog *log)
{
    if (log->needs_reload && store_blocking(listening_log_reload(log))) {
        return STORE_FAILED;
    }
    if (log->file.write == NULL || log->file.size < LISTENING_LOG_FILE_BYTES) {
        return STORE_FAILED;
    }
    ListeningRoot root = {.next = log->root.next};
    StoreResult result = listening_log_publish(log, &root);
    if (result == STORE_DONE) {
        log->session = (ListeningTotals){0};
    }
    return result;
}
