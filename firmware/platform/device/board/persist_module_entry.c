#include "persist_module.h"

const PersistModuleEntry PERSIST_MODULE_ENTRY = {
    .magic = PERSIST_MODULE_MAGIC,
    .encode_settings = settings_encode_preserving,
    .journal_open = session_journal_open,
    .journal_previous = session_journal_previous,
    .journal_save = session_journal_save,
    .order_open = track_order_open,
    .order_open_at = track_order_open_at,
    .order_read = track_order_read,
    .order_job_begin = track_order_job_begin,
    .order_job_step = track_order_job_step,
    .mount = fat_mount,
    .mountable = fat_mountable_with,
    .queue_build = play_queue_build,
    .queue_use_order = play_queue_use_order,
    .queue_stream_init = play_queue_stream_init,
    .queue_stream_prepare = play_queue_stream_prepare,
    .queue_stream_read = play_queue_stream_read,
    .replay_gain = library_replay_gain_for,
};
