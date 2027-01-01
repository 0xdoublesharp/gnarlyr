#include "playback/listening_log.h"

StoreLoad listening_log_reload(ListeningLog *log)
{
    ListeningTotals session = log->session;
    StoreLoad load = listening_log_open(log, (ListeningLogConfig){log->file, log->enabled});
    log->session = session;
    return load;
}
