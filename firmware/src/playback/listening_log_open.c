#include "playback/listening_log.h"

#include "listening_root.h"

StoreLoad listening_log_open(ListeningLog *log, ListeningLogConfig config)
{
    *log = (ListeningLog){.file = config.file, .root = {.next = 1}, .enabled = config.enabled};
    StoreLoad load = file_valid(&log->file) ? load_root(log) : STORE_UNREADABLE;
    log->needs_reload = store_blocking(load);
    return load;
}
